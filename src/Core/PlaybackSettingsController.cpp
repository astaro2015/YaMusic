#include "PortablePaths.h"
#include "PlaybackSettingsController.h"
#include "../Player/PlayerService.h"
#include <QSettings>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>

namespace {

constexpr auto kCrossfadeKey = "playback/crossfadeSeconds";

} // namespace

PlaybackSettingsController::PlaybackSettingsController(PlayerService *playerService, QObject *parent)
    : QObject(parent), m_playerService(playerService) {
  Q_ASSERT(m_playerService != nullptr);
  connect(m_playerService,&PlayerService::toneChanged,this,&PlaybackSettingsController::toneChanged);

  QSettings settings;
  m_playerService->setExclusiveOptions(m_exclusive);
  m_crossfadeSeconds =
      qBound(0, settings.value(kCrossfadeKey, m_crossfadeSeconds).toInt(), kMaxCrossfadeSeconds);

  m_playerService->setCrossfadeMs(m_crossfadeSeconds * 1000);
  m_normalizationEnabled = settings.value("playback/normalizationEnabled", false).toBool();
  m_playerService->setNormalizationEnabled(m_normalizationEnabled);
  connect(m_playerService, &PlayerService::audioOutputsChanged,
          this, &PlaybackSettingsController::audioOutputsChanged);
  connect(m_playerService,&PlayerService::audioRouteChanged,this,[this](){loadExclusiveProfile();emit crossfadeSecondsChanged();emit normalizationEnabledChanged();});
  m_playerService->setPreferredOutputId(settings.value("playback/audioOutputId").toString());
  loadExclusiveProfile();
  connect(m_playerService, &PlayerService::normalizationChanged,
          this, &PlaybackSettingsController::normalizationStatusChanged);
}

bool PlaybackSettingsController::bitPerfectCandidate() const { return m_playerService->bitPerfectCandidate(); }
QString PlaybackSettingsController::bitPerfectStatus() const { return m_playerService->bitPerfectStatus(); }
bool PlaybackSettingsController::hardwareMuted() const { return m_playerService->hardwareMuted(); }
bool PlaybackSettingsController::hardwareVolumeAvailable() const { return m_playerService->hardwareVolumeAvailable(); }
QString PlaybackSettingsController::volumeControlStatus() const { return m_playerService->volumeControlStatus(); }
bool PlaybackSettingsController::toneRunning() const {return m_playerService->toneRunning();}
QString PlaybackSettingsController::toneStatus() const {return m_playerService->toneStatus();}
void PlaybackSettingsController::startExclusiveTone(int rate) {m_playerService->startExclusiveTone(rate);}
void PlaybackSettingsController::stopExclusiveTone() {m_playerService->stopExclusiveTone();}
void PlaybackSettingsController::loadExclusiveProfile() {
  const QString key = m_playerService->wasapiExclusiveOutput()
      ? QStringLiteral("playback/exclusiveDevices/") + QString::fromLatin1(QCryptographicHash::hash(
          m_playerService->preferredOutputId().toUtf8(), QCryptographicHash::Sha256).toHex())
      : QString();
  if (key == m_exclusiveProfile) return;
  m_exclusiveProfile = key;
  NativeAudio::ExclusiveOptions next{true,0,0};
  if (!key.isEmpty()) {
    QSettings settings;
    // Migrate old global choices once, to the first selected Exclusive route.
    if (!settings.value("playback/exclusiveProfilesMigrated",false).toBool()) {
      if (!settings.contains(key + "/polling") &&
          (settings.contains("playback/exclusivePolling") || settings.contains("playback/exclusivePcm") || settings.contains("playback/exclusiveLatency"))) {
        const NativeAudio::ExclusiveOptions old{settings.value("playback/exclusivePolling",false).toBool(),
          settings.value("playback/exclusivePcm",0).toInt(),settings.value("playback/exclusiveLatency",0).toInt()};
        if(old.valid()) {
          settings.setValue(key + "/polling",old.polling);
          settings.setValue(key + "/pcm",old.pcm);
          settings.setValue(key + "/latency",old.latency);
        }
      }
      settings.setValue("playback/exclusiveProfilesMigrated",true);
    }
    const NativeAudio::ExclusiveOptions stored{settings.value(key + "/polling",true).toBool(),
      settings.value(key + "/pcm",0).toInt(),settings.value(key + "/latency",0).toInt()};
    if(stored.valid()) next=stored;
  }
  m_exclusive=next;
  m_playerService->setExclusiveOptions(next);
  emit exclusiveOptionsChanged();
}
void PlaybackSettingsController::setExclusiveOptions(bool polling,int pcm,int latency) {
  const NativeAudio::ExclusiveOptions next{polling,pcm,latency};
  if(!next.valid() || !m_playerService->wasapiExclusiveOutput() || m_playerService->toneRunning()) return;
  loadExclusiveProfile();
  if(m_exclusiveProfile.isEmpty()) return;
  m_exclusive=next;
  QSettings settings;
  settings.setValue(m_exclusiveProfile + "/polling",polling);
  settings.setValue(m_exclusiveProfile + "/pcm",pcm);
  settings.setValue(m_exclusiveProfile + "/latency",latency);
  m_playerService->setExclusiveOptions(next);
  emit exclusiveOptionsChanged();
}

