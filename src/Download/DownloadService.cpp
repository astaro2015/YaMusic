#include "../Core/PortablePaths.h"
#include "../Core/ProcessReadLimits.h"
#include "DownloadService.h"
#include "../Yandex/Catalog/TrackService.h"
#include "../Yandex/Catalog/StreamQuality.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QImageReader>
#include <QBuffer>
#include "../Yandex/BoundedReply.h"
#include <QUuid>
#include <cmath>

namespace {
QString safeName(QString s) {
  s.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f<>:\"/\\\\|?*]")), " ");
  s = s.simplified().left(85);
  if (!s.isEmpty() && s.at(s.size()-1).isHighSurrogate()) s.chop(1);
  while (s.endsWith('.') || s.endsWith(' ')) s.chop(1);
  if (s.isEmpty()) s = QStringLiteral("track");
  if (QRegularExpression(QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\\.|$)"), QRegularExpression::CaseInsensitiveOption).match(s).hasMatch()) s.prepend('_');
  return s;
}
QStringList artistNames(const Track &track) {
  QStringList names;
  for (const auto &a : track.artists) if (!a.name.trimmed().isEmpty()) names << a.name.trimmed();
  return names;
}
QNetworkRequest requestFor(const QUrl &url) {
  QNetworkRequest req(url);
  req.setRawHeader("User-Agent", "YaMusic/1.0 (Qt)");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  req.setTransferTimeout(30000);
  return req;
}
QUrl coverUrl(QString uri) {
  uri = QUrl::fromPercentEncoding(uri.toUtf8()).trimmed();
  if (uri.isEmpty()) return {};
  uri.replace("%%", "1000x1000");
  if (!uri.contains("://")) uri.prepend("https://");
  return QUrl(uri);
}
bool httpsUrl(const QUrl &url) { return url.isValid() && url.scheme() == "https" && !url.host().isEmpty() && url.userInfo().isEmpty(); }
QString codecName(const QString &codec) {
  if (StreamQuality::isLosslessCodec(codec)) return "flac";
  if (codec == "mp3") return "mp3";
  return {};
}
struct Probe { QString codec; double duration = 0; };
Probe parseProbe(const QByteArray &data) {
  const auto root = QJsonDocument::fromJson(data).object();
  const auto streams = root.value("streams").toArray();
  if (streams.size() != 1) return {};
  const auto audio = streams.first().toObject();
  const auto seconds = root.value("format").toObject().value("duration").toString().toDouble();
  return {audio.value("codec_name").toString(), seconds};
}
QStringList probeArgs(const QString &path) {
  return {"-v", "error", "-select_streams", "a", "-show_entries", "stream=codec_name:format=duration", "-of", "json", path};
}
}

