#include "PlaybackController.h"

#include "../Core/AudioQualityController.h"
#include "../Yandex/BoundedReply.h"
#include "../MediaControls/MediaControlsFactory.h"
#include "../Player/PlayerService.h"
#include "../Player/StreamProxy.h"
#include "../Player/TrackCache.h"
#include "../Yandex/Catalog/CensorService.h"
#include "../Yandex/Catalog/TrackService.h"
#include "../Yandex/Catalog/LosslessDiagnostics.h"
#include "Preloader.h"
#include "AiPlaybackPolicy.h"
#include "CacheLookupPolicy.h"

#include <QDir>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QImageReader>
#include <QImage>
#include <QBuffer>
#include <QSaveFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QSoundEffect>
#include <QSet>
#include <QSettings>
#include <QThreadPool>
#include <QElapsedTimer>
#include <atomic>
#include <QStringList>

#include <utility>

struct PlaybackController::CacheLookupWork {
  std::atomic<bool> ready{false};
  std::atomic<bool> cancelled{false};
  QString identity, request, quality;
  bool crossfade = false;
  Track track;
  TrackCache::Lookup result;
  QElapsedTimer deadline; // controller thread only
};

struct PlaybackController::CoverWork {
  std::atomic<bool> cancelled{false};
  std::atomic<bool> ready{false};
  bool published = false; // read only after acquiring ready
  quint64 generation = 0;
};
namespace {
// Conservative logical reservation for compressed input, decoded pixels and
// encoder workspace. Not a bound on allocations within Qt/image codecs.
ByteBudget &systemCoverBudget() {
  static ByteBudget budget(320ULL*1024*1024);
  return budget;
}
constexpr std::size_t coverJobReservation = 160ULL*1024*1024;
}

static QString coverCacheDir() {
  return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
         QStringLiteral("/covers");
}

// Шаг проверки перехода: полсекунды достаточно, чтобы не промахнуться
// мимо начала затухания, и незаметно по нагрузке.
static constexpr int kCrossfadeCheckMs = 500;

// Запас на сеть перед началом перехода: поток следующего трека
// запрашивается заранее, чтобы к началу затухания он уже отдавал звук.
static constexpr int kCrossfadeLeadMs = 4000;

// Запрос аудио-потока: играющий трек и трек, готовящийся к переходу,
// ходят одним и тем же путём.
static QNetworkRequest makeStreamRequest(const QString &streamUrl) {
  QNetworkRequest request{QUrl(streamUrl)};

  request.setHeader(
      QNetworkRequest::UserAgentHeader,
      QStringLiteral("YaMusic/1.0 (Qt)"));

  request.setAttribute(
      QNetworkRequest::RedirectPolicyAttribute,
      QNetworkRequest::NoLessSafeRedirectPolicy);

  // Долгие аудио-стримы надёжнее по HTTP/1.1: на HTTP/2 сервер
  // Яндекса сбрасывает соединение («Server refused a stream»),
  // что приводит к обрыву SSL и чтению из закрытого сокета.
  request.setAttribute(
      QNetworkRequest::Http2AllowedAttribute,
      false);
  request.setTransferTimeout(30000);
  request.setRawHeader("Accept-Encoding", "identity");

  return request;
}

static QString coverFilePath(const Track &track) {
  // Hash both ID and URI. Remote identifiers never become path components.
  const auto key = track.id.toUtf8() + '\0' + track.coverUri.toUtf8();
  return coverCacheDir() + QLatin1Char('/') + QString::fromLatin1(
      QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex()) + QStringLiteral(".jpg");
}

PlaybackController::PlaybackController(
    TrackService *trackService,
    PlayerService *playerService,
    QueueService *queueService,
    AudioQualityController *qualityController,
    CensorService *censorService,
    QObject *parent)
    : QObject(parent),
      m_trackService(trackService),
      m_playerService(playerService),
      m_queueService(queueService),
      m_qualityController(qualityController),
      m_censorService(censorService),
      m_coverNetwork(new QNetworkAccessManager(this)),
      m_streamNetwork(new QNetworkAccessManager(this)) {
  Q_ASSERT(m_trackService != nullptr);
  Q_ASSERT(m_playerService != nullptr);
  Q_ASSERT(m_queueService != nullptr);
  Q_ASSERT(m_qualityController != nullptr);

  setupSystemMediaControls();

  // Кэш и предзагрузка: треки после играющего качаются заранее, чтобы
  // следующий стартовал с диска, не дожидаясь сети.
  m_trackCache = std::make_unique<TrackCache>();
  if(!m_trackCache->isolateForConcurrentUse()) qWarning("Audio cache disabled: no isolated directory available");
  m_staleReleaseTimer.setSingleShot(true);
  m_staleReleaseTimer.setInterval(250);
  connect(&m_staleReleaseTimer, &QTimer::timeout, this, &PlaybackController::releaseStaleProxies);
  m_cacheLookupPool.setMaxThreadCount(1);
  m_cacheLookupTimer.setInterval(20);
  connect(&m_cacheLookupTimer, &QTimer::timeout, this, &PlaybackController::finishCacheLookup);
  m_preloader = new Playback::Preloader(m_trackCache.get(), m_trackService, this);
  m_preloader->setQuality(currentQuality());
  connect(m_qualityController, &AudioQualityController::qualityChanged, this, [this]() {
    resetCrossfadeStream();
    m_preloader->setQuality(currentQuality());
    if (m_currentTrack.isLocal()) return;
    // Restart active playback so the new setting takes effect immediately.
    if (!m_currentTrack.id.isEmpty() && (m_state == Playing || m_state == Loading || m_state == Error)) {
      const Track track = m_currentTrack;
      stop();
      playTrack(track);
    } else if (m_state == Paused) {
      m_reloadQualityOnResume = true;
    }
  });

  connect(m_qualityController, &AudioQualityController::mp3FallbackChanged, this, [this]() {
    if (m_currentTrack.isLocal() || currentQuality() != "lossless" || m_currentTrack.id.isEmpty()) return;
    if (m_state == Loading || m_state == Error ||
        (m_state == Playing && m_currentCodec == "mp3" && !m_qualityController->mp3FallbackEnabled())) {
      const Track track = m_currentTrack;
      stop();
      playTrack(track);
    } else if (m_state == Paused) {
      m_reloadQualityOnResume = true;
    }
  });
  connect(m_qualityController, &AudioQualityController::mp3WarningChanged, this, [this]() {
    if(!m_qualityController->mp3WarningEnabled())m_playerService->clearUnlaunchedNativeWarning();
  });
  connect(m_playerService, &PlayerService::sourceAboutToBeDetached, this, [this](QIODevice *device) {
    if (auto *proxy = qobject_cast<StreamProxy *>(device)) proxy->abort();
  });
  connect(m_playerService, &PlayerService::volumeChanged, this, &PlaybackController::syncWarningVolume);
  connect(m_playerService, &PlayerService::mutedChanged, this, &PlaybackController::syncWarningVolume);
  connect(m_playerService, &PlayerService::outputModeChanging, this, [this]() { stop(); });
  connect(m_playerService, &PlayerService::audioRouteChanged, this, [this]() {
    if (m_mp3Warning) m_mp3Warning->setAudioDevice(m_playerService->effectiveAudioDevice());
  });

  connect(m_queueService, &QueueService::queueChanged, this,
          [this]() { updatePreloadWindow(); });

  connect(m_queueService, &QueueService::currentChanged, this,
          [this]() { updatePreloadWindow(); });

  // Проверка «пора переходить»: раз в полсекунды, пока что-то играет.
  // Следующий трек надо завести заранее, до конца текущего, поэтому
  // следим по таймеру, а не по сигналу завершения.
  m_crossfadeTimer.setInterval(kCrossfadeCheckMs);
  connect(&m_crossfadeTimer, &QTimer::timeout, this, &PlaybackController::checkCrossfade);
  connect(m_playerService, &PlayerService::crossfadeSettingsChanged, this, [this]() {
    if (m_state == Playing && m_playerService->crossfadeMs() > 0) m_crossfadeTimer.start();
    else { m_crossfadeTimer.stop(); resetCrossfadeStream(); }
  });

  connect(m_playerService, &PlayerService::crossfadeFinished, this, [this]() {
    m_crossfading = false;
    m_fadingTrack = {};
    // Уходящий трек остановлен — его сетевой поток больше не нужен.
    // Поток приходящего трека теперь играющий, его не трогаем.
    retireProxy(m_fadingProxy);
    m_fadingCacheIdentity.clear();
    updateCacheProtection();
  });

  connect(
      m_playerService,
      &PlayerService::playbackStarted,
      this,
      [this]() {
        if (m_policyStopped) return;
        if (m_startPosition >= 0) {
          const auto position = std::exchange(m_startPosition, qint64(-1));
          m_playerService->seek(position);
        }
        setState(Playing);
        if (!m_currentTrack.isLocal() && currentQuality() == "lossless") LosslessDiagnostics::append(QStringLiteral("PLAYBACK_STARTED codec=%1 id=%2").arg(LosslessDiagnostics::field(m_currentCodec), LosslessDiagnostics::field(m_currentTrack.id)));
        releaseStaleProxies();
      });

  connect(
      m_playerService,
      &PlayerService::playbackPaused,
      this,
      [this]() {
        setState(Paused);
      });

  connect(
      m_playerService,
      &PlayerService::playbackStopped,
      this,
      [this]() {
        setState(Stopped);
      });

  connect(
      m_playerService,
      &PlayerService::playbackFinished,
      this,
      &PlaybackController::handlePlaybackFinished);

  connect(
      m_playerService,
      &PlayerService::errorOccurred,
      this,
      [this](const QString &message) {
        if (m_policyStopped) return;
        // Даже если воспроизведение завершилось ошибкой
        // (например, сетевой/TLS/FFmpeg error), нужно
        // отправить факт прослушивания, если был достигнут
        // минимальный порог.
        maybeReportPlayback();

        if (!m_currentTrack.isLocal() && currentQuality() == "lossless") LosslessDiagnostics::append(QStringLiteral("PLAYER_ERROR (decoder or playback backend)"));
        setState(Error);
        emit playbackError(message);
      });

  connect(m_trackService, &TrackService::streamResolved, this,
          [this](const QString &requestId, const QString &trackId, const QString &url,
                 const QString &codec, int bitrate) {
            if (!requestId.isEmpty() && m_state == Loading && requestId == m_playRequestId && trackId == m_currentTrack.id && trackAllowed(m_currentTrack)) {
              m_playRequestId.clear();
              m_currentCodec = codec;
              m_currentBitrate = bitrate;
              emit streamQualityInfoChanged();
              if (currentQuality() == "lossless" && codec == "mp3") {
                if (!m_qualityController->mp3FallbackEnabled()) {
                  setState(Error);
                  emit playbackError(QStringLiteral("Lossless: переход на MP3 отключён"));
                  return;
                }
                playMp3Warning(trackId, url);
              } else {
                handleStreamUrl(trackId, url);
              }
            } else if (!requestId.isEmpty() && requestId == m_crossfadeRequestId && trackId == m_crossfadeRequestTrackId) {
              m_crossfadeRequestId.clear();
              m_incomingCodec = codec;
              m_incomingBitrate = bitrate;
              startCrossfadeStream(trackId, url);
            }
          });
  connect(m_trackService, &TrackService::streamFailed, this,
          [this](const QString &requestId, const QString &message) {
            if (!requestId.isEmpty() && requestId == m_playRequestId) {
              m_playRequestId.clear();
              setState(Error);
              emit playbackError(message);
            } else if (!requestId.isEmpty() && requestId == m_crossfadeRequestId) {
              m_crossfadeRequestId.clear(); // normal playback retries on transition
            }
          });

  connect(
      m_queueService,
      &QueueService::repeatModeChanged,
      this,
      &PlaybackController::repeatModeChanged);

  connect(
      m_queueService,
      &QueueService::shuffleChanged,
      this,
      &PlaybackController::shuffleChanged);
}

