#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QStringList>
#include "../NativeAudio/ExclusiveOptions.h"

class PlayerService;

// Настройки воспроизведения для интерфейса. Сейчас это перекрёстное
// затухание между треками: 0 — обычный переход встык, как было раньше.
//
// Само затухание делает PlayerService, контроллер только хранит выбор,
// применяет его и помнит между запусками.
class PlaybackSettingsController : public QObject {
  Q_OBJECT

  Q_PROPERTY(int crossfadeSeconds READ crossfadeSeconds WRITE setCrossfadeSeconds NOTIFY
                 crossfadeSecondsChanged)

  Q_PROPERTY(bool normalizationEnabled READ normalizationEnabled WRITE setNormalizationEnabled NOTIFY normalizationEnabledChanged)
  Q_PROPERTY(int normalizationState READ normalizationState NOTIFY normalizationStatusChanged)
  Q_PROPERTY(QString normalizationStatus READ normalizationStatus NOTIFY normalizationStatusChanged)

  Q_PROPERTY(QString normalizationDisplay READ normalizationDisplay NOTIFY normalizationStatusChanged)

  Q_PROPERTY(QVariantList audioOutputs READ audioOutputs NOTIFY audioOutputsChanged)
  Q_PROPERTY(QString selectedOutputId READ selectedOutputId NOTIFY audioOutputsChanged)
  Q_PROPERTY(QString audioOutputStatus READ audioOutputStatus NOTIFY audioOutputsChanged)
  Q_PROPERTY(bool bitPerfectCandidate READ bitPerfectCandidate NOTIFY audioOutputsChanged)
  Q_PROPERTY(QString bitPerfectStatus READ bitPerfectStatus NOTIFY audioOutputsChanged)
  Q_PROPERTY(bool hardwareMuted READ hardwareMuted NOTIFY audioOutputsChanged)
  Q_PROPERTY(bool hardwareVolumeAvailable READ hardwareVolumeAvailable NOTIFY audioOutputsChanged)
  Q_PROPERTY(QString volumeControlStatus READ volumeControlStatus NOTIFY audioOutputsChanged)
  Q_PROPERTY(bool nativeOutput READ nativeOutput NOTIFY audioOutputsChanged)
  Q_PROPERTY(bool wasapiExclusiveOutput READ wasapiExclusiveOutput NOTIFY audioOutputsChanged)
  Q_PROPERTY(QStringList detectedAsioDrivers READ detectedAsioDrivers NOTIFY audioOutputsChanged)

  Q_PROPERTY(bool exclusivePolling READ exclusivePolling NOTIFY exclusiveOptionsChanged)
  Q_PROPERTY(int exclusivePcm READ exclusivePcm NOTIFY exclusiveOptionsChanged)
  Q_PROPERTY(int exclusiveLatency READ exclusiveLatency NOTIFY exclusiveOptionsChanged)
  Q_PROPERTY(bool toneRunning READ toneRunning NOTIFY toneChanged)
  Q_PROPERTY(QString toneStatus READ toneStatus NOTIFY toneChanged)
public:
  bool exclusivePolling() const { return m_exclusive.polling; }
  int exclusivePcm() const { return m_exclusive.pcm; }
  int exclusiveLatency() const { return m_exclusive.latency; }
  Q_INVOKABLE void setExclusiveOptions(bool polling, int pcm, int latency);
  bool toneRunning() const;
  QString toneStatus() const;
  Q_INVOKABLE void startExclusiveTone(int rate);
  Q_INVOKABLE void stopExclusiveTone();
  QVariantList audioOutputs() const;
  bool nativeOutput() const;
  bool bitPerfectCandidate() const;
  QString bitPerfectStatus() const;
  bool hardwareMuted() const;
  bool hardwareVolumeAvailable() const;
  QString volumeControlStatus() const;
  bool wasapiExclusiveOutput() const;
  Q_INVOKABLE bool openWindowsSoundSettings() const;
  QString selectedOutputId() const;
  QString audioOutputStatus() const;
  QStringList detectedAsioDrivers() const;
  Q_INVOKABLE void selectAudioOutput(const QString &id);
  Q_INVOKABLE void refreshAudioOutputs();
  explicit PlaybackSettingsController(PlayerService *playerService, QObject *parent = nullptr);

  int crossfadeSeconds() const;
  bool normalizationEnabled() const;
  void setNormalizationEnabled(bool enabled);
  int normalizationState() const;
  QString normalizationStatus() const;
  QString normalizationDisplay() const;
  Q_INVOKABLE QString checkNormalization();

  void setCrossfadeSeconds(int seconds);

signals:
  void exclusiveOptionsChanged();
  void toneChanged();
  void crossfadeSecondsChanged();
  void audioOutputsChanged();
  void normalizationEnabledChanged();
  void normalizationStatusChanged();

private:
  // Границы выбора: больше 12 секунд — это уже не переход между треками.
  static constexpr int kMaxCrossfadeSeconds = 12;

  void loadExclusiveProfile();
  QString m_exclusiveProfile;
  NativeAudio::ExclusiveOptions m_exclusive{true,0,0};
  PlayerService *m_playerService = nullptr;
  int m_crossfadeSeconds = 6;
  bool m_normalizationEnabled = false;
};
