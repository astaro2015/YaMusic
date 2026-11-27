#pragma once

#include "LoudnessNormalization.h"
#include "CrossfadeTiming.h"
#include "../NativeAudio/NativeLifecycle.h"
#include "../NativeAudio/ExclusiveOptions.h"
#include <QElapsedTimer>
#include <QAudioOutput>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QVariantList>
#include <QIODevice>
#include <QMediaPlayer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QProcess>
#include <QFile>
#include <atomic>
#include <memory>
#include <vector>

// Воспроизведение трека.
//
// Держит два голоса (плеер + выход): один играет, второй нужен, чтобы
// перейти в следующий трек перекрёстным затуханием, не обрывая текущий.
// Сигналы и позиция относятся только к активному голосу; затухающий
// молчит для внешнего мира, его глушат и останавливают в конце перехода.
class PlayerService : public QObject {
  Q_OBJECT

public:
  explicit PlayerService(QObject *parent = nullptr, bool discoverNative = true);
  ~PlayerService() override;
  bool nativeOutput() const { return m_preferredOutputId.startsWith(QStringLiteral("native:")); }
  // Persisted native IDs encode PaHostApiTypeId (paWASAPI == 13).
  // Recognize a restored selection even before asynchronous discovery.
  bool wasapiExclusiveOutput() const { return m_preferredOutputId.startsWith(QStringLiteral("native:13:")); }
  void setExclusiveOptions(NativeAudio::ExclusiveOptions options) { if(options.valid()) m_exclusiveOptions=options; }
  bool toneRunning() const { return m_toneProcess.state()!=QProcess::NotRunning; }
  QString toneStatus() const { return m_toneStatus; }
  void startExclusiveTone(int rate);
  void stopExclusiveTone();
  void playNativeBytes(const QByteArray &bytes);
  void setNativeWarningPending() { m_nativeWarningPending = true; }

  bool isPlaying() const;
  QVariantList audioOutputs() const;
  QString preferredOutputId() const { return m_preferredOutputId; }
  QString selectedOutputId() const;
  QString outputStatus() const;
  QAudioDevice effectiveAudioDevice() const { return m_effectiveAudioDevice; }
  void setPreferredOutputId(const QString &id);
  void refreshAudioOutputs();
  bool usesDevice(const QIODevice *device) const;
  QString currentUrl() const;
  qint64 position() const;
  qint64 listenedMs() const { return m_listenedMs; }
  qint64 duration() const;
  float volume() const;
  bool isMuted() const;

  // Длительность перекрёстного затухания: 0 — переход встык, как раньше.
  int crossfadeMs() const;
  void setCrossfadeMs(int milliseconds);

  bool isCrossfading() const;
  void setNormalizationEnabled(bool enabled);
  void setNextNormalization(const QString &trackId, const Playback::NormalizationInfo &info);
  // Observed QAudioOutput state, not a measurement of the DAC or WASAPI PCM.
  enum NormalizationState { NormOff, NormNoTrack, NormMissing, NormUnity,
                            NormApplied, NormMismatch, NormInvalid, NormFade, NormSilent };
  int normalizationState() const;
  QString normalizationStatus() const;
  QString normalizationDisplay() const;
  QString normalizationReport() const;
  bool normalizationOutputMatches() const;

public slots:
  void play();
  void playUrl(const QString &url);
  void playLocalCue(const QString &path, qint64 startFrame, qint64 endFrame);
  void playDevice(QIODevice *device);

  // Плавный переход в другой источник: уходящий голос гаснет, приходящий
  // набирает громкость за crossfadeMs. Активным приходящий становится
  // сразу, поэтому интерфейс показывает уже следующий трек.
  void playUrlFading(const QString &url);
  void playDeviceFading(QIODevice *device);

  void setTrackDuration(qint64 durationMs);
  void notifyTrackTransition();
  void pause();
  void resume();
  void stop();
  void togglePlayback();
  void seek(qint64 position);
  void setVolume(float volume);
  void setMuted(bool muted);
  void toggleMute();

signals:
  void playingChanged();
  void playbackStarted();
  void playbackPaused();
  void playbackStopped();
  // Observers of the old track run before playbackFinished advances the queue.
  void playbackAboutToFinish();
  void playbackFinished();
  void crossfadeSettingsChanged();
  void currentUrlChanged();
  void positionChanged(qint64 position);
  void durationChanged(qint64 duration);
  void errorOccurred(const QString &message);
  void volumeChanged();
  void mutedChanged();
  void normalizationChanged();
  void audioOutputsChanged();
  void toneChanged();
  void audioRouteChanged();
  void outputModeChanging();

