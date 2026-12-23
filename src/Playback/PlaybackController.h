#pragma once

#include "../Player/AudioStreamInfo.h"
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QThreadPool>
#include <functional>
#include <memory>

#include "../MediaControls/SystemMediaControls.h"
#include "../Models/Track.h"
#include "../Queue/QueueService.h"

class PlayerService;
class TrackService;
class TrackCache;
class StreamProxy;
class AudioQualityController;
class CensorService;
class QNetworkAccessManager;
class QNetworkReply;
class QSoundEffect;

namespace Playback {
class Preloader;
}

class PlaybackController : public QObject {
  Q_OBJECT

public:
  enum PlaybackState {
    Idle,
    Loading,
    Playing,
    Paused,
    Stopped,
    Error
  };

  Q_ENUM(PlaybackState)

  explicit PlaybackController(
      TrackService *trackService,
      PlayerService *playerService,
      QueueService *queueService,
      AudioQualityController *qualityController,
      CensorService *censorService,
      QObject *parent = nullptr);

  Track currentTrack() const;
  PlaybackState state() const;
  QueueService *queueService() const;
  SystemMediaControls *systemMediaControls() const;

  // Кэш скачанных стримов и предзагрузка: настройками и интерфейсом
  // управляет PreloadController.
  TrackCache *trackCache() const;
  Playback::Preloader *preloader() const;

  // Кодек и битрейт текущего стрима (для отображения качества).
  QString currentCodec() const;
  int currentBitrate() const;
  QString currentAudioDetails() const;

  void playTrack(const Track &track, qint64 startPosition = -1);
  void restoreTrack(const Track &track, qint64 position);
  qint64 pendingPosition() const { return m_restoredPosition >= 0 ? m_restoredPosition : m_startPosition; }
  bool seekRestored(qint64 position);
  void setTrackPolicy(std::function<bool(const Track &)> allowed,
                      std::function<bool()> ready);
  void refreshTrackPolicy();

  void playFromSource(
      const QList<Track> &tracks,
      int index,
      const QString &sourceTitle = {},
      const QString &sourceType = {});

  void playQueue();
  void playQueueAt(int index);
  void playCurrent();

  void pause();
  void resume();
  void stop();
  void shutdown();

  bool next();
  bool previous();

  void setRepeatMode(QueueService::RepeatMode mode);
  QueueService::RepeatMode repeatMode() const;
  void cycleRepeatMode();

  bool shuffleEnabled() const;
  void setShuffleEnabled(bool enabled);
  void toggleShuffle();

  // UID-провайдер для отправки статистики прослушивания.
  void setUidProvider(const std::function<QString()> &provider);

signals:
  void playbackIntentCancelled();
  void trackRejected(const Track &track);
  void playlistExhausted(
      const QString &sourceType,
      const QString &sourceTitle);

  void currentTrackChanged();
  void stateChanged();

  void playbackError(const QString &message);

  void repeatModeChanged();
  void shuffleChanged();
  void streamQualityInfoChanged();

private:
  bool trackAllowed(const Track &track) const;
  bool policyReady() const;
  bool playAllowedFrom(int start, int direction, bool wrap, bool continueRadio);
  void stopForPolicy(const QString &message);
  void setState(PlaybackState state);

  void handlePlaybackFinished();

  // Воспроизведение трека из кэша: без обращения к сети.
  void playCachedFile(const Track &track, const QString &path);
  void lookupCacheOrStream(const Track &track, const QString &quality);
  void requestNetworkTrack(const Track &track, const QString &quality);
  void finishCacheLookup();

  // Пора ли переходить в следующий трек перекрёстным затуханием, и сам
  // переход: заводим следующий трек до того, как текущий доиграет. Трек из
  // кэша играет с диска, нескачанный — потоком из сети.
  void checkCrossfade();
  void beginCrossfade(const Track &nextTrack, const QString &path);
  void beginStreamedCrossfade(const Track &nextTrack, StreamProxy *proxy);

  // Общая часть перехода: отчёт за уходящий трек, смена текущего трека и
  // его метаданных.
  void switchToTrack(const Track &nextTrack);

  // Поток следующего трека под предстоящий переход: запрос URL, прокси и
  // сброс, если трек сменился.
  void requestCrossfadeStream(const Track &nextTrack);
  void startCrossfadeStream(const QString &trackId, const QString &streamUrl);
  void resetCrossfadeStream();
  void handleProxyError(StreamProxy *proxy, const QString &message);

