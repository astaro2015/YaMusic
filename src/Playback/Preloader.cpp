#include "Preloader.h"
#include "../Player/TrackCache.h"
#include "../Yandex/Catalog/StreamQuality.h"
#include "../Yandex/Catalog/TrackService.h"
#include <QFile>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include "../Player/DecodeValidation.h"
#include "../Core/ProcessReadLimits.h"
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <QDebug>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>
#include <memory>
#include <atomic>

namespace Playback {

struct Preloader::PublishWork {
  QString trackId, quality, path;
  int bitrate = 0;
  std::atomic<bool> cancelled{false};
  TrackCache::PreparedWrite prepared;
  bool lookupOnly = false;
  TrackCache::Lookup lookup;
  std::atomic<bool> ready{false};
};

namespace {

// Докачка считается зависшей, если столько времени не пришло ни одного
// байта: медленный трек не должен держать окно целиком.
constexpr int kStallTimeoutMs = 20000;

} // namespace

Preloader::Preloader(TrackCache *cache, TrackService *trackService, QObject *parent)
    : QObject(parent), m_cache(cache), m_trackService(trackService),
      m_network(new QNetworkAccessManager(this)) {
  Q_ASSERT(m_cache != nullptr);
  Q_ASSERT(m_trackService != nullptr);

  m_publicationPool.setMaxThreadCount(1);
  m_publicationTimer.setInterval(20);
  connect(&m_publicationTimer, &QTimer::timeout, this, &Preloader::finishPublication);
  m_stallTimer.setSingleShot(true);
  m_stallTimer.setInterval(kStallTimeoutMs);

  connect(&m_stallTimer, &QTimer::timeout, this, [this]() {
    if (m_reply != nullptr && m_reply->isRunning()) m_reply->abort();
  });

  connect(m_trackService, &TrackService::streamResolved, this,
          [this](const QString &requestId, const QString &trackId, const QString &url,
                 const QString &codec, int bitrate) {
            if (requestId.isEmpty() || requestId != m_requestId || trackId != m_resolvingTrackId) return;
            m_requestId.clear();
            // Do not cache a lossy substitute as Lossless; retry on real playback.
            if (m_quality == "lossless" && !StreamQuality::isLosslessCodec(codec)) {
              m_resolvingTrackId.clear();
              markFailed(trackId); step(); return;
            }
            m_codec = codec;
            m_bitrate = bitrate;
            handleStreamUrl(trackId, url);
          });
  connect(m_trackService, &TrackService::streamFailed, this,
          [this](const QString &requestId, const QString &) {
            if (requestId.isEmpty() || requestId != m_requestId || m_resolvingTrackId.isEmpty()) return;
            const QString trackId = m_resolvingTrackId;
            m_requestId.clear();
            m_resolvingTrackId.clear();
            markFailed(trackId); step();
          });
}

Preloader::~Preloader() {
  m_destroying = true;
  cancelPending();
  m_publicationTimer.stop();
  m_publicationPool.waitForDone(); // private partial and directory lease outlive worker
  if (m_publication && !m_publication->path.isEmpty()) QFile::remove(m_publication->path);
  if (m_validator) {
    auto *process = m_validator.data();
    disconnect(process, nullptr, this, nullptr);
    if (process->state() != QProcess::NotRunning) {
      process->kill();
      process->waitForFinished(-1);
    }
    QFile::remove(m_writePath);
  }
}

void Preloader::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;

  m_enabled = enabled;

  if (m_enabled)
    retryMissing();
  else
    cancelPending();
}

void Preloader::retryMissing() {
  m_failedTrackIds.clear();
  m_completedTrackIds.clear();
  m_cacheMisses.clear();
  step();
}

bool Preloader::isEnabled() const {
  return m_enabled;
}

void Preloader::setAheadCount(int count) {
  const int bounded = qBound(0, count, kMaxAheadCount);

  if (m_aheadCount == bounded) return;

  m_aheadCount = bounded;
  if ((!m_downloadingTrackId.isEmpty() && !wanted(m_downloadingTrackId)) ||
      (!m_resolvingTrackId.isEmpty() && !wanted(m_resolvingTrackId))) cancelPending();
  emit readyChanged();
  step();
}

int Preloader::aheadCount() const {
  return m_aheadCount;
}

void Preloader::setQuality(const QString &quality) {
  if (m_quality == quality) return;
  cancelPending();
  m_quality = quality;
  m_failedTrackIds.clear();
  m_completedTrackIds.clear();
  m_cacheMisses.clear();
  emit readyChanged();
  step();
}