void PlaybackController::shutdown() {
  if (m_shuttingDown) return;
  m_shuttingDown = true;
  if (m_cacheLookup) m_cacheLookup->cancelled.store(true, std::memory_order_release);
  if (m_systemMediaControls) m_systemMediaControls->setEnabled(false);
  cancelCoverWork();
  m_crossfadeTimer.stop();
  if (m_preloader) m_preloader->setEnabled(false);
  disconnect(m_playerService, nullptr, this, nullptr);
  abortStreamProxy();
  m_playerService->stop();
  releaseStaleProxies();
  clearCacheProtection();
}

PlaybackController::~PlaybackController() {
  m_cacheLookupTimer.stop();
  if (m_cacheLookup) m_cacheLookup->cancelled.store(true, std::memory_order_release);
  m_cacheLookupPool.waitForDone(); // directory lease must outlive the reader
  cancelCoverWork();
  if (m_coverReply) {
    auto *reply = m_coverReply.data(); m_coverReply.clear();
    disconnect(reply, nullptr, this, nullptr); reply->abort(); reply->deleteLater();
  }
  cancelMp3Warning();
  // AppController shuts down playback before its PlayerService child is destroyed.
  // The cache must outlive the preloader destructor.
  delete m_preloader;
  m_preloader = nullptr;
  m_staleReleaseTimer.stop();
  for (const auto &proxy : std::as_const(m_staleProxies)) {
    if (!proxy) continue;
    proxy->abort();
    if (proxy) proxy->deleteLater();
  }

  m_staleProxies.clear();
}

Track PlaybackController::currentTrack() const {
  return m_currentTrack;
}

PlaybackController::PlaybackState
PlaybackController::state() const {
  return m_state;
}

QueueService *PlaybackController::queueService() const {
  return m_queueService;
}

SystemMediaControls *
PlaybackController::systemMediaControls() const {
  return m_systemMediaControls.get();
}

TrackCache *PlaybackController::trackCache() const {
  return m_trackCache.get();
}

Playback::Preloader *PlaybackController::preloader() const {
  return m_preloader;
}

QString PlaybackController::currentAudioDetails() const {
  if (m_currentCodec.isEmpty()) return {};
  QStringList parts;
  parts << (m_currentCodec == "flac-mp4" ? QStringLiteral("FLAC / MP4") : m_currentCodec.toUpper());
  if (m_audioInfo.rate > 0) {
    QString rate = QString::number(m_audioInfo.rate / 1000.0, 'f', 3);
    while (rate.endsWith('0')) rate.chop(1);
    if (rate.endsWith('.')) rate.chop(1);
    rate.replace('.', ',');
    parts << rate + QStringLiteral(" кГц");
  }
  if (m_audioInfo.channels > 0) parts << QStringLiteral("%1 кан.").arg(m_audioInfo.channels);
  if (m_audioInfo.bits > 0) parts << QStringLiteral("%1 бит").arg(m_audioInfo.bits);
  const auto durationMs = m_currentTrack.isLocal() ? m_playerService->duration() : qint64(m_currentTrack.durationMs);
  if (m_audioBytes > 0 && durationMs > 0) {
    const auto kbps = qRound64(double(m_audioBytes) * 8.0 / durationMs);
    if (kbps > 0) parts << QStringLiteral("~%1 кбит/с").arg(kbps);
  } else if (m_currentBitrate > 0) parts << QStringLiteral("%1 кбит/с").arg(m_currentBitrate);
  if (!m_currentTrack.isLocal() && currentQuality() == "lossless" && m_currentCodec != "flac" && m_currentCodec != "flac-mp4")
    parts << QStringLiteral("не FLAC");
  return parts.join(QStringLiteral(" · "));
}
void PlaybackController::updateAudioInfo(StreamProxy *proxy) {
  if (!proxy || proxy != m_streamProxy) return;
  m_audioInfo = proxy->audioInfo();
  m_audioBytes = proxy->audioByteSize();
  emit streamQualityInfoChanged();
}
void PlaybackController::updateAudioInfo(const QString &path) {
  m_audioInfo = {}; m_audioBytes = -1;
  QFile f(path);
  if (f.open(QIODevice::ReadOnly)) {
    m_audioBytes = f.size();
    const auto codec = m_currentCodec.toLatin1();
    m_audioInfo = AudioStreamInfo::inspect([&f](uint64_t offset, size_t count) {
      if (!f.seek(static_cast<qint64>(offset))) return std::string{};
      return f.read(static_cast<qint64>(count)).toStdString();
    }, static_cast<uint64_t>(m_audioBytes), {codec.constData(), static_cast<size_t>(codec.size())});
  }
  emit streamQualityInfoChanged();
}

QString PlaybackController::currentCodec() const {
  return m_currentCodec;
}

int PlaybackController::currentBitrate() const {
  return m_currentBitrate;
}

