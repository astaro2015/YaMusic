#include "StreamProxy.h"
#include "CacheFormat.h"
#include "../Yandex/Catalog/LosslessDiagnostics.h"
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QDeadlineTimer>
#include <QThread>
#include <QMetaObject>
#include <cstring>
#include <limits>

namespace {
constexpr qint64 kMaxBytes = 256LL * 1024 * 1024;
constexpr qint64 kReadChunk = 1024 * 1024;
}

StreamProxy::StreamProxy(QObject *parent) : QIODevice(parent) {
    open(ReadOnly | Unbuffered);
}
StreamProxy::~StreamProxy() { abort(); }

// The network reply is owned and accessed only on this object's Qt thread.
// A proxy is single-use; the decoder accesses the buffer under m_mutex.
void StreamProxy::setReply(QNetworkReply *reply, const QString &codec) {
    Q_ASSERT(QThread::currentThread() == thread());
    {
        QMutexLocker lock(&m_mutex);
        if (!reply || m_reply || m_finished) return;
    }
    m_reply = reply;
    m_bufferLease = audioBufferBudget().acquire(audioStreamReservation);
    if (!m_bufferLease) {
        QMetaObject::invokeMethod(this, [this]() {
            { QMutexLocker lock(&m_mutex); if (m_aborted) return; m_error = m_finished = true; m_cond.wakeAll(); }
            detachReply(); emit networkError(QStringLiteral("Audio buffer budget exhausted"));
        }, Qt::QueuedConnection);
        return;
    }
    m_codec = codec.trimmed().toLower().toLatin1();
    m_expectMp4 = m_codec == "flac-mp4";
    connect(reply, &QNetworkReply::metaDataChanged, this, [this]() { consumeReply(false); });
    connect(reply, &QNetworkReply::readyRead, this, [this]() { consumeReply(false); });
    connect(reply, &QNetworkReply::finished, this, [this]() { consumeReply(true); });
    connect(reply, &QNetworkReply::errorOccurred, this, [this](QNetworkReply::NetworkError) {
        consumeReply(true);
    });
    // Handle a reply that already has data/has finished, after the caller has
    // connected its own readiness/error handlers.
    QMetaObject::invokeMethod(this, [this]() {
        if (m_reply) consumeReply(m_reply->isFinished());
    }, Qt::QueuedConnection);
}

void StreamProxy::detachReply() {
    if (!m_reply) return;
    auto *reply = m_reply.data();
    m_reply.clear();
    reply->disconnect(this);
    // Our handlers are disconnected before abort(), which may emit synchronously.
    if (!reply->isFinished()) reply->abort();
    reply->deleteLater();
}

void StreamProxy::consumeReply(bool completed) {
    auto *reply = m_reply.data();
    if (!reply) return;
    QString failure;
    bool notifyReady = false;
    bool terminal = false;
    {
        QMutexLocker lock(&m_mutex);
        if (m_finished) return;
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Metadata can arrive after get(); do not treat a redirect's body
        // length as the final audio length.
        if (status == 200) {
            bool ok = false;
            const auto length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
            const auto encoding = reply->rawHeader("Content-Encoding").trimmed().toLower();
            if (ok && length >= 0 && (encoding.isEmpty() || encoding == "identity")) {
                m_totalSize = length;
                if (length > kMaxBytes) failure = QStringLiteral("Audio exceeds buffer limit");
            }
        }
        if (reply->error() != QNetworkReply::NoError)
            failure = QStringLiteral("Audio network error (%1)").arg(int(reply->error()));
        if (completed && status != 200 && failure.isEmpty())
            failure = QStringLiteral("Unexpected audio HTTP status (%1)").arg(status);
        while (failure.isEmpty() && status == 200 && reply->bytesAvailable() > 0) {
            if (reply->bytesAvailable() > kMaxBytes - m_buffer.size()) {
                failure = QStringLiteral("Audio exceeds buffer limit");
                break;
            }
            const auto data = reply->read(qMin<qint64>(reply->bytesAvailable(), kReadChunk));
            if (data.isEmpty()) {
                if (completed) failure = QStringLiteral("Incomplete audio response");
                break;
            }
            m_buffer.append(data);
        }
        if (failure.isEmpty() && m_totalSize >= 0 && m_buffer.size() > m_totalSize)
            failure = QStringLiteral("Audio length exceeds Content-Length");
        if (failure.isEmpty() && m_codec == "flac" && m_buffer.size() >= 4 && !m_buffer.startsWith("fLaC"))
            failure = QStringLiteral("Expected raw FLAC, invalid audio signature");
        if (completed && failure.isEmpty()) {
            if (m_buffer.isEmpty() || (m_totalSize >= 0 && m_buffer.size() != m_totalSize))
                failure = QStringLiteral("Empty or truncated audio response");
            else if (!m_codec.isEmpty() && !CacheFormat::valid(
                {m_buffer.constData(), static_cast<size_t>(m_buffer.size())},
                {m_codec.constData(), static_cast<size_t>(m_codec.size())}))
                failure = QStringLiteral("Invalid audio container");
        }
        if (!failure.isEmpty() || completed) {
            m_finished = true;
            m_error = !failure.isEmpty();
            m_totalSize = m_buffer.size();
            terminal = true;
        }
        if (!m_error && !m_readyNotified && !m_buffer.isEmpty() &&
            (m_finished || (!m_expectMp4 && m_buffer.size() >= kMinProbeBytes))) {
            m_readyNotified = true;
            notifyReady = true;
        }
        m_cond.wakeAll();
    }
    const QPointer<StreamProxy> self(this);
    if (terminal) detachReply();
    if (!self) return;
    { QMutexLocker lock(&m_mutex); if (m_aborted) return; }
    if (!failure.isEmpty()) {
        LosslessDiagnostics::append(QStringLiteral("AUDIO_STREAM_REJECTED"));
        emit networkError(failure);
    } else if (notifyReady) {
        if (m_expectMp4) LosslessDiagnostics::append(QStringLiteral("AUDIO_FLAC_MP4_TRACK_OK"));
        else if (m_codec == "flac") LosslessDiagnostics::append(QStringLiteral("AUDIO_FLAC_SIGNATURE_OK"));
        emit validatedReady();
    }
    if (self && failure.isEmpty() && (notifyReady || terminal)) {
        { QMutexLocker lock(&m_mutex); if (m_aborted) return; }
        emit audioInfoAvailable();
    }
}