  // Прокси для аудио-потока: тем же путём идут и играющий трек, и
  // подготовленный к переходу.
  StreamProxy *openStreamProxy(const QString &streamUrl, const QString &codec = {});

  // Отпускает прокси: голос, который из него читал, уже получил новый
  // источник или остановлен.
  void retireProxy(StreamProxy *&proxy);

  QString currentQuality() const;

  // Что держать готовым: очередь после текущего трека.
  void updatePreloadWindow();
  void updateCacheProtection();
  void clearCacheProtection();

  // Заменён ли бы этот трек на версию без цензуры: такие в кэш не годятся.
  bool wouldReplaceForCensor(const Track &track) const;

  void handleStreamUrl(
      const QString &trackId,
      const QString &url);

  bool playQueueCurrentTrack();

  void setupSystemMediaControls();

  void fetchCurrentCover();

  void playStream(
      const QString &trackId,
      const QString &streamUrl);

  void abortStreamProxy();
  void playMp3Warning(const QString &trackId, const QString &url);
  void cancelMp3Warning();
  void syncWarningVolume();
  QSoundEffect *m_mp3Warning = nullptr;

  void releaseStaleProxies();

  void maybeReportPlayback();
  void resetReportState();

  ~PlaybackController() override;

private:
  TrackService *m_trackService = nullptr;
  PlayerService *m_playerService = nullptr;
  QueueService *m_queueService = nullptr;
  AudioQualityController *m_qualityController = nullptr;
  CensorService *m_censorService = nullptr;

  std::function<bool(const Track &)> m_trackAllowed;
  std::function<bool()> m_policyReady;
  int m_rejectedBatches = 0;
  bool m_policyStopped = false;
  bool m_shuttingDown = false;
  Track m_fadingTrack;
  Track m_currentTrack;
  qint64 m_restoredPosition = -1;
  qint64 m_startPosition = -1;
  PlaybackState m_state = Idle;
  QString m_currentCodec;
  int m_currentBitrate = 0;
  AudioStreamInfo::Info m_audioInfo;
  qint64 m_audioBytes = -1;
  void updateAudioInfo(StreamProxy *proxy);
  void updateAudioInfo(const QString &path);

  std::unique_ptr<SystemMediaControls> m_systemMediaControls;

  QNetworkAccessManager *m_coverNetwork = nullptr;
  QNetworkAccessManager *m_streamNetwork = nullptr;

  std::unique_ptr<TrackCache> m_trackCache;
  Playback::Preloader *m_preloader = nullptr;
  QString m_playingCacheIdentity;
  QString m_fadingCacheIdentity;
  struct CacheLookupWork;
  std::shared_ptr<CacheLookupWork> m_cacheLookup;
  std::shared_ptr<CacheLookupWork> m_crossfadeCandidate;
  QString m_crossfadeLookupToken;
  QString m_crossfadeLookupTrackId;
  QThreadPool m_cacheLookupPool;
  QTimer m_cacheLookupTimer;

  // Проверка «пора переходить» и признак идущего перехода.
  QTimer m_crossfadeTimer;
  bool m_crossfading = false;
  QPointer<QNetworkReply> m_coverReply;
  quint64 m_coverGeneration = 0;
  struct CoverWork;
  std::shared_ptr<CoverWork> m_coverWork;
  QTimer m_coverWorkTimer;
  void cancelCoverWork();

  // Буферизованные сетевые потоки (обход TLS-проблем FFmpeg на macOS).
  // Старые прокси не удаляются сразу: ffmpeg может ещё читать из них
  // в своём потоке. Гарантированно освобождаются при destroy() и
  // при старте реального воспроизведения следующего трека.
  //
  // Потоков одновременно может быть три: у играющего голоса, у уходящего
  // (доигрывает затухание) и у следующего трека, который готовится к
  // переходу.
  StreamProxy *m_streamProxy = nullptr;
  StreamProxy *m_fadingProxy = nullptr;
  StreamProxy *m_incomingProxy = nullptr;
  QList<QPointer<StreamProxy>> m_staleProxies;
  QTimer m_staleReleaseTimer;
  QString m_pendingStreamTrackId;

  // Для какого трека уже запрошен поток под предстоящий переход: чтобы не
  // спрашивать URL заново на каждой проверке.
  QString m_crossfadeRequestTrackId;
  QString m_playRequestId;
  bool m_reloadQualityOnResume = false;
  QString m_crossfadeRequestId;
  QString m_incomingCodec;
  int m_incomingBitrate = 0;

  // Отправка статистики прослушивания.
  std::function<QString()> m_uidProvider;
  bool m_reportSubmitted = false;
};