void PlaybackController::setTrackPolicy(std::function<bool(const Track &)> allowed,
                                        std::function<bool()> ready) {
  m_trackAllowed = std::move(allowed);
  m_policyReady = std::move(ready);
}

bool PlaybackController::policyReady() const {
  return !m_policyReady || m_policyReady();
}

bool PlaybackController::trackAllowed(const Track &track) const {
  return track.isLocal() || (policyReady() && (!m_trackAllowed || m_trackAllowed(track)));
}

void PlaybackController::stopForPolicy(const QString &message) {
  m_policyStopped = true;
  stop();
  setState(Stopped);
  emit playbackError(message);
}

bool PlaybackController::playAllowedFrom(int start, int direction, bool wrap, bool continueRadio) {
  if (m_queueService->sourceType() != QStringLiteral("local") && !policyReady()) {
    stopForPolicy(QStringLiteral("AI-фильтр: база недоступна. Обновите базу и нажмите Play."));
    return true;
  }
  const auto tracks = m_queueService->tracks();
  const int index = Playback::findAllowed(int(tracks.size()), start, direction, wrap,
      [this, &tracks](int i) { return !tracks.at(i).id.isEmpty() && trackAllowed(tracks.at(i)); },
      [this, &tracks](int i) { if (!tracks.at(i).id.isEmpty()) emit trackRejected(tracks.at(i)); });
  if (index >= 0) {
    m_queueService->setCurrentIndex(index);
    playTrack(tracks.at(index));
    return true;
  }
  const bool inspected = !tracks.isEmpty() && (wrap || (start >= 0 && start < tracks.size()));
  if (!inspected) return false;
  if (direction < 0 && !m_currentTrack.id.isEmpty() && trackAllowed(m_currentTrack)) return false;
  stopForPolicy(QStringLiteral("AI-фильтр: в оставшейся очереди нет разрешённых треков"));
  const QString type = m_queueService->sourceType();
  if (continueRadio && (type == "myWave" || type == "station" || type == "artistRadio") &&
      ++m_rejectedBatches <= 3) {
    m_queueService->setCurrentIndex(int(tracks.size()) - 1);
    emit playlistExhausted(type, m_queueService->sourceTitle());
  }
  return true;
}

void PlaybackController::refreshTrackPolicy() {
  if (m_restoredPosition >= 0) return;
  resetCrossfadeStream();
  updatePreloadWindow();
  const bool active = m_state == Playing || m_state == Loading || m_state == Paused;
  if (!active || m_currentTrack.id.isEmpty() || m_currentTrack.isLocal()) return;
  if (!policyReady()) {
    stopForPolicy(QStringLiteral("AI-фильтр: база ещё не загружена"));
    return;
  }
  if (!trackAllowed(m_currentTrack)) {
    const Track blocked = m_currentTrack;
    if (m_state == Paused) {
      emit trackRejected(blocked);
      stopForPolicy(QStringLiteral("AI-фильтр: текущий трек заблокирован"));
    } else {
      playTrack(blocked);
    }
  } else if (m_crossfading && !m_fadingTrack.id.isEmpty() && !trackAllowed(m_fadingTrack)) {
    const Track current = m_currentTrack;
    const bool paused = m_state == Paused;
    emit trackRejected(m_fadingTrack);
    stop();
    if (!paused) playTrack(current);
    else m_policyStopped = true;
  }
}

void PlaybackController::restoreTrack(const Track &track, qint64 position) {
  if (track.id.isEmpty()) return;
  m_currentTrack = track;
  m_restoredPosition = qBound(qint64(0), position,
      track.durationMs > 0 ? qint64(track.durationMs - 1) : qint64(86400000));
  m_playerService->setTrackDuration(track.durationMs);
  emit currentTrackChanged();
  setState(Paused);
}

bool PlaybackController::seekRestored(qint64 position) {
  if (m_restoredPosition < 0) return false;
  m_restoredPosition = qBound(qint64(0), position,
      m_currentTrack.durationMs > 0 ? qint64(m_currentTrack.durationMs - 1) : qint64(86400000));
  return true;
}

void PlaybackController::playTrack(const Track &track, qint64 startPosition) {
  m_restoredPosition = -1;
  m_startPosition = -1;
  m_reloadQualityOnResume = false;
  if (track.id.isEmpty()) {
    setState(Error);
    emit playbackError("Некорректный трек");
    return;
  }

  if (!track.isLocal() && !policyReady()) {
    stopForPolicy(QStringLiteral("AI-фильтр: база ещё не загружена. Обновите базу и нажмите Play."));
    return;
  }
  if (!trackAllowed(track)) {
    if (!m_currentTrack.id.isEmpty() && !trackAllowed(m_currentTrack)) {
      m_policyStopped = true;
      stop();
    }
    // The selected track is rejected before resolving its URL or reading cache.
    const auto tracks = m_queueService->tracks();
    int start = m_queueService->currentIndex();
    if (start < 0 || start >= tracks.size() || tracks.at(start).id != track.id) {
      start = -1;
      for (int i = 0; i < tracks.size(); ++i) {
        if (tracks.at(i).id == track.id) { start = i; break; }
      }
    }
    if (start >= 0) {
      playAllowedFrom(start, 1, m_queueService->repeatMode() == QueueService::RepeatAll, true);
    } else {
      emit trackRejected(track);
      stopForPolicy(QStringLiteral("AI-фильтр: трек заблокирован"));
    }
    return;
  }
  m_policyStopped = false;
  m_rejectedBatches = 0;
  if (!m_currentTrack.id.isEmpty())
    maybeReportPlayback();

  resetReportState();

  const QList<Track> queueTracks =
      m_queueService->tracks();

  // Explicit queue selection already identifies the occurrence, not merely its track ID.
  if (m_queueService->currentTrack().id != track.id) {
    for (int i = 0; i < queueTracks.size(); ++i) {
      if (queueTracks.at(i).id == track.id) {
        m_queueService->setCurrentIndex(i);
        break;
      }
    }
  }

  // Stop the previous voice before its metadata is replaced. Only the
  // dedicated crossfade path may overlap two tracks.
  abortStreamProxy();
  m_playerService->stop();
  releaseStaleProxies();
  clearCacheProtection();
  m_crossfading = false;
  m_fadingTrack = {};

  m_currentTrack = track;
  if (startPosition >= 0)
    m_startPosition = qBound(qint64(0), startPosition,
        track.durationMs > 0 ? qint64(track.durationMs - 1) : qint64(86400000));
  m_playerService->setNextNormalization(track.id, track.normalization);
  m_audioInfo = {};
  m_audioBytes = -1;
  m_currentCodec.clear();
  m_currentBitrate = 0;
  emit streamQualityInfoChanged();
  m_playerService->setTrackDuration(track.durationMs);

  emit currentTrackChanged();

  setState(Loading);

  if (track.isLocal()) {
    const QFileInfo file(track.localPath);
    if (!file.isFile() || !file.isReadable()) {
      setState(Error);
      emit playbackError(tr("Локальный аудиофайл недоступен"));
      return;
    }
    m_currentCodec = file.suffix().toLower();
    updateAudioInfo(track.localPath);
    // A CUE segment must never silently become whole-file playback.
    if(track.cueStartFrame>=0){m_audioBytes=-1;emit streamQualityInfoChanged();m_playerService->playLocalCue(track.localPath,track.cueStartFrame,track.cueEndFrame);}
    else m_playerService->playUrl(QUrl::fromLocalFile(track.localPath).toString());
    return;
  }

  if (m_trackService == nullptr) {
    setState(Error);
    emit playbackError("TrackService недоступен");
    return;
  }

  const QString quality = currentQuality();

  // Подмена цензурной версии: если включён censorBypass и для трека есть
  // нецензурная замена (и пользователь не выбрал «оригинал») — играем её
  // напрямую, не запрашивая стрим Яндекса.
  if (quality != "lossless" && wouldReplaceForCensor(track)) {
    const QString replacementUrl = m_censorService->replacementUrl(track.id);

    if (!replacementUrl.isEmpty()) {
      m_audioInfo = {};
      m_audioBytes = -1;
      m_currentCodec.clear();
      m_currentBitrate = 0;
      emit streamQualityInfoChanged();
      // Loudness metadata belongs to the original recording, not its replacement.
      m_playerService->setNextNormalization(track.id, {});
      playStream(track.id, replacementUrl);
      updatePreloadWindow();
      return;
    }
  }

  // Трек, который успел скачаться заранее, играет с диска: старт без
  // ожидания сети. Проверяем после подмены версии, иначе играла бы
  // цензурная копия.
  lookupCacheOrStream(track, quality);
}