QVariantList PlaybackSettingsController::audioOutputs() const {
  return m_playerService->audioOutputs();
}
QString PlaybackSettingsController::selectedOutputId() const {
  return m_playerService->selectedOutputId();
}
QString PlaybackSettingsController::audioOutputStatus() const {
  return m_playerService->outputStatus();
}
QStringList PlaybackSettingsController::detectedAsioDrivers() const {
#ifdef Q_OS_WIN
  // Registry enumeration only. Never load a third-party driver or imply ASIO playback.
  QSettings registry(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\ASIO"), QSettings::Registry64Format);
  return registry.childGroups();
#else
  return {};
#endif
}
void PlaybackSettingsController::selectAudioOutput(const QString &id) {
  bool valid = id.isEmpty();
  for (const auto &item : m_playerService->audioOutputs())
    if (item.toMap().value("id").toString() == id) { valid = true; break; }
  if (!valid) { refreshAudioOutputs(); return; }
  QSettings().setValue("playback/audioOutputId", id);
  m_playerService->setPreferredOutputId(id);
}
void PlaybackSettingsController::refreshAudioOutputs() {
  m_playerService->refreshAudioOutputs();
}

bool PlaybackSettingsController::nativeOutput() const { return m_playerService->nativeOutput(); }
bool PlaybackSettingsController::wasapiExclusiveOutput() const { return m_playerService->wasapiExclusiveOutput(); }
bool PlaybackSettingsController::openWindowsSoundSettings() const {
#ifdef Q_OS_WIN
  // Open the classic Sound control panel, without a shell or PATH lookup.
  const QString root = qEnvironmentVariable("SystemRoot");
  if (!QDir::isAbsolutePath(root)) return false;
  const QDir system(QDir(root).filePath(QStringLiteral("System32")));
  return QProcess::startDetached(system.filePath(QStringLiteral("control.exe")),
                                 {system.filePath(QStringLiteral("mmsys.cpl"))});
#else
  return false;
#endif
}
bool PlaybackSettingsController::normalizationEnabled() const { return !nativeOutput() && m_normalizationEnabled; }
int PlaybackSettingsController::crossfadeSeconds() const {
  return nativeOutput()?0:m_crossfadeSeconds;
}

void PlaybackSettingsController::setCrossfadeSeconds(int seconds) {
  if(nativeOutput())return;
  const int bounded = qBound(0, seconds, kMaxCrossfadeSeconds);

  if (m_crossfadeSeconds == bounded) return;

  m_crossfadeSeconds = bounded;
  m_playerService->setCrossfadeMs(bounded * 1000);

  QSettings settings;
  settings.setValue(kCrossfadeKey, bounded);

  emit crossfadeSecondsChanged();
}

void PlaybackSettingsController::setNormalizationEnabled(bool enabled) {
  if(nativeOutput())return;
  if (m_normalizationEnabled == enabled) return;
  m_normalizationEnabled = enabled;
  QSettings().setValue("playback/normalizationEnabled", enabled);
  m_playerService->setNormalizationEnabled(enabled);
  emit normalizationEnabledChanged();
}

int PlaybackSettingsController::normalizationState() const {
  return m_playerService->normalizationState();
}
QString PlaybackSettingsController::normalizationDisplay() const {
  return m_playerService->normalizationDisplay();
}
QString PlaybackSettingsController::normalizationStatus() const {
  return m_playerService->normalizationStatus();
}
QString PlaybackSettingsController::checkNormalization() {
  const QString report = m_playerService->normalizationReport();
  const QString path = QDir(PortablePaths::root())
      .filePath(QStringLiteral("YaMusic-normalization.log"));
  QFile file(path);
  const QByteArray data = (QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
                           + QLatin1Char('\n') + report + QStringLiteral("\n\n")).toUtf8();
  const bool saved = file.open(QIODevice::WriteOnly | QIODevice::Append)
      && file.write(data) == data.size() && file.flush();
  return normalizationStatus() + QStringLiteral("\n") + report
      + QStringLiteral("\n") + (saved ? tr("Журнал: %1").arg(path)
                                           : tr("Не удалось записать журнал: %1").arg(file.errorString()));
}