void Preloader::setUpcoming(const QList<Track> &tracks) {
  m_upcoming = tracks;
  for (auto it = m_failedTrackIds.begin(); it != m_failedTrackIds.end();) {
    if (!wanted(*it)) it = m_failedTrackIds.erase(it); else ++it;
  }

  for (auto it = m_completedTrackIds.begin(); it != m_completedTrackIds.end();) {
    if (!wanted(*it)) it = m_completedTrackIds.erase(it); else ++it;
  }

  for (auto it = m_cacheMisses.begin(); it != m_cacheMisses.end();) {
    if (!wanted(*it)) it = m_cacheMisses.erase(it); else ++it;
  }

  // Трек ушёл из окна — незавершённая докачка больше не нужна.
  if (!m_downloadingTrackId.isEmpty() && !wanted(m_downloadingTrackId)) {
    cancelPending();
  } else if (!m_resolvingTrackId.isEmpty() && !wanted(m_resolvingTrackId)) {
    m_resolvingTrackId.clear();
    m_requestId.clear();
  }

  emit readyChanged();
  step();
}

QString Preloader::cachedPath(const Track &track) const {
  if (track.id.isEmpty()) return {};

  return m_cache->verifiedPath(TrackCache::identityFor(track.id, m_quality));
}

int Preloader::windowCount() const {
  return wantedTracks().size();
}

int Preloader::readyCount() const {
  int ready = 0;

  for (const Track &track : wantedTracks()) {
    if (!cachedPath(track).isEmpty()) ++ready;
  }

  return ready;
}

Track Preloader::firstUpcomingForAi() const {
  if(!m_enabled||m_destroying||!m_cache->enabled())return {};
  const auto tracks=wantedTracks();
  return tracks.isEmpty()?Track{}:tracks.first();
}

bool Preloader::wanted(const QString &trackId) const {
  if (trackId.isEmpty()) return false;

  for (const Track &track : wantedTracks()) {
    if (track.id == trackId) return true;
  }

  return false;
}

QList<Track> Preloader::wantedTracks() const {
  QList<Track> result;
  QSet<QString> seen;

  for (const Track &track : m_upcoming) {
    if (result.size() >= m_aheadCount) break;
    if (track.isLocal() || track.id.isEmpty() || seen.contains(track.id)) continue;
    // Без прав на воспроизведение качать нечего: сервер ответит 403.
    if (!track.available) continue;

    seen.insert(track.id);
    result.append(track);
  }

  return result;
}

void Preloader::step() {
  if (!m_enabled || m_destroying || !m_cache->enabled()) return;
  if (m_reply != nullptr || m_validator != nullptr || m_publication) return;
  if (!m_resolvingTrackId.isEmpty()) return;

  for (const Track &track : wantedTracks()) {
    if (m_failedTrackIds.contains(track.id) || m_completedTrackIds.contains(track.id)) continue;
    const auto identity = TrackCache::identityFor(track.id, m_quality);
    if (!m_cache->verifiedPath(identity).isEmpty()) continue;
    if (!m_cacheMisses.contains(track.id)) {
      prepareLookup(track.id, identity);
      return;
    }

    m_resolvingTrackId = track.id;
    m_requestId = QUuid::createUuid().toString();
    m_trackService->loadStreamInfo(track.id, m_quality, m_requestId);
    return;
  }
}

void Preloader::handleStreamUrl(const QString &trackId, const QString &url) {
  if (trackId.isEmpty() || trackId != m_resolvingTrackId) return;

  startDownload(trackId, url);
}