void PlaybackController::requestNetworkTrack(const Track &track, const QString &quality) {
  m_playRequestId = QUuid::createUuid().toString();
  m_trackService->loadStreamInfo(track.id, quality, m_playRequestId,
      quality == "lossless" && m_qualityController->mp3FallbackEnabled());
  updatePreloadWindow();
}

void PlaybackController::lookupCacheOrStream(const Track &track, const QString &quality) {
  if (!m_trackCache->enabled() || m_cacheLookup) {
    requestNetworkTrack(track, quality); return;
  }
  auto job = std::make_shared<CacheLookupWork>();
  job->track = track; job->quality = quality;
  job->identity = TrackCache::identityFor(track.id, quality);
  job->request = m_playRequestId = QUuid::createUuid().toString();
  m_cacheLookup = job;
  job->deadline.start();
  updateCacheProtection();
  const auto directory = m_trackCache->directory();
  m_cacheLookupPool.start([job, directory]() {
    job->result = TrackCache::verifyLookup(directory, job->identity, &job->cancelled);
    job->ready.store(true, std::memory_order_release);
  });
  m_cacheLookupTimer.start();
}

void PlaybackController::finishCacheLookup() {
  if (!m_cacheLookup) return;
  auto job = m_cacheLookup;
  if (job->crossfade) {
    if (m_shuttingDown || job->request != m_crossfadeLookupToken)
      job->cancelled.store(true, std::memory_order_release);
    if (!job->ready.load(std::memory_order_acquire)) return;
    m_cacheLookupTimer.stop();
    const bool current = !m_shuttingDown && job->request == m_crossfadeLookupToken &&
        currentQuality() == job->quality && m_queueService->hasNext() &&
        m_queueService->trackAt(m_queueService->currentIndex() + 1).id == job->track.id &&
        m_queueService->repeatMode() != QueueService::RepeatOne && trackAllowed(job->track) &&
        !wouldReplaceForCensor(job->track);
    if (current && !job->result.path.isEmpty()) m_crossfadeCandidate = job;
    m_cacheLookup.reset();
    updateCacheProtection();
    return;
  }
  const bool sameIntent = !m_shuttingDown && m_state == Loading &&
      m_playRequestId == job->request && m_currentTrack.id == job->track.id &&
      currentQuality() == job->quality;
  const auto decision = Playback::cacheLookupDecision(sameIntent,
      sameIntent && trackAllowed(m_currentTrack),
      job->ready.load(std::memory_order_acquire), job->deadline.elapsed());
  using Action = Playback::CacheLookupDecision::Action;
  if (!sameIntent || decision.action == Action::Stream || decision.action == Action::PolicyStop)
    job->cancelled.store(true, std::memory_order_release);
  // Slow disk or superseded intent: retain the slot and the file protection
  // until the worker really exits, even when playback has moved on.
  const auto path = decision.action == Action::AcceptOrStream
      ? m_trackCache->acceptLookup(job->result) : QString();
  if (decision.releaseSlot) {
    m_cacheLookupTimer.stop();
    if (!path.isEmpty()) m_playingCacheIdentity = job->identity;
    m_cacheLookup.reset();
    updateCacheProtection();
  }
  if (decision.action == Action::PolicyStop) {
    stopForPolicy(QStringLiteral("AI-фильтр: трек заблокирован")); return;
  }
  if (decision.action == Action::Stream) { requestNetworkTrack(job->track, job->quality); return; }
  if (decision.action != Action::AcceptOrStream) return;
  if (!path.isEmpty()) {
    m_playRequestId.clear();
    playCachedFile(job->track, path);
    updatePreloadWindow();
  } else {
    requestNetworkTrack(job->track, job->quality);
  }
}

void PlaybackController::playFromSource(
    const QList<Track> &tracks,
    int index,
    const QString &sourceTitle,
    const QString &sourceType) {
  if (index < 0 || index >= tracks.size()) {
    setState(Error);
    emit playbackError("Некорректный индекс трека");
    return;
  }

  const Track track = tracks.at(index);

  if (track.id.isEmpty()) {
    setState(Error);
    emit playbackError("Некорректный трек");
    return;
  }

  if (!m_queueService->replaceTracks(tracks, index, sourceTitle, sourceType)) return;
  playTrack(m_queueService->currentTrack());
}

void PlaybackController::playQueueAt(int index) {
  if (!m_queueService->setCurrentIndex(index)) return;
  m_rejectedBatches = 0;
  playQueue();
}

void PlaybackController::playQueue() {
  const Track track =
      m_queueService->currentTrack();

  if (track.id.isEmpty()) {
    setState(Error);
    emit playbackError("Очередь пуста");
    return;
  }

  playTrack(track);
}

void PlaybackController::playCurrent() {
  if (m_currentTrack.id.isEmpty()) {
    playQueue();
    return;
  }

  playTrack(m_currentTrack);
}

void PlaybackController::pause() {
  emit playbackIntentCancelled();
  resetCrossfadeStream();
  if (m_state == Loading || m_mp3Warning) {
    abortStreamProxy();
    m_playerService->stop();
    releaseStaleProxies();
    clearCacheProtection();
    m_reloadQualityOnResume = true;
    setState(Paused);
    return;
  }
  maybeReportPlayback();
  m_playerService->pause();
}

void PlaybackController::resume() {
  if (m_state == Loading) return;
  if (m_restoredPosition >= 0) {
    if (!m_currentTrack.isLocal() && !policyReady()) {
      emit playbackError(QStringLiteral("AI-фильтр: база ещё не загружена. Обновите базу и нажмите Play."));
      return;
    }
    const Track track = m_currentTrack;
    playTrack(track, m_restoredPosition);
    return;
  }
  if (m_currentTrack.id.isEmpty()) { playQueue(); return; }
  if ((!m_currentTrack.isLocal() && !policyReady()) || m_policyStopped ||
      (!m_currentTrack.id.isEmpty() && !trackAllowed(m_currentTrack))) {
    m_rejectedBatches = 0;
    playQueue();
    return;
  }
  if ((m_reloadQualityOnResume || m_state == Stopped || m_state == Error) && !m_currentTrack.id.isEmpty()) {
    const Track track = m_currentTrack;
    stop();
    playTrack(track);
    return;
  }
  m_playerService->play();
}

void PlaybackController::stop() {
  m_restoredPosition = -1;
  m_startPosition = -1;
  emit playbackIntentCancelled();
  maybeReportPlayback();
  abortStreamProxy();
  m_playerService->stop();
  releaseStaleProxies();
  clearCacheProtection();
  m_crossfading = false;
  m_fadingTrack = {};
  setState(Stopped);
}

bool PlaybackController::next() {
  if (playAllowedFrom(m_queueService->currentIndex() + 1, 1,
      m_queueService->repeatMode() == QueueService::RepeatAll, true)) return true;
  if (m_queueService->sourceType() != QStringLiteral("myWave")) return false;
  emit playlistExhausted(m_queueService->sourceType(), m_queueService->sourceTitle());
  return true;
}

bool PlaybackController::previous() {
  return playAllowedFrom(m_queueService->currentIndex() - 1, -1,
      m_queueService->repeatMode() == QueueService::RepeatAll, false);
}

void PlaybackController::setRepeatMode(
    QueueService::RepeatMode mode) {
  m_queueService->setRepeatMode(mode);
}

QueueService::RepeatMode
PlaybackController::repeatMode() const {
  return m_queueService->repeatMode();
}

void PlaybackController::cycleRepeatMode() {
  m_queueService->cycleRepeatMode();
}

bool PlaybackController::shuffleEnabled() const {
  return m_queueService->shuffleEnabled();
}

void PlaybackController::setShuffleEnabled(
    bool enabled) {
  m_queueService->setShuffleEnabled(enabled);
}

void PlaybackController::toggleShuffle() {
  m_queueService->toggleShuffle();
}

void PlaybackController::setState(
    PlaybackState state) {
  if (m_state == state)
    return;

  m_state = state;
  if (state == Playing && m_playerService->crossfadeMs() > 0) m_crossfadeTimer.start();
  else m_crossfadeTimer.stop();
  emit stateChanged();
}