// Wake readers before releasing the reply or calling QMediaPlayer::stop().
void StreamProxy::abort() {
    {
        QMutexLocker lock(&m_mutex);
        if (m_aborted) return;
        m_aborted = true;
        m_finished = true;
        m_totalSize = 0;
        m_buffer.clear();
        m_bufferLease.reset(); // snapshots retain their own shared lease
        m_cond.wakeAll();
    }
    detachReply();
}

bool StreamProxy::isPrimed() const {
    QMutexLocker lock(&m_mutex);
    return !m_aborted && !m_error && m_readyNotified;
}

bool StreamProxy::atEnd() const {
    QMutexLocker lock(&m_mutex);
    return m_finished && pos() >= m_buffer.size();
}

qint64 StreamProxy::readData(char *data, qint64 maxSize) {
    if (maxSize <= 0) return 0;
    QMutexLocker lock(&m_mutex);
    QDeadlineTimer deadline(30000);
    while (!m_finished && (!m_readyNotified || pos() >= m_buffer.size())) {
        // Blocking the network object's event loop would prevent delivery of
        // the very bytes being waited for. Fail explicitly instead of hanging.
        if (QThread::currentThread() == thread() || !m_cond.wait(&m_mutex, deadline)) {
            m_error = true;
            m_finished = true;
            m_totalSize = m_buffer.size();
            m_cond.wakeAll();
            lock.unlock();
            QMetaObject::invokeMethod(this, [this]() {
                { QMutexLocker guard(&m_mutex); if (m_aborted) return; }
                detachReply();
                emit networkError(QStringLiteral("Audio stream read timed out or would block network thread"));
            }, Qt::QueuedConnection);
            return -1;
        }
    }
    if (m_aborted) return 0;
    if (m_error) return -1;
    const qint64 offset = pos();
    if (offset < 0) return -1;
    if (offset >= m_buffer.size()) return 0;
    const qint64 bytes = qMin<qint64>(maxSize, m_buffer.size() - offset);
    std::memcpy(data, m_buffer.constData() + offset, static_cast<size_t>(bytes));
    return bytes;
}

qint64 StreamProxy::writeData(const char *, qint64) { return -1; }

bool StreamProxy::seek(qint64 position) {
    {
        QMutexLocker lock(&m_mutex);
        if (m_aborted || position < 0 || position > m_buffer.size()) return false;
    }
    // QIODevice base methods may call other virtual methods; do not hold our
    // non-recursive mutex across them.
    return QIODevice::seek(position);
}

qint64 StreamProxy::size() const {
    QMutexLocker lock(&m_mutex);
    if (m_finished) return m_buffer.size();
    if (m_totalSize >= 0) return m_totalSize;
    return std::numeric_limits<qint64>::max();
}

qint64 StreamProxy::bytesAvailable() const {
    QMutexLocker lock(&m_mutex);
    // Unbuffered QIODevice. The base implementation can invoke size() and
    // deadlock this mutex, and would count bytes not downloaded yet.
    return qMax<qint64>(0, m_buffer.size() - pos());
}

AudioStreamInfo::Info StreamProxy::audioInfo() const {
    QMutexLocker lock(&m_mutex);
    if (m_aborted || m_error) return {};
    return AudioStreamInfo::inspect({m_buffer.constData(), static_cast<size_t>(m_buffer.size())},
                                    {m_codec.constData(), static_cast<size_t>(m_codec.size())});
}
qint64 StreamProxy::audioByteSize() const {
    QMutexLocker lock(&m_mutex);
    return m_aborted || m_error ? -1 : m_totalSize;
}

StreamProxy::CompletedAudio StreamProxy::completedAudio() const {
    QMutexLocker lock(&m_mutex);
    if (!m_finished || m_error || m_aborted || !m_readyNotified) return {};
    return {m_bufferLease, m_buffer};
}