void Preloader::startDownload(const QString &trackId, const QString &url) {
  m_resolvingTrackId.clear();

  if (!wanted(trackId)) { step(); return; }

  if (url.trimmed().isEmpty()) {
    markFailed(trackId);
    step();
    return;
  }

  const QString identity = TrackCache::identityFor(trackId, m_quality);
  const QString writePath = m_cache->writePath(identity, m_codec);

  auto file = std::make_shared<QFile>(writePath);

  if (!file->open(QIODevice::WriteOnly)) {
    markFailed(trackId);
    step();
    return;
  }

  m_downloadingTrackId = trackId;
  m_writePath = writePath;
  m_downloadFile = file;

  QNetworkRequest request{QUrl(url)};

  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("YaMusic/1.0 (Qt)"));
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  // Долгие аудио-потоки надёжнее по HTTP/1.1 — как и у играющего стрима.
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

  request.setRawHeader("Accept-Encoding", "identity");
  request.setTransferTimeout(kStallTimeoutMs);
  QNetworkReply *reply = m_network->get(request);
  reply->setReadBufferSize(1024 * 1024);
  QTimer::singleShot(600000,Qt::PreciseTimer,reply,[reply](){if(reply->isRunning())reply->abort();});

  m_reply = reply;
  m_stallTimer.start();

  auto writeFailed = std::make_shared<bool>(false);
  const auto drain = [reply, file, writeFailed]() {
    if (*writeFailed || !file->isOpen()) { *writeFailed = true; return; }
    while (reply->bytesAvailable() > 0) {
      if (reply->bytesAvailable() > 256LL * 1024 * 1024 - file->size()) { *writeFailed = true; return; }
      const auto data = reply->read(qMin<qint64>(reply->bytesAvailable(), 1024 * 1024));
      if (data.isEmpty() || file->write(data) != data.size()) { *writeFailed = true; return; }
    }
  };
  connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply, writeFailed]() {
    if (m_reply != reply) return;
    bool ok = false;
    const auto length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
    if (ok && length > 256LL * 1024 * 1024) { *writeFailed = true; reply->abort(); }
  });
  connect(reply, &QNetworkReply::readyRead, this, [this, reply, drain, writeFailed]() {
    if (m_reply != reply) return;
    drain();
    if (*writeFailed && reply->isRunning()) reply->abort();
  });

  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64, qint64) {
    if (m_reply == reply) m_stallTimer.start();
  });

  connect(reply, &QNetworkReply::finished, this,
          [this, reply, file, writePath, identity, trackId, drain, writeFailed]() {
            if (m_reply != reply) return;
            m_stallTimer.stop();
            reply->deleteLater();
            drain();
            if (!file->flush()) *writeFailed = true;
            file->close();

            const auto length = reply->header(QNetworkRequest::ContentLengthHeader);
            bool lengthOk = false;
            const auto expected = length.toLongLong(&lengthOk);
            const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto encoding = reply->rawHeader("Content-Encoding").trimmed().toLower();
            if ((lengthOk && expected >= 0 && (encoding.isEmpty() || encoding == "identity") &&
                 file->size() != expected) || status != 200) *writeFailed = true;
            m_downloadFile.reset();
            m_reply = nullptr;
            m_downloadingTrackId.clear();
            m_writePath.clear();

            if (*writeFailed || reply->error() != QNetworkReply::NoError) {
              QFile::remove(writePath);
              markFailed(trackId);
              step();
              return;
            }

            validateDownload(trackId, identity, writePath);
          });
}

void Preloader::validateDownload(const QString &trackId, const QString &identity, const QString &path) {
  // Full decode in a child process. Do not copy PCM into the GUI or hold up its event loop.
  QString program;
#ifdef Q_OS_WIN
  program = QDir(QCoreApplication::applicationDirPath()).filePath("ffmpeg.exe");
#else
  program = QStandardPaths::findExecutable("ffmpeg");
#endif
  if (program.isEmpty() || !QFileInfo(program).isFile()) {
    QFile::remove(path); markFailed(trackId); step(); return;
  }
  auto *process = new QProcess(this);
#ifdef Q_OS_WIN
  process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) { args->flags = (args->flags & ~CREATE_NEW_CONSOLE) | CREATE_NO_WINDOW; });
#endif
  m_validator = process;
  m_validatorCancelled = false;
  m_downloadingTrackId = trackId; m_writePath = path;
  const auto codec = m_codec; const auto bitrate = qMax(0, m_bitrate);
  qint64 expectedMs = 0;
  for (const auto &track : m_upcoming) if (track.id == trackId) { expectedMs = track.durationMs; break; }
  auto output = std::make_shared<QByteArray>();
  auto bad = std::make_shared<bool>(false);
  const auto drain = [process, output, bad]() {
    if (*bad) return;
    if (!ProcessReadLimits::append(*process, QProcess::StandardOutput, *output, 16384)) *bad = true;
    // Any decoder error is grounds to reject the file. No stderr copy needed.
    if (ProcessReadLimits::available(*process, QProcess::StandardError) > 0) *bad = true;
  };
  const auto complete = [this, process, path, identity, trackId, codec, bitrate, expectedMs, output, bad, drain](bool exitedOk) {
    if (m_validator != process) return;
    drain(); m_validator.clear(); m_downloadingTrackId.clear(); m_writePath.clear();
    process->deleteLater();
    if (m_validatorCancelled || m_destroying) {
      m_validatorCancelled = false;
      QFile::remove(path);
      if (!m_destroying) QTimer::singleShot(0, this, &Preloader::step);
      return;
    }
    const auto result = output->trimmed();
    const bool decoded = exitedOk && !*bad && DecodeValidation::complete(
        {result.constData(), static_cast<std::size_t>(result.size())}, expectedMs);
    if (!decoded) {
      QFile::remove(path); markFailed(trackId); step(); return;
    }
    preparePublication(trackId, identity, path, codec, bitrate);
  };
  connect(process, &QProcess::started, this, [this, process]() {
    if (m_validator == process && m_validatorCancelled) process->kill();
  });
  connect(process, &QProcess::readyReadStandardOutput, this, [process, drain, bad]() {
    drain(); if (*bad && process->state() != QProcess::NotRunning) process->kill();
  });
  connect(process, &QProcess::readyReadStandardError, this, [process, drain, bad]() {
    drain(); if (*bad && process->state() != QProcess::NotRunning) process->kill();
  });
  connect(process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this,
          [complete](int code, QProcess::ExitStatus status) { complete(code == 0 && status == QProcess::NormalExit); });
  connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) complete(false);
  });
  QTimer::singleShot(180000, process, [process, bad]() {
    if (process->state() != QProcess::NotRunning) { *bad = true; process->kill(); }
  });
  process->start(program, {"-nostdin", "-hide_banner", "-v", "error", "-xerror", "-err_detect", "explode",
      "-protocol_whitelist", "file,pipe", "-format_whitelist", "flac,mov,mp4,m4a,3gp,3g2,mj2,mp3,aac,ogg",
      "-i", path, "-nostats", "-progress", "pipe:1", "-stats_period", "10",
      "-map", "0:a:0", "-c:a", "pcm_s32le", "-f", "hash", "-hash", "sha256", "-"});
}