void PlaybackController::handleStreamUrl(
    const QString &trackId,
    const QString &url) {
  if (trackId.isEmpty()) {
    return;
  }

  // Поток следующего трека под предстоящий переход: он ещё не текущий.
  if (trackId == m_crossfadeRequestTrackId &&
      trackId != m_currentTrack.id) {
    startCrossfadeStream(trackId, url);
    return;
  }

  if (trackId != m_currentTrack.id) {
    return;
  }

  if (url.trimmed().isEmpty()) {
    setState(Error);
    emit playbackError("Stream URL пуст");
    return;
  }

  if (m_playerService == nullptr) {
    setState(Error);
    emit playbackError(
        "PlayerService недоступен");
    return;
  }

  playStream(trackId, url);
}

void PlaybackController::playStream(
    const QString &trackId,
    const QString &streamUrl) {
  if (trackId.isEmpty() ||
      streamUrl.trimmed().isEmpty()) {
    setState(Error);
    emit playbackError(
        "Stream play: empty args");
    return;
  }

  abortStreamProxy();

  StreamProxy *proxy = openStreamProxy(streamUrl, m_currentCodec);

  if (proxy == nullptr) {
    setState(Error);
    emit playbackError(
        "Stream play: empty args");
    return;
  }

  m_streamProxy = proxy;
  m_pendingStreamTrackId = trackId;

  const QPointer<StreamProxy> guard(proxy);
  connect(proxy, &StreamProxy::networkError, this, [this, guard](const QString &message) {
    if (guard) handleProxyError(guard.data(), message);
  });
  connect(proxy, &StreamProxy::validatedReady, this, [this, guard, trackId]() {
    if (guard && guard.data() == m_streamProxy && m_state == Loading &&
        m_currentTrack.id == trackId && trackAllowed(m_currentTrack) && !m_playerService->nativeOutput())
      m_playerService->playDevice(guard.data());
  });
  // Native helper takes only a fully received local file; never forwards signed URLs.
  const auto nativeStarted=std::make_shared<bool>(false);
  connect(proxy,&StreamProxy::audioInfoAvailable,this,[this,guard,trackId,nativeStarted](){
    if(*nativeStarted||!m_playerService->nativeOutput()||!guard||guard.data()!=m_streamProxy||m_state!=Loading||m_currentTrack.id!=trackId||!trackAllowed(m_currentTrack))return;
    const auto snapshot=guard->completedAudio();if(snapshot.bytes.isEmpty())return;
    *nativeStarted=true;m_playerService->playNativeBytes(snapshot.bytes);
    // Native helper has its own file; the full in-memory network buffer is no longer needed.
    if(guard && guard.data()==m_streamProxy)retireProxy(m_streamProxy);
  });
}

StreamProxy *PlaybackController::openStreamProxy(
    const QString &streamUrl, const QString &codec) {
  if (streamUrl.trimmed().isEmpty())
    return nullptr;

  QNetworkReply *reply =
      m_streamNetwork->get(makeStreamRequest(streamUrl));

  reply->setReadBufferSize(1024 * 1024);
  QTimer::singleShot(600000,Qt::PreciseTimer,reply,[reply](){if(reply->isRunning())reply->abort();});

  auto *proxy = new StreamProxy(this);

  connect(proxy, &StreamProxy::audioInfoAvailable, this, [this, proxy]() { updateAudioInfo(proxy); });
  proxy->setReply(reply, codec);

  return proxy;
}

void PlaybackController::retireProxy(StreamProxy *&proxy) {
  if (proxy == nullptr)
    return;

  QPointer<StreamProxy> retired(proxy);
  proxy = nullptr;
  retired->disconnect(this);
  retired->abort();
  if (retired) m_staleProxies.append(retired);
  if (!m_shuttingDown) m_staleReleaseTimer.start(0);
}

void PlaybackController::syncWarningVolume() {
  if (m_mp3Warning) {
    m_mp3Warning->setVolume(m_playerService->volume() * 0.55f);
    m_mp3Warning->setMuted(m_playerService->isMuted());
  }
}

void PlaybackController::cancelMp3Warning() {
  auto *sound = m_mp3Warning;
  m_mp3Warning = nullptr;
  if (!sound) return;
  sound->disconnect(this);
  sound->stop();
  sound->deleteLater();
}

void PlaybackController::playMp3Warning(const QString &trackId, const QString &url) {
  cancelMp3Warning();
  if (!m_qualityController->mp3WarningEnabled()) {
    handleStreamUrl(trackId, url);
    return;
  }
  if(m_playerService->nativeOutput()){
    m_playerService->setNativeWarningPending();
    handleStreamUrl(trackId,url);
    return;
  }
  auto *sound = new QSoundEffect(this);
  m_mp3Warning = sound;
  sound->setAudioDevice(m_playerService->effectiveAudioDevice());
  sound->setLoopCount(1);
  syncWarningVolume();
  // MP3 fallback is normal playback, not a playback error.
  const auto started = std::make_shared<bool>(false);
  const auto finish = [this, sound, trackId, url](bool ok, bool skipped=false) {
    if (m_mp3Warning != sound) return;
    cancelMp3Warning();
    if (m_state != Loading || m_currentTrack.id != trackId || !trackAllowed(m_currentTrack) ||
        currentQuality() != "lossless" || !m_qualityController->mp3FallbackEnabled()) return;
    LosslessDiagnostics::append(QStringLiteral("MP3_WARNING_%1 id=%2")
        .arg(skipped ? QStringLiteral("SKIPPED") : ok ? QStringLiteral("FINISHED") : QStringLiteral("FAILED"), LosslessDiagnostics::field(trackId)));
    // A failed notification is logged above; it must not interrupt playback.
    // Never block music indefinitely if the notification audio device fails.
    handleStreamUrl(trackId, url);
  };
  // Bound to this sound instance; cancelled/replaced warnings cannot release
  // an old URL. Disabling only the warning does not disable MP3 fallback.
  connect(m_qualityController, &AudioQualityController::mp3WarningChanged, sound, [this, finish]() {
    if(!m_qualityController->mp3WarningEnabled())finish(true,true);
  });
  connect(sound, &QSoundEffect::playingChanged, this, [sound, started, finish]() {
    if (sound->isPlaying()) *started = true;
    else if (*started) finish(sound->status() != QSoundEffect::Error);
  });
  connect(sound, &QSoundEffect::statusChanged, this, [this, sound, finish]() {
    if (m_mp3Warning != sound) return;
    if (sound->status() == QSoundEffect::Ready && !sound->isPlaying()) sound->play();
    else if (sound->status() == QSoundEffect::Error) finish(false);
  });
  // Per-instance context prevents an old timeout from releasing a newer track.
  QTimer::singleShot(5000, sound, [finish]() { finish(false); });
  sound->setSource(QUrl(QStringLiteral("qrc:/yamusic/notifications/mp3-warning.wav")));
}

void PlaybackController::abortStreamProxy() {
  cancelMp3Warning();
  m_playRequestId.clear();
  retireProxy(m_streamProxy);
  retireProxy(m_fadingProxy);

  m_pendingStreamTrackId.clear();

  resetCrossfadeStream();
}

void PlaybackController::releaseStaleProxies() {
  for (auto it = m_staleProxies.begin(); it != m_staleProxies.end();) {
    if (!*it) { it = m_staleProxies.erase(it); continue; }
    if (m_playerService->usesDevice(it->data())) { ++it; continue; }
    (*it)->deleteLater();
    it = m_staleProxies.erase(it);
  }
  // Recheck even if no more playback events arrive after detach.
  if (!m_staleProxies.isEmpty() && !m_shuttingDown) m_staleReleaseTimer.start(250);
  else m_staleReleaseTimer.stop();
}

void PlaybackController::playCachedFile(const Track &track, const QString &path) {
  const QString identity = TrackCache::identityFor(track.id, currentQuality());
  m_playingCacheIdentity = identity;
  updateCacheProtection();

  // Отметка «играли»: индекс использования не меняет метаданные аудио.
  m_trackCache->touch(identity);
  // Кодек и битрейт лежат рядом с файлом: через сеть о них уже не спросить.
  m_trackCache->loadMeta(identity, &m_currentCodec, &m_currentBitrate);
  const auto suffix = QFileInfo(path).suffix().toLower();
  if (currentQuality() == "lossless") {
    const QString actual = suffix == "m4a" ? "flac-mp4" : "flac";
    if (m_currentCodec != actual) m_currentBitrate = 0;
    m_currentCodec = actual;
    LosslessDiagnostics::append(QStringLiteral("CACHE_FLAC id=%1").arg(LosslessDiagnostics::field(track.id)));
  } else if (suffix != "m4a" && m_currentCodec != suffix) {
    m_currentCodec = suffix;
    m_currentBitrate = 0;
  } else if (suffix == "m4a" && m_currentCodec != "aac" && m_currentCodec != "he-aac" &&
             m_currentCodec != "flac-mp4" && m_currentCodec != "m4a") {
    m_currentCodec = "m4a";
    m_currentBitrate = 0;
  }
  updateAudioInfo(path);
  m_playerService->setTrackDuration(track.durationMs);
  m_playerService->playUrl(QUrl::fromLocalFile(path).toString());
}