DownloadService::DownloadService(TrackService *service, QObject *parent)
    : QObject(parent), m_trackService(service), m_network(new QNetworkAccessManager(this)) {
  QSettings s;
  m_directory = s.value("downloads/directory", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString();
  m_quality = s.value("downloads/quality", "best").toString();
  if (m_quality != "best" && m_quality != "lossless" && m_quality != "mp3") m_quality = "best";
  m_embedCover = s.value("downloads/cover", true).toBool();
  m_writeMetadata = s.value("downloads/tags", true).toBool();
  m_verifyAudio = s.value("downloads/verify", true).toBool();
  connect(service, &TrackService::downloadMetadataReceived, this, [this](const QString &id, const Track &track) {
    if (m_state != Downloading || id != m_requestId) return;
    if (!track.id.isEmpty()) {
      if (!track.title.isEmpty()) m_job.track.title = track.title;
      if (!track.artists.isEmpty()) m_job.track.artists = track.artists;
      if (!track.albums.isEmpty()) m_job.track.albums = track.albums;
      if (!track.coverUri.isEmpty()) m_job.track.coverUri = track.coverUri;
      if (track.durationMs > 0) m_job.track.durationMs = track.durationMs;
      if (!track.available) { finish(false, QStringLiteral("Трек недоступен для воспроизведения")); return; }
    }
    requestStream(m_job.quality == "mp3" ? "high" : "lossless");
  });
  connect(service, &TrackService::streamResolved, this, [this](const QString &id, const QString &trackId, const QString &url, const QString &codec, int) {
    if (m_state != Downloading || id != m_requestId || trackId != m_job.track.id) return;
    const auto c = codec.toLower();
    if (codecName(c).isEmpty() || (m_requestedQuality == "lossless" && !StreamQuality::isLosslessCodec(c) && !(m_job.quality == "best" && c == "mp3")) || (m_requestedQuality == "high" && c != "mp3")) {
      finish(false, QStringLiteral("Неподходящий формат аудио: %1").arg(c)); return;
    }
    m_fallback = m_requestedQuality == "lossless" && c == "mp3";
    downloadAudio(url, c);
  });
  connect(service, &TrackService::streamFailed, this, [this](const QString &id, const QString &message) {
    if (m_state != Downloading || id != m_requestId) return;
    Q_UNUSED(message);
    finish(false, QStringLiteral("Не удалось получить аудио выбранного качества"));
  });
}
DownloadService::~DownloadService() {
  if (m_reply) { m_reply->disconnect(this); m_reply->abort(); }
  if (m_process) { m_process->disconnect(this); m_process->kill(); m_process->waitForFinished(1000); }
  m_input.close();
}
void DownloadService::setDirectory(const QString &value) {
  if (value.trimmed().isEmpty() || !QDir::isAbsolutePath(value)) return;
  m_directory = QDir::cleanPath(value);
  QSettings().setValue("downloads/directory", m_directory); emit preferencesChanged();
}
void DownloadService::setDirectoryUrl(const QUrl &url) { if (url.isLocalFile()) setDirectory(url.toLocalFile()); }
void DownloadService::openDirectory() { if (QDir().mkpath(m_directory)) QDesktopServices::openUrl(QUrl::fromLocalFile(m_directory)); }
void DownloadService::setQuality(const QString &value) {
  if (value != "best" && value != "lossless" && value != "mp3") return;
  m_quality = value; QSettings().setValue("downloads/quality", value); emit preferencesChanged();
}
void DownloadService::setEmbedCover(bool v) { m_embedCover = v; QSettings().setValue("downloads/cover", v); emit preferencesChanged(); }
void DownloadService::setWriteMetadata(bool v) { m_writeMetadata = v; QSettings().setValue("downloads/tags", v); emit preferencesChanged(); }
void DownloadService::setVerifyAudio(bool v) { m_verifyAudio = v; QSettings().setValue("downloads/verify", v); emit preferencesChanged(); }
void DownloadService::clearQueue() { m_queue.clear(); emit stateChanged(); }
void DownloadService::downloadCurrentTrack(const Track &track) {
  if (track.id.isEmpty()) return;
  if (m_state == Downloading && m_job.track.id == track.id) return;
  for (const auto &job : m_queue) if (job.track.id == track.id) return;
  if (m_queue.size() >= 500) { notify(QStringLiteral("Очередь скачивания заполнена")); return; }
  m_queue.enqueue(Job{track, m_directory, m_quality, m_embedCover, m_writeMetadata, m_verifyAudio});
  if (m_state != Downloading) startNext(); else emit stateChanged();
}
void DownloadService::startNext() {
  if (m_state == Downloading || m_queue.isEmpty()) return;
  m_job = m_queue.dequeue(); m_state = Downloading; m_progress = 0; m_fallback = false; m_duration = 0;
  m_requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
  m_coverPath.clear(); m_codec.clear(); m_extension.clear(); m_requestedQuality.clear();
  notify(QStringLiteral("Подготовка: %1").arg(m_job.track.title));
  if (toolPath("ffmpeg").isEmpty() || toolPath("ffprobe").isEmpty()) { finish(false, QStringLiteral("Не найдены ffmpeg и ffprobe. Соберите portable-версию обновлённым BUILD_MINGW_V3.bat.")); return; }
  if (m_job.directory.isEmpty() || !QDir().mkpath(m_job.directory)) { finish(false, QStringLiteral("Не удалось создать папку скачивания")); return; }
  m_temp = std::make_unique<QTemporaryDir>(QDir(m_job.directory).filePath(".yamusic-download-XXXXXX"));
  if (!m_temp->isValid()) { finish(false, QStringLiteral("Не удалось создать временную папку")); return; }
  const auto id = m_requestId;
  QTimer::singleShot(20000, this, [this, id]() { if (m_state == Downloading && m_requestId == id) { requestStream(m_job.quality == "mp3" ? "high" : "lossless"); } });
  m_trackService->loadDownloadMetadata(m_job.track.id, id);
}
void DownloadService::requestStream(const QString &quality) {
  m_requestedQuality = quality;
  m_requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
  const auto id = m_requestId;
  QTimer::singleShot(60000, this, [this, id]() { if (m_state == Downloading && m_requestId == id && !m_reply && !m_process) finish(false, QStringLiteral("Истекло время получения ссылки")); });
  m_trackService->loadStreamInfo(m_job.track.id, quality, id, m_job.quality == "best" && quality == "lossless");
}
void DownloadService::downloadAudio(const QString &url, const QString &codec) {
  if (!httpsUrl(QUrl(url))) { finish(false, QStringLiteral("Некорректная ссылка на аудио")); return; }
  m_requestId.clear(); // invalidate metadata/stream callbacks and timers
  m_codec = codecName(codec); m_extension = m_codec;
  const QString sourceExtension = codec == "flac-mp4" ? QStringLiteral("mp4") : m_extension;
  m_inputPath = m_temp->filePath("source." + sourceExtension);
  m_outputPath = m_temp->filePath("result." + m_extension);
  m_input.setFileName(m_inputPath);
  if (!m_input.open(QIODevice::WriteOnly)) { finish(false, QStringLiteral("Не удалось открыть временный файл")); return; }
  auto *reply = m_network->get(requestFor(QUrl(url))); m_reply = reply;
  reply->setReadBufferSize(256 * 1024);
  QTimer::singleShot(600000,Qt::PreciseTimer,reply,[reply](){if(reply->isRunning())reply->abort();});
  notify(QStringLiteral("Скачивание %1: %2").arg(m_codec.toUpper(), m_job.track.title));
  // Bound allocation before reading; use the same drain for the last chunk.
  const auto drain = [this, reply]() -> bool {
    constexpr qint64 limit = 512LL * 1024 * 1024;
    if (reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > limit) return false;
    while (reply->bytesAvailable() > 0) {
      const auto size = m_input.size();
      if (size < 0 || size > limit || reply->bytesAvailable() > limit - size) return false;
      const auto data = reply->read(qMin<qint64>(reply->bytesAvailable(), 256 * 1024));
      if (data.isEmpty() || m_input.write(data) != data.size()) return false;
    }
    return true;
  };
  connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply]() {
    if (m_reply == reply && reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > 512LL * 1024 * 1024)
      finish(false, QStringLiteral("Превышен лимит 512 МБ"));
  });
  connect(reply, &QNetworkReply::readyRead, this, [this, reply, drain]() {
    if (m_reply == reply && !drain())
      finish(false, QStringLiteral("Ошибка записи или превышен лимит 512 МБ"));
  });
  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64 total) {
    if (m_reply == reply && total > 0) { m_progress = qBound(0.0, 0.75 * double(received)/double(total), 0.75); emit stateChanged(); }
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, drain]() {
    if (m_reply != reply) { reply->deleteLater(); return; }
    const auto declared = reply->header(QNetworkRequest::ContentLengthHeader);
    const bool ok = boundedReplyError(reply) == QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 && drain() && m_input.flush() && m_input.size() > 0 && (!declared.isValid() || declared.toLongLong() == m_input.size());
    m_input.close(); m_reply = nullptr; reply->deleteLater();
    if (!ok) { finish(false, QStringLiteral("Ошибка или неполный аудиофайл")); return; }
    inspectInput();
  });
}
QString DownloadService::toolPath(const QString &name) const {
#ifdef Q_OS_WIN
  const auto executable = name + ".exe";
#else
  const auto executable = name;
#endif
  const auto local = QDir(QCoreApplication::applicationDirPath()).filePath(executable);
  if (QFileInfo(local).isFile()) return local;
  return QStandardPaths::findExecutable(executable);
}
void DownloadService::runTool(const QString &tool, const QStringList &args, std::function<void(const QByteArray &)> done) {
  auto *process = new QProcess(this); m_process = process;
  process->setProgram(toolPath(tool)); process->setArguments(args);
  const auto boundedOutput=[this,process](){
    if(m_process!=process)return;
    const auto out=ProcessReadLimits::available(*process,QProcess::StandardOutput);
    const auto err=ProcessReadLimits::available(*process,QProcess::StandardError);
    if(out>4*1024*1024 || err>1024*1024)finish(false,QStringLiteral("Превышен лимит вывода FFmpeg/FFprobe"));
  };
  connect(process,&QProcess::readyReadStandardOutput,this,boundedOutput);
  connect(process,&QProcess::readyReadStandardError,this,boundedOutput);
  connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
    if (m_process == process && error == QProcess::FailedToStart) finish(false, QStringLiteral("Не удалось запустить FFmpeg/FFprobe"));
  });
  connect(process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this, [this, process, done](int code, QProcess::ExitStatus status) {
    if (m_process != process) { process->deleteLater(); return; }
    QByteArray data, errors;
    const bool withinLimit = ProcessReadLimits::append(*process,QProcess::StandardOutput,data,4*1024*1024) &&
      ProcessReadLimits::append(*process,QProcess::StandardError,errors,1024*1024);
    m_process = nullptr; process->deleteLater();
    if (code != 0 || status != QProcess::NormalExit || !withinLimit || !errors.trimmed().isEmpty()) { finish(false, QStringLiteral("Ошибка обработки аудио (%1)").arg(code)); return; }
    done(data);
  });
  QTimer::singleShot(300000, process, [this, process]() { if (m_process == process) finish(false, QStringLiteral("Превышено время обработки аудио")); });
  process->start();
}
void DownloadService::inspectInput() {
  m_progress = 0.78; notify(QStringLiteral("Проверка формата аудио"));
  runTool("ffprobe", probeArgs(m_inputPath), [this](const QByteArray &data) {
    const auto probe = parseProbe(data);
    if (probe.codec != m_codec || !std::isfinite(probe.duration) || probe.duration <= 0 || (m_job.track.durationMs > 0 && std::abs(probe.duration - m_job.track.durationMs/1000.0) > qMax(3.0, m_job.track.durationMs/1000.0 * 0.02))) {
      finish(false, QStringLiteral("Кодек или длительность файла не соответствуют треку")); return;
    }
    m_duration = probe.duration; downloadCover();
  });
}
void DownloadService::downloadCover() {
  const auto url = coverUrl(m_job.track.coverUri);
  if (!m_job.cover || !httpsUrl(url)) { remux(); return; }
  auto *reply = boundedReply(m_network->get(requestFor(url)),16LL*1024*1024,60000); m_reply = reply;
  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64) { if (m_reply == reply && received > 16*1024*1024) reply->abort(); });
  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    if (m_reply != reply) { reply->deleteLater(); return; }
    if (boundedReplyError(reply) == QNetworkReply::NoError && reply->bytesAvailable() <= 16*1024*1024) {
      auto data=boundedReadAll(reply); QBuffer buffer(&data); buffer.open(QIODevice::ReadOnly);
      QImageReader reader(&buffer); const auto size=reader.size();
      QImage image;
      if(size.isValid() && size.width()<=8192 && size.height()<=8192 && qint64(size.width())*size.height()<=16000000) {
        reader.setScaledSize(size.scaled(1000,1000,Qt::KeepAspectRatio)); image=reader.read();
      }
      if (!image.isNull()) {
        const auto path = m_temp->filePath("cover.jpg");
        if (image.scaled(1000,1000,Qt::KeepAspectRatio,Qt::SmoothTransformation).save(path,"JPEG",92)) m_coverPath = path;
      }
    }
    m_reply = nullptr; reply->deleteLater(); remux();
  });
}
void DownloadService::remux() {
  m_progress = 0.85; notify(QStringLiteral("Сохранение без перекодирования аудио"));
  QStringList args{"-nostdin", "-v", "error", "-xerror", "-n", "-i", m_inputPath};
  if (!m_coverPath.isEmpty()) args << "-i" << m_coverPath;
  args << "-map" << "0:a:0";
  if (!m_coverPath.isEmpty()) args << "-map" << "1:v:0" << "-c:v" << "copy" << "-disposition:v:0" << "attached_pic";
  args << "-c:a" << "copy" << "-map_metadata" << "0";
  if (m_job.tags) {
    const auto &track = m_job.track;
    if (!track.title.isEmpty()) args << "-metadata" << ("title=" + track.title);
    const auto artists = artistNames(track).join(", ");
    if (!artists.isEmpty()) args << "-metadata" << ("artist=" + artists);
    if (!track.albums.isEmpty()) {
      const auto &album = track.albums.first();
      if (!album.title.isEmpty()) args << "-metadata" << ("album=" + album.title);
      if (album.year > 0) args << "-metadata" << ("date=" + QString::number(album.year));
    }
  }
  if (m_extension == "mp3") args << "-id3v2_version" << "3";
  args << m_outputPath;
  runTool("ffmpeg", args, [this](const QByteArray &) { inspectOutput(); });
}
void DownloadService::inspectOutput() {
  m_progress = 0.92; notify(QStringLiteral("Проверка сохранённого файла"));
  runTool("ffprobe", probeArgs(m_outputPath), [this](const QByteArray &data) {
    const auto p = parseProbe(data);
    if (p.codec != m_codec || !std::isfinite(p.duration) || p.duration <= 0 || std::abs(p.duration-m_duration) > 0.5) { finish(false, QStringLiteral("Сохранённый файл не прошёл проверку формата и длительности")); return; }
    if (!m_job.verify) { publish(); return; }
    runTool("ffmpeg", {"-nostdin", "-v", "error", "-xerror", "-err_detect", "explode", "-i", m_outputPath, "-map", "0:a:0", "-f", "null", "-"}, [this](const QByteArray &) { publish(); });
  });
}
QString DownloadService::uniqueDestination() const {
  const auto base = safeName(artistNames(m_job.track).join(", ")) + " - " + safeName(m_job.track.title);
  const QDir folder(m_job.directory);
  for (int i=0; i<10000; ++i) {
    const auto path = folder.filePath(base + (i ? QString(" (%1)").arg(i+1) : QString()) + "." + m_extension);
    if (!QFileInfo::exists(path)) return path;
  }
  return {};
}
void DownloadService::publish() {
  const auto dest = uniqueDestination();
  // QFile::rename refuses an existing destination; never remove user files.
  if (dest.isEmpty() || !QFile::rename(m_outputPath, dest)) { finish(false, QStringLiteral("Не удалось сохранить файл; существующие файлы не изменены")); return; }
  QString message = QStringLiteral("Сохранено %1%2: %3").arg(m_codec.toUpper(), m_fallback ? QStringLiteral(" (FLAC недоступен)") : QString(), dest);
  if (m_job.cover && m_coverPath.isEmpty()) message += QStringLiteral(" (без обложки)");
  finish(true, message);
}
void DownloadService::notify(const QString &message) {
  m_status = message;
  // Log only local job state, never audio URLs, credentials or command output.
  const auto logPath = QDir(PortablePaths::root()).filePath("YaMusic-download.log");
  QFile log(logPath);
  bool canLog = true;
  if (log.size() >= 1024 * 1024) {
    const auto previous = logPath + ".1";
    canLog = (!QFile::exists(previous) || QFile::remove(previous)) && QFile::rename(logPath, previous);
  }
  if (canLog && log.open(QIODevice::WriteOnly | QIODevice::Append)) {
    QString safe = message; safe.replace('\n', ' '); safe.replace('\r', ' ');
    log.write((QDateTime::currentDateTime().toString(Qt::ISODate) + " " + safe + "\n").toUtf8());
  }
  emit stateChanged(); emit statusChanged(message);
}
void DownloadService::finish(bool ok, const QString &message) {
  m_requestId.clear();
  if (m_reply) { auto *reply = m_reply.data(); m_reply = nullptr; reply->disconnect(this); reply->abort(); reply->deleteLater(); }
  if (m_process) {
    auto *process = m_process.data(); m_process = nullptr; process->disconnect(this);
    // Keep temporary files alive until the cancelled process really exits.
    if (process->state() != QProcess::NotRunning) {
      auto temp = std::shared_ptr<QTemporaryDir>(std::move(m_temp));
      connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), process,
              [process, temp](int, QProcess::ExitStatus) { process->deleteLater(); });
      process->kill();
    } else process->deleteLater();
  }
  m_input.close(); m_temp.reset(); m_state = ok ? Done : Error; m_progress = ok ? 1.0 : 0.0;
  notify(message); QTimer::singleShot(0, this, [this]() { startNext(); });
}