  // Переход закончился: уходящий голос остановлен.
  void crossfadeFinished();
  // Sent synchronously before a source is detached; wake blocked stream readers.
  void sourceAboutToBeDetached(QIODevice *device);

private:
  void applyVolume();
  void discoverNativeOutputs();
  void readNativeMessages();
  void startNativeProcess();
  void stopNativeProcess(bool releaseSource);
  void nativeFailure(const QString &message);
  void beginNativeFile(const QString &path, qint64 startFrame=-1, qint64 endFrame=-1);
  void publishNativeFile(const QString &path, bool start);
  QString nativeHelperPath() const;
  bool m_discoverNative = true;
  NativeAudio::ExclusiveOptions m_exclusiveOptions;
  bool m_nativeHadUnderrun = false;
  qint64 m_nativeClockBucket=0;
  qint64 m_nativeLastUnderrunLogMs = -1;
  double m_nativeLoggedMissing = 0, m_nativeLoggedHost = 0;
  QProcess m_nativeProcess;
  QProcess m_toneProcess;
  QTimer m_toneDeadline;
  QString m_toneStatus;
  bool m_toneCancelled=false;
  QProcess m_nativeDiscovery;
  bool m_nativeDiscoveryOverflow = false;
  QTimer m_nativeLaunchTimer;
  QTimer m_nativeWatchdog;
  QTimer m_nativeDiscoveryWatchdog;
  QVariantList m_nativeOutputs;
  QByteArray m_nativeMessages;
  QString m_nativePath;
  QString m_nativeStatus;
  QString m_discoveryStatus;
  struct NativeStaging {
    QString path,error;
    std::atomic<bool> ready{false},cancelled{false};
    ~NativeStaging(){if(!path.isEmpty()) QFile::remove(path);}
  };
  QTimer m_nativeStageTimer;
  QTimer m_nativePreparationDeadline;
  std::shared_ptr<NativeStaging> m_nativeStaging;
  std::shared_ptr<NativeStaging> m_nativeTemp;
  std::vector<std::shared_ptr<NativeStaging>> m_nativeRetired;
  qint64 m_nativePosition = 0;
  qint64 m_nativeCueStart=-1, m_nativeCueEnd=-1;
  NativeAudio::Phase m_nativePhase = NativeAudio::Phase::Idle;
  quint64 m_nativeGeneration = 0;
  bool m_nativeWarningPending = false;
  bool m_nativeWarningForSource = false;
  bool m_nativeWarningPlayed = false;
  void requestNativeStart();
  void resetListeningProgress();
  qint64 m_listenedMs = 0;
  qint64 m_listeningPosition = -1;
  QElapsedTimer m_listeningClock;
  bool m_listeningActive = false;
  bool m_endDelivered = false;
  bool m_hasSource = false;
  struct VoiceNormalization {
    QString trackId;
    Playback::NormalizationInfo info;
  };
  const VoiceNormalization &activeNormalization() const;
  double activeOutputVolume() const;
  double expectedOutputVolume() const;
  bool activeOutputMuted() const;
  void startFade();
  void finishFade();
  void cancelFade();
  void stopVoice(bool second, bool clearSource);
  void playOnActiveVoice(const QString &url, QIODevice *device);

  // Голос, который сейчас играет, и голос, который молчит и ждёт перехода.
  QMediaPlayer &activePlayer();
  QAudioOutput &activeOutput();
  QMediaPlayer &idlePlayer();
  QAudioOutput &idleOutput();

  QMediaDevices m_mediaDevices;
  QList<QAudioDevice> m_availableOutputs;
  QString m_preferredOutputId;
  QAudioDevice m_effectiveAudioDevice;
  QMediaPlayer m_player;
  QAudioOutput m_audioOutput;
  QMediaPlayer m_secondPlayer;
  QAudioOutput m_secondOutput;

  QTimer m_fadeTimer;

  // Какой голос считается активным и идёт ли сейчас переход.
  bool m_secondVoiceActive = false;
  bool m_fading = false;
  bool m_detachingSource = false;
  bool m_fadeFromSecond = false;
  QElapsedTimer m_fadeClock;
  qint64 m_fadeIncomingPosition = -1;
  qint64 m_fadeLastAdvance = -1;
  Playback::CrossfadeTiming m_fadeTiming;
  int m_crossfadeMs = 0;

  float m_volume = 1.0f;
  bool m_normalizationEnabled = false;
  VoiceNormalization m_nextNormalization;
  VoiceNormalization m_firstNormalization;
  VoiceNormalization m_secondNormalization;
  double m_firstExpectedVolume = 1.0;
  double m_secondExpectedVolume = 0.0;
  bool m_muted = false;

  QString m_currentUrl;
  qint64 m_trackDurationMs = -1;

  // Устройства источников: держим их, пока трек играет.
  QPointer<QIODevice> m_sourceDevice;
  QPointer<QIODevice> m_secondSourceDevice;
};