void PlaybackController::updateCacheProtection() {
  QSet<QString> ids;
  if (!m_playingCacheIdentity.isEmpty()) ids.insert(m_playingCacheIdentity);
  if (!m_fadingCacheIdentity.isEmpty()) ids.insert(m_fadingCacheIdentity);
  if (m_cacheLookup) ids.insert(m_cacheLookup->identity);
  if (m_crossfadeCandidate) ids.insert(m_crossfadeCandidate->identity);
  m_trackCache->setProtectedIdentities(ids);
}

void PlaybackController::clearCacheProtection() {
  m_playingCacheIdentity.clear();
  m_fadingCacheIdentity.clear();
  updateCacheProtection();
}

void PlaybackController::updatePreloadWindow() {
  if (m_preloader == nullptr) return;

  const QList<Track> queueTracks = m_queueService->tracks();
  const int currentIndex = m_queueService->currentIndex();
  QList<Track> upcoming;
  QSet<QString> seen;

  for (int i = currentIndex + 1; i < queueTracks.size() && upcoming.size() < Playback::Preloader::kMaxAheadCount; ++i) {
    const Track &track = queueTracks.at(i);

    if (track.isLocal() || track.id.isEmpty() || seen.contains(track.id) || !trackAllowed(track)) continue;
    // Треки без прав сервер не отдаст — качать их нечего.
    if (!track.available) continue;
    // Заменённая версия играет с чужого адреса, из кэша не заиграет.
    if (wouldReplaceForCensor(track)) continue;

    seen.insert(track.id);
    upcoming.append(track);
  }

  m_preloader->setUpcoming(upcoming);
}

bool PlaybackController::wouldReplaceForCensor(const Track &track) const {
  if (currentQuality() == "lossless") return false; // unknown codec of external replacement
  if (m_censorService == nullptr || m_qualityController == nullptr) return false;
  if (track.isLocal() || track.id.isEmpty()) return false;
  if (!m_qualityController->censorBypass()) return false;
  if (m_qualityController->prefersOriginal(track.id)) return false;

  return !m_censorService->replacementUrl(track.id).isEmpty();
}

void PlaybackController::checkCrossfade() {
  // The initial local-folder implementation intentionally uses normal track transitions.
  if (m_currentTrack.isLocal() || m_queueService->sourceType() == QStringLiteral("local")) return;
  if (m_crossfading) return;
  if (m_state != Playing) return;
  const auto pendingTrack = m_crossfadeRequestTrackId.isEmpty()
      ? m_crossfadeLookupTrackId : m_crossfadeRequestTrackId;
  if (!pendingTrack.isEmpty() &&
      (!m_queueService->hasNext() ||
       m_queueService->trackAt(m_queueService->currentIndex() + 1).id != pendingTrack ||
       m_queueService->repeatMode() == QueueService::RepeatOne))
    resetCrossfadeStream();

  const int fadeMs = m_playerService->crossfadeMs();

  if (fadeMs <= 0) return;
  // Повтор одного трека перехода не предполагает.
  if (m_queueService->repeatMode() == QueueService::RepeatOne) return;
  if (!m_queueService->hasNext()) return;

  const qint64 duration = m_playerService->duration();

  // Короткие треки не сшиваем: переход занял бы половину песни.
  if (duration <= fadeMs + 2000) return;

  const qint64 position = m_playerService->position();

  const Track nextTrack = m_queueService->trackAt(m_queueService->currentIndex() + 1);

  if (nextTrack.id.isEmpty() || !trackAllowed(nextTrack)) {
    resetCrossfadeStream();
    return;
  }

  // Verify the next cache entry before the fade, using the same bounded
  // worker slot as ordinary playback. Never hash the file on the UI timer.
  if (position < duration - fadeMs - kCrossfadeLeadMs) {
    if (!m_crossfadeLookupTrackId.isEmpty() || !m_crossfadeRequestTrackId.isEmpty()) resetCrossfadeStream();
    return;
  }
  if (m_crossfadeCandidate) {
    if (position < duration - fadeMs) return;
    auto job = m_crossfadeCandidate;
    const auto path = job->quality == currentQuality() && job->track.id == nextTrack.id &&
        !wouldReplaceForCensor(nextTrack) ? m_trackCache->acceptLookup(job->result) : QString();
    if (!path.isEmpty()) { beginCrossfade(nextTrack, path); return; }
    m_crossfadeCandidate.reset();
    updateCacheProtection();
  }
  if (m_crossfadeRequestTrackId.isEmpty() && m_crossfadeLookupTrackId.isEmpty() &&
      !m_cacheLookup && m_trackCache->enabled() && !wouldReplaceForCensor(nextTrack)) {
    auto job = std::make_shared<CacheLookupWork>();
    job->crossfade = true; job->track = nextTrack; job->quality = currentQuality();
    job->identity = TrackCache::identityFor(nextTrack.id, job->quality);
    job->request = m_crossfadeLookupToken = QUuid::createUuid().toString();
    m_crossfadeLookupTrackId = nextTrack.id;
    m_cacheLookup = job;
    job->deadline.start();
    updateCacheProtection();
    const auto directory = m_trackCache->directory();
    m_cacheLookupPool.start([job, directory]() {
      job->result = TrackCache::verifyLookup(directory, job->identity, &job->cancelled);
      job->ready.store(true, std::memory_order_release);
    });
    m_cacheLookupTimer.start();
    // If already in the fade window, start the network fallback below.
  }
  if (m_cacheLookup && m_cacheLookup->crossfade && Playback::waitForCrossfadeLookup(
      m_cacheLookup->request == m_crossfadeLookupToken, m_cacheLookup->deadline.elapsed(),
      position < duration - fadeMs)) return;

  // Трек без прав сервер не отдаст — качать его нечего.
  if (!nextTrack.available) return;

  // Нескачанный трек тянем потоком: запрос уходит с запасом на сеть, а
  // затухание начинается, когда поток готов отдавать звук. Иначе переход
  // открывался бы тишиной, пока подтягивается сеть.
  if (m_crossfadeRequestTrackId != nextTrack.id) {
    if (position < duration - fadeMs - kCrossfadeLeadMs) return;

    requestCrossfadeStream(nextTrack);
    return;
  }

  if (position < duration - fadeMs) return;
  if (m_incomingProxy == nullptr || !m_incomingProxy->isPrimed()) return;

  beginStreamedCrossfade(nextTrack, m_incomingProxy);
}

QString PlaybackController::currentQuality() const {
  return m_qualityController ? m_qualityController->quality()
                             : QStringLiteral("high");
}

void PlaybackController::requestCrossfadeStream(const Track &nextTrack) {
  resetCrossfadeStream();
  if (!trackAllowed(nextTrack)) return;

  if (m_trackService == nullptr) return;

  m_crossfadeRequestTrackId = nextTrack.id;

  // Заменённая версия играет с чужого адреса: поток берём сразу по ней,
  // у Яндекса такой трек не спрашиваем.
  if (currentQuality() != "lossless" && wouldReplaceForCensor(nextTrack)) {
    const QString replacementUrl = m_censorService->replacementUrl(nextTrack.id);

    if (!replacementUrl.isEmpty()) {
      startCrossfadeStream(nextTrack.id, replacementUrl);
      return;
    }
  }

  m_crossfadeRequestId = QUuid::createUuid().toString();
  m_trackService->loadStreamInfo(nextTrack.id, currentQuality(), m_crossfadeRequestId);
}