void Preloader::preparePublication(const QString &trackId, const QString &identity,
                                   const QString &path, const QString &codec, int bitrate) {
  auto job = std::make_shared<PublishWork>();
  job->trackId = trackId; job->quality = m_quality; job->path = path; job->bitrate = bitrate;
  m_publication = job;
  m_downloadingTrackId = trackId;
  const auto directory = m_cache->directory();
  m_publicationPool.start([job, directory, identity, codec]() {
    job->prepared = TrackCache::prepareValidatedWrite(directory, job->path, identity, codec, &job->cancelled);
    job->ready.store(true, std::memory_order_release);
  });
  m_publicationTimer.start();
}

void Preloader::prepareLookup(const QString &trackId, const QString &identity) {
  auto job = std::make_shared<PublishWork>();
  job->trackId = trackId; job->quality = m_quality; job->lookupOnly = true;
  m_publication = job;
  m_downloadingTrackId = trackId;
  const auto directory = m_cache->directory();
  m_publicationPool.start([job, directory, identity]() {
    job->lookup = TrackCache::verifyLookup(directory, identity, &job->cancelled);
    job->ready.store(true, std::memory_order_release);
  });
  m_publicationTimer.start();
}

void Preloader::finishPublication() {
  auto job = m_publication;
  if (!job || !job->ready.load(std::memory_order_acquire)) return;
  m_publicationTimer.stop();
  m_publication.reset();
  m_downloadingTrackId.clear();
  const bool wantedNow = !job->cancelled.load(std::memory_order_acquire) && m_enabled && !m_destroying &&
      job->quality == m_quality && wanted(job->trackId);
  if (job->lookupOnly) {
    if (wantedNow) {
      if (!m_cache->rememberLookup(job->lookup)) m_cacheMisses.insert(job->trackId);
      else emit readyChanged();
    }
    step();
    return;
  }
  QString error;
  const bool published = wantedNow && m_cache->finishPreparedWrite(job->prepared, job->bitrate, &error);
  if (!published) QFile::remove(job->path);
  if (published) {
    m_completedTrackIds.insert(job->trackId);
    m_cache->evictIfNeeded();
    m_codec.clear(); m_bitrate = 0;
    emit cached(job->trackId); emit readyChanged();
  } else if (wantedNow) markFailed(job->trackId);
  step();
}

void Preloader::cancelPending() {
  m_requestId.clear();
  m_resolvingTrackId.clear();

  if (m_reply != nullptr) {
    // Недописанный файл не нужен: сначала отвязываем обработчики, чтобы
    // оборванная загрузка не считалась завершённой.
    disconnect(m_reply, nullptr, this, nullptr);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
  }

  // Do not release an in-flight worker/decoder slot or unlink its input
  // until completion. Repeated queue changes cannot spawn more validators.
  if (m_publication) m_publication->cancelled.store(true, std::memory_order_release);
  if (m_validator) {
    m_validatorCancelled = true;
    if (m_validator->state() != QProcess::NotRunning) m_validator->kill();
  }
  if (m_downloadFile) { m_downloadFile->close(); m_downloadFile.reset(); }
  if (!m_validator && !m_writePath.isEmpty()) {
    QFile::remove(m_writePath);
    m_writePath.clear();
  }

  m_stallTimer.stop();
  m_downloadingTrackId.clear();
  m_codec.clear();
  m_bitrate = 0;
}

void Preloader::markFailed(const QString &trackId) {
  if (trackId.isEmpty()) return;

  m_failedTrackIds.insert(trackId);
  emit readyChanged();
}

} // namespace Playback