void PlaybackController::startCrossfadeStream(const QString &trackId, const QString &url) {
  if (trackId != m_crossfadeRequestTrackId) return;
  if (!m_queueService->hasNext()) return;
  const Track candidate = m_queueService->trackAt(m_queueService->currentIndex() + 1);
  if (candidate.id != trackId || !trackAllowed(candidate)) return;
  if (m_incomingProxy != nullptr) return;
  if (url.trimmed().isEmpty()) return;

  StreamProxy *proxy = openStreamProxy(url, m_incomingCodec);

  if (proxy == nullptr) return;

  m_incomingProxy = proxy;

  const QPointer<StreamProxy> guard(proxy);
  connect(proxy, &StreamProxy::networkError, this, [this, guard](const QString &message) {
    if (guard) handleProxyError(guard.data(), message);
  });
}

void PlaybackController::handleProxyError(StreamProxy *proxy, const QString &message) {
  if (m_shuttingDown) return;
  if (proxy == m_incomingProxy) {
    retireProxy(m_incomingProxy);
    return;
  }
  if (proxy != m_streamProxy) return;
  const bool report = m_state != Error;
  maybeReportPlayback();
  abortStreamProxy();
  m_playerService->stop();
  releaseStaleProxies();
  clearCacheProtection();
  m_crossfading = false;
  m_fadingTrack = {};
  m_audioInfo = {};
  m_audioBytes = -1;
  m_currentCodec.clear();
  m_currentBitrate = 0;
  emit streamQualityInfoChanged();
  setState(Error);
  if (report) emit playbackError(QStringLiteral("Stream download failed: ") + message);
}

void PlaybackController::resetCrossfadeStream() {
  m_crossfadeLookupToken.clear();
  m_crossfadeLookupTrackId.clear();
  m_crossfadeCandidate.reset();
  updateCacheProtection();
  m_crossfadeRequestId.clear();
  m_incomingCodec.clear();
  m_incomingBitrate = 0;
  retireProxy(m_incomingProxy);

  m_crossfadeRequestTrackId.clear();
}

void PlaybackController::switchToTrack(const Track &nextTrack) {
  const QString identity = TrackCache::identityFor(nextTrack.id, currentQuality());

  // Уходящий трек доиграл свою часть — отчитываемся за него и только после
  // этого переключаемся, иначе отчёт ушёл бы на следующий трек.
  m_playerService->notifyTrackTransition();
  maybeReportPlayback();
  resetReportState();

  m_fadingTrack = m_currentTrack;
  m_queueService->next();

  m_currentTrack = nextTrack;
  m_playerService->setNextNormalization(nextTrack.id, nextTrack.normalization);
  m_audioInfo = {};
  m_audioBytes = -1;
  m_currentCodec.clear();
  m_currentBitrate = 0;

  if (m_playingCacheIdentity == identity) {
    m_trackCache->touch(identity);
    m_trackCache->loadMeta(identity, &m_currentCodec, &m_currentBitrate);
  }
  // The actual source codec is assigned by the disk/stream caller below.
  m_playerService->setTrackDuration(nextTrack.durationMs);

  emit currentTrackChanged();
  emit streamQualityInfoChanged();
}

void PlaybackController::beginCrossfade(const Track &nextTrack, const QString &path) {
  if (!trackAllowed(nextTrack)) return;
  // Поток, поднятый под этот переход, больше не нужен: играем с диска.
  m_fadingCacheIdentity = m_playingCacheIdentity;
  m_playingCacheIdentity = TrackCache::identityFor(nextTrack.id, currentQuality());
  resetCrossfadeStream(); // transfers candidate protection to the playing identity
  updateCacheProtection();

  switchToTrack(nextTrack);
  const auto suffix = QFileInfo(path).suffix().toLower();
  if (currentQuality() == "lossless") {
    const QString actual = suffix == "m4a" ? "flac-mp4" : "flac";
    if (m_currentCodec != actual) m_currentBitrate = 0;
    m_currentCodec = actual;
  } else if (suffix != "m4a" && m_currentCodec != suffix) {
    m_currentCodec = suffix;
    m_currentBitrate = 0;
  } else if (suffix == "m4a" && m_currentCodec != "aac" && m_currentCodec != "he-aac" &&
             m_currentCodec != "flac-mp4" && m_currentCodec != "m4a") {
    m_currentCodec = "m4a";
    m_currentBitrate = 0;
  }
  updateAudioInfo(path);

  // Поток уходящего трека читается до конца затухания: уводим его из слота
  // играющего, чтобы его не вытеснил поток приходящего.
  m_fadingProxy = m_streamProxy;
  m_streamProxy = nullptr;

  m_playerService->playUrlFading(QUrl::fromLocalFile(path).toString());
  m_crossfading = m_playerService->isCrossfading();

  if (!m_crossfading) {
    retireProxy(m_fadingProxy);
    m_fadingCacheIdentity.clear();
    updateCacheProtection();
  }

  updatePreloadWindow();
}

void PlaybackController::beginStreamedCrossfade(const Track &nextTrack, StreamProxy *proxy) {
  if (proxy == nullptr || !trackAllowed(nextTrack)) return;

  const QString codec = m_incomingCodec;
  const int bitrate = m_incomingBitrate;
  m_fadingCacheIdentity = m_playingCacheIdentity;
  m_playingCacheIdentity.clear();
  updateCacheProtection();
  switchToTrack(nextTrack);
  m_currentCodec = codec;
  m_currentBitrate = bitrate;
  emit streamQualityInfoChanged();

  // Поток приходящего трека становится играющим, поток уходящего ещё
  // читается, пока идёт затухание.
  m_fadingProxy = m_streamProxy;
  m_streamProxy = proxy;
  updateAudioInfo(proxy);
  m_incomingProxy = nullptr;
  m_pendingStreamTrackId = nextTrack.id;
  m_crossfadeLookupToken.clear();
  m_crossfadeLookupTrackId.clear();
  m_crossfadeCandidate.reset();
  updateCacheProtection();
  m_crossfadeRequestTrackId.clear();
  m_crossfadeRequestId.clear();
  m_incomingCodec.clear();
  m_incomingBitrate = 0;

  m_playerService->playDeviceFading(proxy);
  m_crossfading = m_playerService->isCrossfading();

  // Затухания не вышло (трек уже доиграл): уходящий голос остановлен, его
  // поток отпускаем сразу.
  if (!m_crossfading) {
    retireProxy(m_fadingProxy);
    m_fadingCacheIdentity.clear();
    updateCacheProtection();
  }

  updatePreloadWindow();
}

bool PlaybackController::playQueueCurrentTrack() {
  const Track track =
      m_queueService->currentTrack();

  if (track.id.isEmpty())
    return false;

  playTrack(track);
  return true;
}

void PlaybackController::handlePlaybackFinished() {
  if (m_policyStopped) return;
  // Поток следующего трека успел догрузиться, пока доигрывал текущий:
  // доводим переход им — без нового запроса к сети и без паузы.
  if (m_queueService->repeatMode() != QueueService::RepeatOne &&
      m_queueService->hasNext() &&
      m_incomingProxy != nullptr && m_incomingProxy->isPrimed()) {
    const Track nextTrack = m_queueService->trackAt(m_queueService->currentIndex() + 1);

    if (!nextTrack.id.isEmpty() && nextTrack.id == m_crossfadeRequestTrackId && trackAllowed(nextTrack)) {
      beginStreamedCrossfade(nextTrack, m_incomingProxy);
      return;
    }
  }

  maybeReportPlayback();

  const QueueService::RepeatMode mode =
      m_queueService->repeatMode();

  if (mode == QueueService::RepeatOne && trackAllowed(m_currentTrack)) {
    playTrack(m_currentTrack);
    return;
  }
  if (playAllowedFrom(m_queueService->currentIndex() + 1, 1,
      mode == QueueService::RepeatAll, true)) return;

  const QString sourceType =
      m_queueService->sourceType();

  const QString sourceTitle =
      m_queueService->sourceTitle();

  setState(Stopped);

  emit playlistExhausted(
      sourceType,
      sourceTitle);
}

static QString normalizeCoverUri(
    const QString &uri) {
  if (uri.isEmpty())
    return {};

  QString result = uri;

  result.replace(
      QStringLiteral("%%"),
      QStringLiteral("1000x1000"));

  if (!result.contains(QStringLiteral("://")))
    result.prepend(QStringLiteral("https://"));

  return result;
}

static SystemMediaControls::Metadata
makeMediaMetadata(const Track &track) {
  SystemMediaControls::Metadata metadata;

  metadata.title = track.title;

  metadata.artist =
      track.artists.isEmpty()
          ? QString()
          : track.artists.first().name;

  metadata.album =
      track.albums.isEmpty()
          ? QString()
          : track.albums.first().title;

  metadata.durationMs = track.durationMs;
  metadata.trackId = track.id;

  const QString cached =
      coverFilePath(track);

  if (QFile::exists(cached)) {
    metadata.coverUrl =
        QUrl::fromLocalFile(cached).toString();
  } else {
    metadata.coverUrl =
        normalizeCoverUri(track.coverUri);
  }

  return metadata;
}

static QString mprisLoopStatus(
    QueueService::RepeatMode mode) {
  switch (mode) {
  case QueueService::RepeatOff:
    return QStringLiteral("None");

  case QueueService::RepeatOne:
    return QStringLiteral("Track");

  case QueueService::RepeatAll:
    return QStringLiteral("Playlist");
  }

  return QStringLiteral("None");
}

void PlaybackController::setupSystemMediaControls() {
  m_systemMediaControls =
      MediaControlsFactory::create(this);
  m_coverWorkTimer.setInterval(50);
  connect(&m_coverWorkTimer, &QTimer::timeout, this, [this]() {
    if (!m_coverWork || !m_coverWork->ready.load(std::memory_order_acquire)) return;
    m_coverWorkTimer.stop();
    auto job = std::move(m_coverWork);
    if (!m_shuttingDown && job->published && job->generation == m_coverGeneration &&
        !job->cancelled.load(std::memory_order_acquire))
      m_systemMediaControls->setMetadata(makeMediaMetadata(m_currentTrack));
  });

  if (m_systemMediaControls == nullptr)
    return;

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::playRequested,
      this,
      &PlaybackController::resume);

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::pauseRequested,
      this,
      &PlaybackController::pause);

  connect(m_systemMediaControls.get(), &SystemMediaControls::stopRequested,
          this, &PlaybackController::stop);

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::togglePlayPauseRequested,
      this,
      [this]() {
        if (state() == Playing)
          pause();
        else
          resume();
      });

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::nextRequested,
      this,
      &PlaybackController::next);

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::previousRequested,
      this,
      &PlaybackController::previous);

  connect(
      m_systemMediaControls.get(),
      &SystemMediaControls::seekRequested,
      this,
      [this](qint64 positionMs) {
        m_playerService->seek(positionMs);
      });

  connect(
      this,
      &PlaybackController::currentTrackChanged,
      this,
      [this]() {
        const auto metadata =
            makeMediaMetadata(m_currentTrack);

        m_systemMediaControls->setMetadata(metadata);
        m_systemMediaControls->setDuration(
            metadata.durationMs);

        fetchCurrentCover();
      });

  connect(
      this,
      &PlaybackController::stateChanged,
      this,
      [this]() {
        switch (m_state) {
        case Playing:
          m_systemMediaControls->setPlaybackStatus(
              SystemMediaControls::PlaybackStatus::Playing);
          break;

        case Paused:
          m_systemMediaControls->setPlaybackStatus(
              SystemMediaControls::PlaybackStatus::Paused);
          break;

        default:
          m_systemMediaControls->setPlaybackStatus(
              SystemMediaControls::PlaybackStatus::Stopped);
          break;
        }
      });

  connect(
      this,
      &PlaybackController::repeatModeChanged,
      this,
      [this]() {
        m_systemMediaControls->setLoopStatus(
            mprisLoopStatus(
                m_queueService->repeatMode()));
      });

  connect(
      this,
      &PlaybackController::shuffleChanged,
      this,
      [this]() {
        m_systemMediaControls->setShuffle(
            m_queueService->shuffleEnabled());
      });

#ifdef Q_OS_WIN
  m_systemMediaControls->setEnabled(QSettings().value("playback/mediaKeysEnabled", true).toBool());
#else
  m_systemMediaControls->setEnabled(true);
#endif
}

void PlaybackController::cancelCoverWork() {
  m_coverWorkTimer.stop();
  if (m_coverWork) m_coverWork->cancelled.store(true, std::memory_order_release);
  m_coverWork.reset();
}

void PlaybackController::fetchCurrentCover() {
  const auto generation = ++m_coverGeneration;
  cancelCoverWork();
  if (m_shuttingDown) return;
  if (m_coverReply) {
    auto *old = m_coverReply.data();
    m_coverReply.clear();
    disconnect(old, nullptr, this, nullptr);
    old->abort(); old->deleteLater();
  }
  const Track track = m_currentTrack;
  if (track.id.isEmpty() || track.isLocal() || track.coverUri.isEmpty()) return;
  const QString cached = coverFilePath(track);
  if (QFileInfo(cached).isFile()) return;
  const QUrl url(normalizeCoverUri(track.coverUri));
  if (!url.isValid() || url.scheme() != QStringLiteral("https")) return;
  constexpr qsizetype maxBytes = 4 * 1024 * 1024;
  constexpr qint64 maxPixels = 16LL * 1024 * 1024;
  QNetworkRequest request(url);
  request.setTransferTimeout(10000);
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("YaMusic/1.0 (Qt)"));
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  auto *reply = boundedReply(m_coverNetwork->get(request), maxBytes, 20000);
  m_coverReply = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply, generation, cached]() {
    reply->deleteLater();
    if (m_shuttingDown || m_coverReply != reply || generation != m_coverGeneration) return;
    m_coverReply.clear();
    auto bytes = boundedReadAll(reply);
    if (boundedReplyError(reply) != QNetworkReply::NoError || bytes.isEmpty() ||
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
    auto lease = systemCoverBudget().acquire(coverJobReservation);
    if (!lease) return; // backpressure: skip optional cover rather than queue indefinitely
    auto job = std::make_shared<CoverWork>();
    job->generation = generation;
    m_coverWork = job;
    // Capture no QObject or mutable controller fields. The lease stays live
    // until the worker and its payload are destroyed, even after cancellation.
    QThreadPool::globalInstance()->start([job, lease=std::move(lease), bytes=std::move(bytes), cached]() mutable {
      const auto run = [&]() -> bool {
        if (job->cancelled.load(std::memory_order_acquire)) return false;
        QBuffer buffer(&bytes); buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        reader.setDecideFormatFromContent(true);
        const auto format = reader.format().toLower();
        if (format != "jpg" && format != "jpeg" && format != "png" && format != "webp") return false;
        const QSize size = reader.size();
        if (!size.isValid() || size.width() <= 0 || size.height() <= 0 ||
            qint64(size.width()) * size.height() > maxPixels) return false;
        if (size.width() > 1024 || size.height() > 1024)
          reader.setScaledSize(size.scaled(1024, 1024, Qt::KeepAspectRatio));
        const auto image = reader.read();
        if (image.isNull() || job->cancelled.load(std::memory_order_acquire) ||
            !QDir().mkpath(QFileInfo(cached).absolutePath())) return false;
        QSaveFile file(cached);
        if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "JPEG", 90) ||
            job->cancelled.load(std::memory_order_acquire)) return false;
        return file.commit(); // same immutable ID/URI key, even if cancellation races commit
      };
      try { job->published = run(); } catch (...) { job->published = false; }
      job->ready.store(true, std::memory_order_release);
    });
    m_coverWorkTimer.start();
  });
}

void PlaybackController::setUidProvider(
    const std::function<QString()> &provider) {
  m_uidProvider = provider;
}

void PlaybackController::maybeReportPlayback() {
  if (m_reportSubmitted || m_currentTrack.isLocal() ||
      m_currentTrack.id.isEmpty()) {
    return;
  }

  if (!m_uidProvider)
    return;

  const QString uid =
      m_uidProvider();

  if (uid.isEmpty())
    return;

  const qint64 positionMs =
      m_playerService->listenedMs();

  const qint64 durationMs =
      m_playerService->duration();

  if (durationMs <= 0)
    return;

  const bool reachedThreshold =
      positionMs >= 30000 ||
      positionMs >= (durationMs + 1) / 2;

  if (!reachedThreshold)
    return;

  m_reportSubmitted = true;

  QString albumId;

  if (!m_currentTrack.albums.isEmpty())
    albumId =
        m_currentTrack.albums.first().id;

  m_trackService->reportPlayback(
      m_currentTrack.id,
      albumId,
      uid,
      int(durationMs / 1000),
      int(qMin(positionMs, durationMs) / 1000),
      int(qBound(qint64(0), m_playerService->position(), durationMs) / 1000));
}

void PlaybackController::resetReportState() {
  m_reportSubmitted = false;
}
