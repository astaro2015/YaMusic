#include "PlayerService.h"
#include "../NativeAudio/LevelMeter.h"
#include <QAudioBuffer>
#include <QAudioFormat>
#include <QSettings>
#include <QUuid>
#include <QCryptographicHash>
#include "CrossfadeCurve.h"
#include "../NativeAudio/NativeProtocol.h"
#include "../Core/AudioBufferBudget.h"
#include "../Core/ProcessReadLimits.h"
#include "../Core/ListeningProgress.h"
#include <algorithm>
#include <QScopedValueRollback>
#include <QVariantMap>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QMetaObject>
#include <QDebug>
#include <QThreadPool>
#include <QTemporaryFile>
#include <QDateTime>
#include "../Core/PortablePaths.h"
#include <cmath>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// Шаг рампы перекрёстного затухания: 30 мс незаметны на слух, но дают
// ровный переход и не грузят цикл событий.
constexpr int kFadeTickMs = 30;

struct NativeStagePayload {
  std::shared_ptr<ByteBudget::Lease> lease; // released after bytes
  QByteArray bytes;
};
void logNative(QString event){
  event.replace('\n',' ');event.replace('\r',' ');
  QFile file(QDir(PortablePaths::root()).filePath("YaMusic-native-audio.log"));
  if(file.size()>1024*1024){const auto previous=file.fileName()+".1";QFile::remove(previous);file.rename(previous);file.setFileName(QDir(PortablePaths::root()).filePath("YaMusic-native-audio.log"));}
  if(file.open(QIODevice::WriteOnly|QIODevice::Append))file.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)+" "+event.left(1000)+"\n").toUtf8());
}

} // namespace

using NativePhase = NativeAudio::Phase;

PlayerService::PlayerService(QObject *parent, bool discoverNative, bool persistVolume)
    : QObject(parent), m_discoverNative(discoverNative), m_persistVolume(persistVolume || discoverNative), m_player(this), m_audioOutput(this), m_secondPlayer(this),
      m_secondOutput(this) {
  if(m_persistVolume) {
    bool ok=false;const float saved=QSettings().value("playback/sharedVolume",1.0).toFloat(&ok);
    if(ok && std::isfinite(saved) && saved>=0 && saved<=1)m_volume=saved;
    m_lastAudibleVolume=m_volume>0?m_volume:0.25f;
  }
  { // Wire the isolated volume process; no child is launched unless discovery enables it.
    m_endpointVolumeTimer.setInterval(1000);
    connect(&m_endpointVolumeTimer,&QTimer::timeout,this,&PlayerService::pollEndpointVolume);
    m_endpointVolumeDeadline.setSingleShot(true);
    connect(&m_endpointVolumeDeadline,&QTimer::timeout,this,&PlayerService::failEndpointVolume);
    m_endpointVolumeWriteTimer.setSingleShot(true);m_endpointVolumeWriteTimer.setInterval(40);
    connect(&m_endpointVolumeWriteTimer,&QTimer::timeout,this,&PlayerService::flushEndpointVolumeWrite);
    m_endpointVolumeProcess.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_endpointVolumeProcess,&QProcess::readyReadStandardOutput,this,&PlayerService::readEndpointVolumeReply);
    connect(&m_endpointVolumeProcess,&QProcess::started,this,[this]{if(m_endpointVolumeRetiring||m_endpointVolumeFailed)m_endpointVolumeProcess.kill();});
    connect(&m_endpointVolumeProcess,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
      if(e==QProcess::FailedToStart && m_endpointVolumeRetiring){m_endpointVolumeRetiring=false;QMetaObject::invokeMethod(this,[this]{startEndpointVolumeProcess();},Qt::QueuedConnection);}
      else if(!m_endpointVolumeRetiring)failEndpointVolume();
    });
    connect(&m_endpointVolumeProcess,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int,QProcess::ExitStatus){
      if(m_endpointVolumeRetiring){m_endpointVolumeRetiring=false;QMetaObject::invokeMethod(this,[this]{startEndpointVolumeProcess();},Qt::QueuedConnection);return;}
      if(!m_endpointVolumeFailed)failEndpointVolume();
    });
  }
  m_firstExpectedVolume=m_volume;
  m_audioOutput.setVolume(m_volume);
  m_audioOutput.setMuted(false);
  m_player.setAudioOutput(&m_audioOutput);

  // Второй голос молчит, пока его не позовут в перекрёстный переход.
  m_secondOutput.setVolume(0.0f);
  m_secondOutput.setMuted(true);
  m_secondPlayer.setAudioOutput(&m_secondOutput);
  connect(&m_firstMeter,&QAudioBufferOutput::audioBufferReceived,this,[this](const QAudioBuffer &b){receiveMeter(b,false);});
  connect(&m_secondMeter,&QAudioBufferOutput::audioBufferReceived,this,[this](const QAudioBuffer &b){receiveMeter(b,true);});
  connect(&m_player,&QMediaPlayer::sourceChanged,this,[this]{m_sharedMeters[0].reset();});
  connect(&m_secondPlayer,&QMediaPlayer::sourceChanged,this,[this]{m_sharedMeters[1].reset();});

  connect(&m_mediaDevices, &QMediaDevices::audioOutputsChanged,
          this, &PlayerService::refreshAudioOutputs);
#ifdef Q_OS_WIN
  // A console subsystem helper uses stdout for its JSON protocol, but must
  // not create a visible console window on every track change.
  const auto hideConsole=[](QProcess::CreateProcessArguments *args){args->flags=(args->flags & ~CREATE_NEW_CONSOLE)|CREATE_NO_WINDOW;};
  m_nativeProcess.setCreateProcessArgumentsModifier(hideConsole);
  m_nativeDiscovery.setCreateProcessArgumentsModifier(hideConsole);
  m_toneProcess.setCreateProcessArgumentsModifier(hideConsole);
  m_endpointVolumeProcess.setCreateProcessArgumentsModifier(hideConsole);
#endif
  m_toneDeadline.setSingleShot(true);
  connect(&m_toneDeadline,&QTimer::timeout,this,[this](){
    m_toneStatus=tr("Тест: превышено время ожидания");stopExclusiveTone();
  });
  connect(&m_toneProcess,&QProcess::stateChanged,this,[this](QProcess::ProcessState){emit toneChanged();});
  connect(&m_toneProcess,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
    if(e==QProcess::FailedToStart){m_toneDeadline.stop();m_toneStatus=tr("Не удалось запустить генератор или открыть журнал");emit toneChanged();}
  });
  connect(&m_toneProcess,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
    m_toneDeadline.stop();
    if(!m_toneCancelled)m_toneStatus=code==0&&status==QProcess::NormalExit?tr("Тест завершён. Оцените звук; журнал YaMusic-exclusive-tone.log") : tr("Тест не выполнен. См. YaMusic-exclusive-tone.log");
    emit toneChanged();
  });
  m_nativeLaunchTimer.setSingleShot(true);
  m_nativeLaunchTimer.setInterval(30);
  connect(&m_nativeLaunchTimer, &QTimer::timeout, this, &PlayerService::startNativeProcess);
  m_nativeStageTimer.setInterval(40);
  m_nativePreparationDeadline.setSingleShot(true);
  connect(&m_nativePreparationDeadline,&QTimer::timeout,this,[this](){
    if(m_nativePhase==NativePhase::Staging || m_nativePhase==NativePhase::PausedStaging || m_nativePhase==NativePhase::LaunchPending)
      nativeFailure(tr("Превышено время подготовки прямого аудиовыхода"));
  });
  connect(&m_nativeStageTimer,&QTimer::timeout,this,[this](){
    if(!m_nativeStaging||!m_nativeStaging->ready.load(std::memory_order_acquire))return;
    m_nativeStageTimer.stop();m_nativePreparationDeadline.stop();auto job=std::move(m_nativeStaging);
    if(!job->error.isEmpty()){nativeFailure(job->error);return;}
    const auto next=NativeAudio::stagingFinished(m_nativePhase);
    if(next!=NativePhase::LaunchPending && next!=NativePhase::Paused)return;
    const QString path=job->path;
    m_nativeWarningForSource=m_nativeWarningPending;m_nativeWarningPending=false;m_nativeWarningPlayed=false;
    m_nativeTemp=std::move(job); // publish ownership before any synchronous signal
    publishNativeFile(path,next==NativePhase::LaunchPending);
  });
  m_nativeWatchdog.setSingleShot(true);
  connect(&m_nativeWatchdog, &QTimer::timeout, this, [this](){
    if(NativeAudio::acceptsEvents(m_nativePhase)) nativeFailure(tr("Прямой аудиовыход: нет ответа декодера/драйвера"));
  });
  connect(&m_nativeProcess, &QProcess::readyReadStandardOutput, this, &PlayerService::readNativeMessages);
  // stderr was previously discarded; redirect it before the process starts.
  m_nativeProcess.setStandardErrorFile(QProcess::nullDevice());
  connect(&m_nativeProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e){
    if(NativeAudio::acceptsEvents(m_nativePhase) && e==QProcess::FailedToStart) nativeFailure(tr("Не удалось запустить YaMusicNativeAudio.exe"));
  });
  connect(&m_nativeProcess, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this,
    [this](int code,QProcess::ExitStatus status){
      const auto generation=m_nativeGeneration;
      readNativeMessages();
      if(generation!=m_nativeGeneration){
        if(m_nativePhase==NativePhase::LaunchPending)m_nativeLaunchTimer.start();
        return;
      }
      const auto phase=m_nativePhase;
      m_nativeRetired.clear();
      if(phase==NativePhase::LaunchPending) { m_nativeLaunchTimer.start(); return; }
      if(!NativeAudio::acceptsEvents(phase))return;
      m_nativeWatchdog.stop();m_nativePhase=NativePhase::Idle;
      if(code==0 && status==QProcess::NormalExit && phase==NativePhase::Draining){
        m_nativeStatus.clear();
        emit audioOutputsChanged();
        if(generation!=m_nativeGeneration)return;
        emit playingChanged();
        if(generation!=m_nativeGeneration)return;
        notifyTrackTransition();
        if(generation==m_nativeGeneration)emit playbackFinished();
      } else nativeFailure(tr("Прямой аудиовыход завершился с ошибкой (%1)").arg(code));
    });
  m_nativeDiscoveryWatchdog.setSingleShot(true);
  connect(&m_nativeDiscoveryWatchdog,&QTimer::timeout,this,[this](){if(m_nativeDiscovery.state()!=QProcess::NotRunning)m_nativeDiscovery.kill();});
  m_nativeDiscovery.setStandardErrorFile(QProcess::nullDevice());
  connect(&m_nativeDiscovery,&QProcess::readyReadStandardOutput,this,[this](){
    if (ProcessReadLimits::available(m_nativeDiscovery, QProcess::StandardOutput) > 1024*1024) {
      m_nativeDiscoveryOverflow = true;
      if (m_nativeDiscovery.state()!=QProcess::NotRunning) m_nativeDiscovery.kill();
    }
  });
  connect(&m_nativeDiscovery,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
    if(e==QProcess::FailedToStart){m_nativeDiscoveryWatchdog.stop();m_nativeOutputs.clear();m_discoveryStatus=tr("Модуль прямого вывода недоступен");refreshEndpointVolume();emit audioOutputsChanged();}
  });
  connect(&m_nativeDiscovery,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
    m_nativeDiscoveryWatchdog.stop();
    QByteArray response;
    const bool withinLimit = !m_nativeDiscoveryOverflow &&
      ProcessReadLimits::append(m_nativeDiscovery, QProcess::StandardOutput, response, 1024*1024);
    const auto doc=withinLimit ? QJsonDocument::fromJson(response.trimmed()) : QJsonDocument{};
    m_nativeOutputs.clear();
    if(code==0&&status==QProcess::NormalExit&&doc.isObject()&&doc.object().value("event").toString()=="devices"){
      for(const auto &item:doc.object().value("items").toArray()){
        auto o=item.toObject(); if(o.value("id").toString().startsWith("native:")&&!o.value("title").toString().isEmpty())m_nativeOutputs.append(o.toVariantMap());
      }
      m_discoveryStatus=m_nativeOutputs.isEmpty()?tr("Нет доступных устройств прямого вывода"):QString();
      if(!doc.object().value("ambiguous").toArray().isEmpty()) {
        if(!m_discoveryStatus.isEmpty())m_discoveryStatus+=QStringLiteral(". ");
        m_discoveryStatus+=tr("Одноимённые устройства скрыты: драйвер не предоставляет устойчивый идентификатор");
      }
    }else m_discoveryStatus=tr("Не удалось перечислить WASAPI/ASIO устройства");
    refreshEndpointVolume();
    emit audioOutputsChanged();
  });
  refreshAudioOutputs();

  // Сигналы обоих голосов приходят сюда: наружу пропускаем только те, что
  // относятся к активному. Затухающий голос для внешнего мира молчит —
  // иначе он присылал бы и позицию, и «воспроизведение остановлено».
  auto connectVoice = [this](QMediaPlayer *player, bool second) {
    connect(player, &QMediaPlayer::playbackStateChanged, this,
            [this, second](QMediaPlayer::PlaybackState state) {
              if (nativeOutput() || second != m_secondVoiceActive) return;

              if (m_detachingSource) return;
              m_listeningActive = state == QMediaPlayer::PlayingState;
              m_listeningPosition = position();
              m_listeningClock.restart();
              emit playingChanged();
              emit normalizationChanged();

              switch (state) {
              case QMediaPlayer::PlayingState:
                emit playbackStarted();
                break;
              case QMediaPlayer::PausedState:
                emit playbackPaused();
                break;
              case QMediaPlayer::StoppedState:
                emit playbackStopped();
                break;
              default:
                break;
              }
            });

    connect(player, &QMediaPlayer::mediaStatusChanged, this,
            [this, second](QMediaPlayer::MediaStatus status) {
              if (nativeOutput() || second != m_secondVoiceActive) return;

              if (!m_detachingSource && m_hasSource && !m_endDelivered && status == QMediaPlayer::EndOfMedia) {
                finishFade();
                notifyTrackTransition();
                emit playbackFinished();
              }
            });

    connect(player, &QMediaPlayer::positionChanged, this,
            [this, second](qint64 position) {
              if (nativeOutput() || second != m_secondVoiceActive) return;

              if (m_detachingSource) return;
              if (m_listeningClock.isValid())
                m_listenedMs += ListeningProgress::credit(m_listeningPosition, position, m_listeningClock.elapsed(), m_listeningActive);
              m_listeningPosition = position;
              m_listeningClock.restart();
              emit positionChanged(position);
            });

    connect(player, &QMediaPlayer::durationChanged, this,
            [this, second](qint64 duration) {
              if (nativeOutput() || second != m_secondVoiceActive) return;

              emit durationChanged(duration);
            });

    connect(player, &QMediaPlayer::errorOccurred, this,
            [this, second](QMediaPlayer::Error, const QString &errorString) {
              if (nativeOutput() || second != m_secondVoiceActive) return;

              if (m_detachingSource) return;
              finishFade();
              emit errorOccurred(errorString);
            });
  };

  connectVoice(&m_player, false);
  connectVoice(&m_secondPlayer, true);

  m_fadeTimer.setInterval(kFadeTickMs);
  connect(&m_fadeTimer, &QTimer::timeout, this, [this]() {
    if (!m_fading) return;
    auto &incoming = activePlayer();
    auto &outgoing = idlePlayer();
    const auto status = incoming.mediaStatus();
    const qint64 now = m_fadeClock.elapsed();
    const qint64 position = incoming.position();
    if (position > 0 && position > m_fadeIncomingPosition) m_fadeLastAdvance = now;
    m_fadeIncomingPosition = position;
    const bool ready = incoming.playbackState() == QMediaPlayer::PlayingState &&
                       m_fadeLastAdvance >= 0 && now - m_fadeLastAdvance <= 1000 &&
                       status != QMediaPlayer::StalledMedia && status != QMediaPlayer::LoadingMedia &&
                       status != QMediaPlayer::InvalidMedia;
    const bool ended = outgoing.mediaStatus() == QMediaPlayer::EndOfMedia ||
                       outgoing.playbackState() == QMediaPlayer::StoppedState;
    const qint64 remaining = outgoing.duration() > 0
        ? qMax(qint64(0), outgoing.duration() - outgoing.position()) : -1;
    using Action = Playback::CrossfadeTiming::Action;
    switch (m_fadeTiming.update(now, ready, ended, m_crossfadeMs, remaining)) {
    case Action::Wait: return;
    case Action::Ramp: applyVolume(); return;
    case Action::Finish: finishFade(); return;
    case Action::Timeout:
      // Do not leave a silent incoming decoder running indefinitely.
      stop();
      emit crossfadeFinished();
      emit errorOccurred(tr("Следующий трек не начал или не восстановил воспроизведение"));
      return;
    }
  });
}

namespace {
QString outputId(const QAudioDevice &device) {
  return QString::fromLatin1(device.id().toHex());
}
}

QVariantList PlayerService::audioOutputs() const {
  QVariantList result;
#ifdef Q_OS_WIN
  result.append(QVariantMap{{"id", QString()}, {"title", tr("WASAPI Shared — по умолчанию (Windows)")}});
#else
  result.append(QVariantMap{{"id", QString()}, {"title", tr("По умолчанию (система)")}});
#endif
  for (const auto &device : m_availableOutputs) {
    if (device.isNull() || device.id().isEmpty()) continue;
    QString title = device.description();
#ifdef Q_OS_WIN
    title=QStringLiteral("WASAPI Shared — ")+title;
#endif
    if (device.isDefault()) title += tr(" (системное)");
    // Identical friendly names are possible for multiple USB DACs.
    int matching = 0;
    int ordinal = 0;
    for (const auto &other : m_availableOutputs) {
      if (other.description() != device.description()) continue;
      ++matching;
      if (other.id() == device.id()) ordinal = matching;
    }
    if (matching > 1) title += QStringLiteral(" [%1]").arg(ordinal);
    result.append(QVariantMap{{"id", outputId(device)}, {"title", title}});
  }
  for(const auto &item:m_nativeOutputs) result.append(item);
  if(nativeOutput()){
    bool found=false;for(const auto &item:m_nativeOutputs)if(item.toMap().value("id").toString()==m_preferredOutputId)found=true;
    if(!found)result.append(QVariantMap{{"id",m_preferredOutputId},{"title",tr("Прямой вывод (устройство пока недоступно)")}});
  }
  return result;
}

QString PlayerService::selectedOutputId() const {
  if(nativeOutput()) return m_preferredOutputId;
  for (const auto &device : m_availableOutputs)
    if (!device.isNull() && outputId(device) == m_preferredOutputId) return m_preferredOutputId;
  return {};
}

QString PlayerService::outputStatus() const {
  if(nativeOutput()) return m_nativeStatus.isEmpty()?tr("Прямой вывод: без DSP. %1. %2").arg(volumeControlStatus(),m_discoveryStatus):m_nativeStatus;
  if(!m_discoveryStatus.isEmpty() && m_effectiveAudioDevice.isNull())return m_discoveryStatus;
  if (m_effectiveAudioDevice.isNull()) return tr("Нет доступного аудиовыхода");
  const QString name = m_effectiveAudioDevice.description();
  if (!m_preferredOutputId.isEmpty() && selectedOutputId().isEmpty())
    return tr("Выбранное устройство отключено; используется %1. При подключении выбор восстановится.").arg(name);
  return tr("Назначенный выход: %1").arg(name)+(m_discoveryStatus.isEmpty()?QString():QStringLiteral(". ")+m_discoveryStatus);
}

void PlayerService::setPreferredOutputId(const QString &id) {
  if (id == m_preferredOutputId) return;
  if(toneRunning())stopExclusiveTone();
  const bool wasNative=nativeOutput();
  const bool willNative=id.startsWith(QStringLiteral("native:"));
  if(wasNative||willNative) emit outputModeChanging();
  // Also stop when used without PlaybackController (tests/standalone).
  if((wasNative||willNative)&&(m_hasSource||m_nativePhase!=NativePhase::Idle)) stop();
  m_preferredOutputId = id;
  updateMeterOutputs();
  resetEndpointVolume();
  if(m_persistVolume) {
    bool ok=false;const float shared=QSettings().value("playback/sharedVolume",1.0).toFloat(&ok);
    m_volume=willNative?1.0f:ok&&std::isfinite(shared)&&shared>=0&&shared<=1?shared:1.0f;
    m_lastAudibleVolume=m_volume>0?m_volume:0.25f;
    applyVolume();emit volumeChanged();
  }
  m_nativeStatus.clear();
  refreshAudioOutputs();
  if(m_nativeDiscovery.state()==QProcess::NotRunning)refreshEndpointVolume();
  if(wasNative!=willNative){emit crossfadeSettingsChanged();emit normalizationChanged();}
  emit audioRouteChanged();
}

void PlayerService::refreshAudioOutputs() {
  m_availableOutputs = QMediaDevices::audioOutputs();
  discoverNativeOutputs();
  QAudioDevice effective = QMediaDevices::defaultAudioOutput();
  if (!m_preferredOutputId.isEmpty()) {
    for (const auto &device : m_availableOutputs) {
      if (!device.isNull() && outputId(device) == m_preferredOutputId) {
        effective = device;
        break;
      }
    }
  }
  if (m_effectiveAudioDevice != effective || m_audioOutput.device() != effective ||
      m_secondOutput.device() != effective) {
    m_effectiveAudioDevice = effective;
    m_audioOutput.setDevice(effective);
    m_secondOutput.setDevice(effective);
    emit audioRouteChanged();
  }
  emit audioOutputsChanged();
}

QMediaPlayer &PlayerService::activePlayer() {
  return m_secondVoiceActive ? m_secondPlayer : m_player;
}

QAudioOutput &PlayerService::activeOutput() {
  return m_secondVoiceActive ? m_secondOutput : m_audioOutput;
}

QMediaPlayer &PlayerService::idlePlayer() {
  return m_secondVoiceActive ? m_player : m_secondPlayer;
}

QAudioOutput &PlayerService::idleOutput() {
  return m_secondVoiceActive ? m_audioOutput : m_secondOutput;
}

void PlayerService::setMeterEnabled(bool enabled){
  if(m_meterEnabled==enabled)return;
  m_meterEnabled=enabled;m_meterClock.invalidate();resetSharedMeters();
  updateNativeMeterEvents();
  updateMeterOutputs();
}
void PlayerService::setMeterMode(int mode){
  if(!AudioMeter::validMode(mode) || mode==m_meterMode)return;
  m_meterMode=mode;m_meterClock.invalidate();resetSharedMeters();
  updateNativeMeterEvents();
}
void PlayerService::updateNativeMeterEvents(){
#ifdef Q_OS_WIN
  // Clear the old mode first. A transient gap disables measurement safely.
  for(auto event:m_meterEvents)if(event)ResetEvent(event);
  if(m_meterEnabled && m_meterEvents[m_meterMode])SetEvent(m_meterEvents[m_meterMode]);
#endif
}
void PlayerService::updateMeterOutputs(){
  const bool sharedMeter=m_meterEnabled && !nativeOutput();
  m_player.setAudioBufferOutput(sharedMeter?&m_firstMeter:nullptr);
  m_secondPlayer.setAudioBufferOutput(sharedMeter?&m_secondMeter:nullptr);
}
void PlayerService::resetSharedMeters(){
  for(auto &voice:m_sharedMeters)voice.reset();
}
void PlayerService::receiveMeter(const QAudioBuffer &buffer,bool second){
  if(!m_meterEnabled || nativeOutput() || (!m_fading && second!=m_secondVoiceActive))return;
  auto &voice=m_sharedMeters[second?1:0];
  const auto &player=second?m_secondPlayer:m_player;
  if(player.playbackState()!=QMediaPlayer::PlayingState || !buffer.isValid() || buffer.byteCount()<=0){voice.reset();return;}
  const auto format=buffer.format();AudioMeter::Format kind;
  switch(format.sampleFormat()){
    case QAudioFormat::UInt8:kind=AudioMeter::Format::U8;break;
    case QAudioFormat::Int16:kind=AudioMeter::Format::S16;break;
    case QAudioFormat::Int32:kind=AudioMeter::Format::S32;break;
    case QAudioFormat::Float:kind=AudioMeter::Format::F32;break;
    default:voice.reset();return;
  }
  if(format.channelCount()<1 || format.channelCount()>64 || format.sampleRate()<=0){voice.reset();return;}
  if(!voice.fresh())voice.reset();
  voice.level=voice.envelope.update(std::span(buffer.constData<unsigned char>(),std::size_t(buffer.byteCount())),unsigned(format.channelCount()),kind,unsigned(format.sampleRate()),static_cast<AudioMeter::Mode>(m_meterMode));
  voice.clock.start();
}
QVariantList PlayerService::meterLevels() const {
  if(!m_meterEnabled || !isPlaying())return {};
  if(nativeOutput()){
    if(!m_meterClock.isValid() || m_meterClock.elapsed()>750)return {};
    return {double(m_meterLeft),double(m_meterRight)};
  }
  const auto &active=m_sharedMeters[m_secondVoiceActive?1:0];
  if(!m_fading){
    if(!active.fresh())return {};
    return {double(active.level.left),double(active.level.right)};
  }
  const auto &first=m_sharedMeters[0], &second=m_sharedMeters[1];
  const bool a=first.fresh() && m_player.playbackState()==QMediaPlayer::PlayingState;
  const bool b=second.fresh() && m_secondPlayer.playbackState()==QMediaPlayer::PlayingState;
  if(!a && !b)return {};
  // Estimate before master volume; use the same overlap/normalization gains
  // as applyVolume(). Separate decoder clocks prevent exact phase summation.
  const auto mixed=AudioMeter::estimateOverlap(a?first.level:AudioMeter::Peaks{},b?second.level:AudioMeter::Peaks{},m_firstMeterGain,m_secondMeterGain,static_cast<AudioMeter::Mode>(m_meterMode));
  return {double(mixed.left),double(mixed.right)};
}

bool PlayerService::isPlaying() const {
  if(nativeOutput())return m_nativePhase==NativePhase::Running;
  return (m_secondVoiceActive ? m_secondPlayer : m_player).playbackState()
      == QMediaPlayer::PlayingState;
}

bool PlayerService::usesDevice(const QIODevice *device) const {
  return device && (m_player.sourceDevice() == device || m_secondPlayer.sourceDevice() == device ||
                    m_sourceDevice.data() == device || m_secondSourceDevice.data() == device);
}

QString PlayerService::currentUrl() const {
  return m_currentUrl;
}

qint64 PlayerService::position() const {
  if(nativeOutput())return m_nativePosition;
  return (m_secondVoiceActive ? m_secondPlayer : m_player).position();
}

qint64 PlayerService::duration() const {
  if (m_trackDurationMs > 0) return m_trackDurationMs;
  if (nativeOutput()) return 0;

  return (m_secondVoiceActive ? m_secondPlayer : m_player).duration();
}

float PlayerService::volume() const {
  return m_volume;
}

bool PlayerService::isMuted() const {
  return m_muted;
}

int PlayerService::crossfadeMs() const {
  return nativeOutput()?0:m_crossfadeMs;
}

bool PlayerService::isCrossfading() const {
  return m_fading;
}

void PlayerService::setCrossfadeMs(int milliseconds) {
  const int bounded = qBound(0, milliseconds, 30000);
  if (m_crossfadeMs == bounded) return;
  m_crossfadeMs = bounded;
  emit crossfadeSettingsChanged();

  // Отключение завершает переход сразу; сокращение учтёт следующий tick.
  if (m_fading && m_crossfadeMs == 0) finishFade();
}

void PlayerService::play() {
  if(nativeOutput()){
    if(m_nativePhase==NativePhase::PausedStaging){
      if(nativeVolumeAllowed())m_nativePhase=NativeAudio::resumeStaging(m_nativePhase);
      return;
    }
    if(!NativeAudio::preparing(m_nativePhase)&&!NativeAudio::acceptsEvents(m_nativePhase)&&!m_nativePath.isEmpty())requestNativeStart();
    return;
  }
  activePlayer().play();
}

void PlayerService::playUrl(const QString &url) {
  if (url.isEmpty()) return;
  if(nativeOutput()){
    const auto qurl=QUrl(url);if(!qurl.isLocalFile()){nativeFailure(tr("Прямой вывод требует локальный файл"));return;}
    beginNativeFile(qurl.toLocalFile());return;
  }
  cancelFade();
  playOnActiveVoice(url, nullptr);
}

void PlayerService::playLocalCue(const QString &path,qint64 startFrame,qint64 endFrame) {
  if(!nativeOutput()){emit errorOccurred(tr("CUE пока поддерживается в WASAPI Exclusive и ASIO; Shared не переключается автоматически"));return;}
  if(startFrame<0||startFrame>=6480000||endFrame< -1||endFrame>6480000||(endFrame>=0&&endFrame<=startFrame)||!QFileInfo(path).isFile()){
    nativeFailure(tr("Некорректный диапазон CUE"));return;
  }
  beginNativeFile(path,startFrame,endFrame);
}

void PlayerService::playDevice(QIODevice *device) {
  if (!device) return;
  if(nativeOutput()){nativeFailure(tr("Прямой вывод ожидает полную загрузку файла"));return;}

  cancelFade();
  playOnActiveVoice({}, device);
}

void PlayerService::playUrlFading(const QString &url) {
  if (url.isEmpty()) return;

  // Без настроенного кроссфадинга или когда ничего не играет перехода нет:
  // трек просто сменяется, как раньше.
  if (crossfadeMs() <= 0 || !isPlaying()) {
    playUrl(url);
    return;
  }

  cancelFade();
  const bool incomingIsSecond = !m_secondVoiceActive;
  QMediaPlayer &incoming = incomingIsSecond ? m_secondPlayer : m_player;
  QAudioOutput &incomingOutput = incomingIsSecond ? m_secondOutput : m_audioOutput;

  (incomingIsSecond ? m_secondNormalization : m_firstNormalization) = m_nextNormalization;
  incomingOutput.setMuted(false);
  incomingOutput.setVolume(0.0f);
  if (auto *old = (incomingIsSecond ? m_secondSourceDevice : m_sourceDevice).data()) emit sourceAboutToBeDetached(old);
  { QScopedValueRollback<bool> detaching(m_detachingSource, true); incoming.setSource(QUrl(url)); }

  if (incomingIsSecond)
    m_secondSourceDevice.clear();
  else
    m_sourceDevice.clear();

  m_currentUrl = url;
  emit currentUrlChanged();

  // Входящий становится активным до play(): его сигналы должны быть
  // слышны, а сигналы уходящего — уже нет.
  m_fadeFromSecond = m_secondVoiceActive;
  m_sharedMeters[incomingIsSecond?1:0].reset();
  m_secondVoiceActive = incomingIsSecond;
  resetListeningProgress();
  m_hasSource = true;

  startFade();
  incoming.play();
}

void PlayerService::playDeviceFading(QIODevice *device) {
  if (!device) return;

  if (crossfadeMs() <= 0 || !isPlaying()) {
    playDevice(device);
    return;
  }

  cancelFade();
  const bool incomingIsSecond = !m_secondVoiceActive;
  QMediaPlayer &incoming = incomingIsSecond ? m_secondPlayer : m_player;
  QAudioOutput &incomingOutput = incomingIsSecond ? m_secondOutput : m_audioOutput;

  (incomingIsSecond ? m_secondNormalization : m_firstNormalization) = m_nextNormalization;
  incomingOutput.setMuted(false);
  incomingOutput.setVolume(0.0f);
  if (auto *old = (incomingIsSecond ? m_secondSourceDevice : m_sourceDevice).data(); old && old != device) emit sourceAboutToBeDetached(old);
  { QScopedValueRollback<bool> detaching(m_detachingSource, true); incoming.setSourceDevice(device); }

  if (incomingIsSecond)
    m_secondSourceDevice = device;
  else
    m_sourceDevice = device;

  m_currentUrl.clear();
  emit currentUrlChanged();

  m_fadeFromSecond = m_secondVoiceActive;
  m_sharedMeters[incomingIsSecond?1:0].reset();
  m_secondVoiceActive = incomingIsSecond;
  resetListeningProgress();
  m_hasSource = true;

  startFade();
  incoming.play();
}

void PlayerService::notifyTrackTransition() {
  if (!m_hasSource || m_endDelivered) return;
  m_endDelivered = true;
  emit playbackAboutToFinish();
}

void PlayerService::resetListeningProgress() {
  m_listenedMs = 0;
  m_listeningPosition = -1;
  m_listeningClock.invalidate();
  m_listeningActive = false;
  m_endDelivered = false;
}

void PlayerService::playOnActiveVoice(const QString &url, QIODevice *device) {
  m_meterClock.invalidate();resetSharedMeters();
  resetListeningProgress();
  m_hasSource = false;
  QMediaPlayer &player = activePlayer();
  (m_secondVoiceActive ? m_secondNormalization : m_firstNormalization) = m_nextNormalization;

  if (device != nullptr) {
    m_currentUrl.clear();

    if (auto *old = (m_secondVoiceActive ? m_secondSourceDevice : m_sourceDevice).data(); old && old != device)
      emit sourceAboutToBeDetached(old);
    if (m_secondVoiceActive)
      m_secondSourceDevice = device;
    else
      m_sourceDevice = device;
    { QScopedValueRollback<bool> detaching(m_detachingSource, true); player.setSourceDevice(device); }
    m_hasSource = true;
    applyVolume();
    if (player.error() != QMediaPlayer::NoError) { emit errorOccurred(player.errorString()); return; }
    player.play();
    return;
  }

  if (m_currentUrl != url) {
    m_currentUrl = url;

    if (auto *old = (m_secondVoiceActive ? m_secondSourceDevice : m_sourceDevice).data())
      emit sourceAboutToBeDetached(old);
    if (m_secondVoiceActive)
      m_secondSourceDevice.clear();
    else
      m_sourceDevice.clear();
    { QScopedValueRollback<bool> detaching(m_detachingSource, true); player.setSource(QUrl(url)); }
    emit currentUrlChanged();
  }

  m_hasSource = true;
  applyVolume();
  if (player.error() != QMediaPlayer::NoError) { emit errorOccurred(player.errorString()); return; }
  player.play();
}

void PlayerService::setTrackDuration(qint64 durationMs) {
  if (m_trackDurationMs != durationMs) {
    m_trackDurationMs = durationMs;
    emit durationChanged(duration());
  }
}

void PlayerService::pause() {
  m_meterClock.invalidate();resetSharedMeters();
  if(nativeOutput()) {
    const auto next=NativeAudio::pausePhase(m_nativePhase);
    // Keep an in-progress local write alive while paused. Stop/Next still cancel it.
    if(next!=NativePhase::PausedStaging)stopNativeProcess(false);
    else ++m_nativeGeneration;
    m_nativePhase=next;m_nativeStatus=tr("Прямой вывод: пауза, устройство освобождается");emit audioOutputsChanged();emit playingChanged();emit playbackPaused();return;
  }
  // Pause must silence both voices; finish the overlap before pausing.
  finishFade();
  activePlayer().pause();
}

void PlayerService::resume() {
  play();
}

void PlayerService::stop() {
  const bool hadSource = m_hasSource;
  stopNativeProcess(true);
  m_nativePosition=0;
  m_hasSource = false;
  m_fadeTimer.stop();
  m_fading = false;
  m_fadeTiming.reset();

  stopVoice(false, true);
  stopVoice(true, true);
  resetListeningProgress();
  emit playingChanged();
  if (!m_currentUrl.isEmpty()) {
    m_currentUrl.clear();
    emit currentUrlChanged();
  }
  applyVolume();
  if(nativeOutput())emit audioOutputsChanged();
  if (hadSource) emit playbackStopped();
}

void PlayerService::togglePlayback() {
  if (isPlaying())
    pause();
  else
    resume();
}

void PlayerService::seek(qint64 position) {
  m_meterClock.invalidate();resetSharedMeters();
  if(nativeOutput()) {
    if(m_nativePath.isEmpty())return;
    const bool playing=NativeAudio::preparing(m_nativePhase)||m_nativePhase==NativePhase::Running;
    stopNativeProcess(false);
    m_nativePosition=qBound(qint64(0),position,m_trackDurationMs>0?qMax(qint64(0),m_trackDurationMs-1):qint64(86400000));
    m_listeningPosition=-1;m_listeningClock.invalidate();emit positionChanged(m_nativePosition);
    if(playing)requestNativeStart();return;
  }
  finishFade();
  m_listeningPosition = -1;
  m_listeningClock.invalidate();
  QMediaPlayer &player = activePlayer();
  const qint64 effectiveDuration = m_trackDurationMs > 0 ? m_trackDurationMs : player.duration();

  if (position <= 0) {
    player.setPosition(0);
    return;
  }

  // Для стримов из QIODevice ffmpeg умеет искать только в пределах
  // уже скачанного буфера; если длительность неизвестна, всё равно
  // даём команду плееру — он сам обработает недоступный seek.
  if (effectiveDuration > 0) {
    const qint64 clampedPosition = qBound(qint64(0), position, effectiveDuration);
    player.setPosition(clampedPosition);
  } else {
    player.setPosition(position);
  }
}

QString PlayerService::selectedEndpointId() const {
  if(!wasapiExclusiveOutput())return {};
  for(const auto &item:m_nativeOutputs){const auto row=item.toMap();if(row.value("id").toString()==m_preferredOutputId)return row.value("endpointId").toString();}
  return {};
}
QString PlayerService::endpointVolumeKey() const {
  return QStringLiteral("playback/endpointVolume/")+QString::fromLatin1(QCryptographicHash::hash(m_volumeEndpoint.toUtf8(),QCryptographicHash::Sha256).toHex());
}
QString PlayerService::bitPerfectStatus() const {
  const auto limitation=tr("Физический выход ЦАП не измерен.");
  if(!nativeOutput())return tr("BP*: Shared — формат физического вывода не подтверждён.");
  if(!wasapiExclusiveOutput())return tr("BP*: ASIO — проверка фактического формата пока не реализована.");
  if(m_nativePhase!=NativePhase::Running)return tr("BP*: нет активного прямого потока.");
  if(m_nativeHadUnderrun)return tr("BP*: зарегистрированы пропуски буфера или события underflow.");
  if(!m_nativeExactCandidate)return tr("BP*: целочисленный Lossless или точный формат WASAPI не подтверждён.");
  if(!m_nativeProgressConfirmed)return tr("BP*: ожидается подтверждение продвижения потока.");
  return tr("BP*: целочисленный прямой тракт, формат WASAPI подтверждён; пропуски не обнаружены. ")+limitation;
}
QString PlayerService::volumeControlStatus() const {
  if(!nativeOutput())return tr("Программная громкость YaMusic (Shared)");
  if(hardwareVolumeAvailable()){
    QString text=tr("Громкость устройства Windows (аппаратная по данным драйвера); PCM не ослабляется программой");
    if(m_endpointMuted.has_value())text+=*m_endpointMuted?tr("; аппаратный Mute включён"):tr("; аппаратный Mute выключен");
    else text+=tr("; аппаратный Mute не подтверждён");
    return text;
  }
  if(m_endpointVolumeBusy && !m_hardwareVolume)return tr("Проверка аппаратной громкости устройства…");
  return tr("Прямой вывод: аппаратная регулировка не подтверждена; требуется 100%");
}
void PlayerService::saveVolume() {
  if(!m_persistVolume)return;
  if(!nativeOutput())QSettings().setValue("playback/sharedVolume",m_volume);
  else if(hardwareVolumeAvailable()&&!m_volumeEndpoint.isEmpty())QSettings().setValue(endpointVolumeKey(),m_volume);
}
void PlayerService::resetEndpointVolume() {
  m_endpointVolumeTimer.stop();m_endpointVolumeDeadline.stop();m_endpointVolumeWriteTimer.stop();
  m_pendingEndpointVolume.reset();m_inFlightEndpointVolume.reset();m_endpointMuted.reset();m_endpointVolumeReply.clear();
  m_endpointVolumeBusy=false;m_hardwareVolume=false;m_endpointVolumeFailed=false;m_volumeEndpoint.clear();
  if(m_endpointVolumeProcess.state()!=QProcess::NotRunning){m_endpointVolumeRetiring=true;m_endpointVolumeProcess.kill();}
  else m_endpointVolumeRetiring=false;
}
void PlayerService::refreshEndpointVolume() {
  if(!m_discoverNative)return;
  const QString id=selectedEndpointId();
  if(id==m_volumeEndpoint && (m_hardwareVolume || m_endpointVolumeBusy || m_endpointVolumeRetiring))return;
  const bool lostHardware=m_hardwareVolume;
  resetEndpointVolume();m_volumeEndpoint=id;
  if(lostHardware && (m_nativePhase==NativePhase::Running||NativeAudio::preparing(m_nativePhase)))pause();
  if(!m_endpointVolumeRetiring)startEndpointVolumeProcess();
  if(lostHardware)emit audioOutputsChanged();
}
void PlayerService::startEndpointVolumeProcess() {
  if(m_volumeEndpoint.isEmpty() || m_volumeEndpoint!=selectedEndpointId() || m_endpointVolumeProcess.state()!=QProcess::NotRunning)return;
  const auto helper=nativeHelperPath();
  if(helper.isEmpty()||!QFileInfo(helper).isFile())return;
  QStringList args{"--endpoint-volume",m_volumeEndpoint};
  bool ok=false;const float saved=QSettings().value(endpointVolumeKey()).toFloat(&ok);
  if(ok && std::isfinite(saved) && saved>=0 && saved<=1)args<<QString::number(double(saved),'g',9);
  m_volumeProcessEndpoint=m_volumeEndpoint;m_endpointVolumeReply.clear();m_endpointVolumeFailed=false;m_endpointVolumeBusy=true;
  m_endpointVolumeDeadline.start(5000);
  m_endpointVolumeProcess.start(helper,args);
}
void PlayerService::failEndpointVolume() {
  if(m_endpointVolumeRetiring || m_endpointVolumeFailed)return;
  m_endpointVolumeFailed=true;
  const bool lost=m_hardwareVolume;
  m_endpointVolumeDeadline.stop();m_endpointVolumeTimer.stop();m_endpointVolumeWriteTimer.stop();
  m_endpointVolumeBusy=false;m_hardwareVolume=false;m_endpointMuted.reset();m_pendingEndpointVolume.reset();m_inFlightEndpointVolume.reset();m_endpointVolumeReply.clear();
  if(m_endpointVolumeProcess.state()!=QProcess::NotRunning)m_endpointVolumeProcess.kill();
  if(lost && nativeOutput() && (m_nativePhase==NativePhase::Running||NativeAudio::preparing(m_nativePhase)))pause();
  emit audioOutputsChanged();emit volumeChanged();
}
void PlayerService::readEndpointVolumeReply() {
  if(m_endpointVolumeRetiring || m_endpointVolumeFailed)return;
  if(!m_endpointVolumeBusy || !ProcessReadLimits::append(m_endpointVolumeProcess,QProcess::StandardOutput,m_endpointVolumeReply,1024)){failEndpointVolume();return;}
  const auto end=m_endpointVolumeReply.indexOf('\n');if(end<0)return;
  if(end!=m_endpointVolumeReply.size()-1 || m_volumeProcessEndpoint!=m_volumeEndpoint || m_volumeEndpoint!=selectedEndpointId()){failEndpointVolume();return;}
  const auto doc=QJsonDocument::fromJson(m_endpointVolumeReply.trimmed());m_endpointVolumeReply.clear();
  const auto obj=doc.object();const auto v=obj.value("volume").toDouble(-1);
  if(!doc.isObject() || obj.value("event").toString()!="endpoint-volume" || !obj.value("supported").isBool() || !obj.value("supported").toBool() || !std::isfinite(v) || v<0 || v>1 || (obj.contains("muted")&&!obj.value("muted").isBool())){failEndpointVolume();return;}
  m_endpointVolumeDeadline.stop();m_endpointVolumeBusy=false;m_inFlightEndpointVolume.reset();
  const auto oldMute=m_endpointMuted;const bool first=!m_hardwareVolume;
  m_hardwareVolume=true;m_endpointMuted=obj.contains("muted")?std::optional<bool>(obj.value("muted").toBool()):std::nullopt;
  const bool levelChanged=first || std::abs(float(v)-m_volume)>=0.0001f;
  if(levelChanged){m_volume=float(v);if(m_volume>0)m_lastAudibleVolume=m_volume;saveVolume();}
  if(!m_endpointVolumeTimer.isActive())m_endpointVolumeTimer.start();
  if(m_pendingEndpointVolume && !m_endpointVolumeWriteTimer.isActive())m_endpointVolumeWriteTimer.start();
  // Publish fully committed state; synchronous UI notifications may change route.
  if(levelChanged){applyVolume();emit volumeChanged();}
  if(first || oldMute!=m_endpointMuted)emit audioOutputsChanged();
}
void PlayerService::sendEndpointVolumeCommand(const QByteArray &command) {
  if(m_endpointVolumeBusy || m_endpointVolumeRetiring || m_endpointVolumeFailed || !m_hardwareVolume)return;
  if(m_volumeProcessEndpoint!=m_volumeEndpoint || m_volumeEndpoint!=selectedEndpointId() || m_endpointVolumeProcess.state()!=QProcess::Running){failEndpointVolume();return;}
  m_endpointVolumeBusy=true;m_endpointVolumeDeadline.start(5000);
  if(m_endpointVolumeProcess.write(command)!=command.size())failEndpointVolume();
}
void PlayerService::pollEndpointVolume() {
  if(!m_hardwareVolume)return;
  if(m_volumeEndpoint!=selectedEndpointId()){refreshEndpointVolume();return;}
  if(m_pendingEndpointVolume){flushEndpointVolumeWrite();return;}
  sendEndpointVolumeCommand("read\n");
}
void PlayerService::flushEndpointVolumeWrite() {
  if(!m_pendingEndpointVolume || m_endpointVolumeBusy || !m_hardwareVolume)return;
  const float requested=*m_pendingEndpointVolume;m_pendingEndpointVolume.reset();m_inFlightEndpointVolume=requested;
  sendEndpointVolumeCommand(QByteArray("set ")+QByteArray::number(double(requested),'g',9)+'\n');
}
void PlayerService::toggleVolumeSilence() {
  const float current=m_pendingEndpointVolume.value_or(m_inFlightEndpointVolume.value_or(m_volume));
  setVolume(current>0?0.0f:m_lastAudibleVolume);
}
void PlayerService::setVolume(float volume) {
  if(!std::isfinite(volume))return;
  const float requested=qBound(0.0f, volume, 1.0f);
  if(hardwareVolumeAvailable()) {
    m_pendingEndpointVolume=requested;
    if(!m_endpointVolumeWriteTimer.isActive())m_endpointVolumeWriteTimer.start();
    return;
  }
  m_volume=requested;
  if(m_volume>0)m_lastAudibleVolume=m_volume;
  saveVolume();
  if(nativeOutput() && !nativeVolumeAllowed() && (m_nativePhase==NativePhase::Running||NativeAudio::preparing(m_nativePhase)))pause();
  applyVolume();
  emit volumeChanged();
}

void PlayerService::setMuted(bool muted) {
  if (m_muted == muted) return;

  m_muted = muted;
  if(nativeOutput()&&muted&&(m_nativePhase==NativePhase::Running||NativeAudio::preparing(m_nativePhase)))pause();
  applyVolume();
  emit mutedChanged();
}

void PlayerService::toggleMute() {
  setMuted(!m_muted);
}

void PlayerService::applyVolume() {
  double firstFactor = 1.0;
  double secondFactor = 0.0;

  if (m_fading) {
    const double progress = m_fadeTiming.progress();
    const Playback::CrossfadeGains gains = Playback::crossfadeGains(progress);

    // Гаснет тот голос, который был активным до перехода.
    secondFactor = m_fadeFromSecond ? gains.out : gains.in;
    firstFactor = m_fadeFromSecond ? gains.in : gains.out;
  } else {
    secondFactor = m_secondVoiceActive ? 1.0 : 0.0;
    firstFactor = m_secondVoiceActive ? 0.0 : 1.0;
  }

  if (m_normalizationEnabled && !nativeOutput()) {
    firstFactor *= m_firstNormalization.info.gain;
    secondFactor *= m_secondNormalization.info.gain;
  }
  if (m_fading) {
    const auto safe = Playback::limitOverlap({firstFactor, secondFactor});
    firstFactor = safe.out;
    secondFactor = safe.in;
  }
  m_firstMeterGain=firstFactor; m_secondMeterGain=secondFactor;
  m_firstExpectedVolume = m_volume * firstFactor;
  m_secondExpectedVolume = m_volume * secondFactor;
  m_audioOutput.setVolume(static_cast<float>(m_firstExpectedVolume));
  m_secondOutput.setVolume(static_cast<float>(m_secondExpectedVolume));
  m_audioOutput.setMuted(m_muted);
  m_secondOutput.setMuted(m_muted);
  emit normalizationChanged();
}

void PlayerService::startFade() {
  m_fadeTiming.reset();
  m_fading = true;
  m_fadeIncomingPosition = -1;
  m_fadeLastAdvance = -1;
  m_fadeClock.start();

  applyVolume();

  if (m_crossfadeMs <= 0) {
    finishFade();
    return;
  }

  m_fadeTimer.start();
}

void PlayerService::finishFade() {
  m_fadeTimer.stop();

  if (!m_fading) return;

  m_fading = false;
  m_fadeTiming.reset();

  // Уходящий голос больше не нужен: глушим и отпускаем источник.
  stopVoice(m_fadeFromSecond, true);
  applyVolume();

  emit crossfadeFinished();
}

void PlayerService::cancelFade() {
  if (!m_fading) return;

  m_fadeTimer.stop();
  m_fading = false;
  m_fadeTiming.reset();

  // Переход прервали (например, выбрали другой трек) — уходящий гасим сразу.
  stopVoice(m_fadeFromSecond, true);
  applyVolume();
}

void PlayerService::stopVoice(bool second, bool clearSource) {
  m_sharedMeters[second?1:0].reset();
  QMediaPlayer &player = second ? m_secondPlayer : m_player;

  QScopedValueRollback<bool> detaching(m_detachingSource, clearSource);
  if (clearSource) {
    if (auto *old = (second ? m_secondSourceDevice : m_sourceDevice).data()) emit sourceAboutToBeDetached(old);
  }
  player.stop();

  if (!clearSource) return;

  (second ? m_secondNormalization : m_firstNormalization) = {};
  player.setSource(QUrl());

  if (second)
    m_secondSourceDevice.clear();
  else
    m_sourceDevice.clear();
}

void PlayerService::setNormalizationEnabled(bool enabled) {
  m_normalizationEnabled = enabled;
  applyVolume();
}
void PlayerService::setNextNormalization(const QString &trackId, const Playback::NormalizationInfo &info) {
  m_nextNormalization = {trackId, info};
  if (!info.valid() || !std::isfinite(info.gain) || info.gain <= 0.0 || info.gain > 1.0) {
    m_nextNormalization.info.gain = 1.0;
    if (info.valid()) m_nextNormalization.info.source = Playback::NormalizationSource::Invalid;
  }
}

const PlayerService::VoiceNormalization &PlayerService::activeNormalization() const {
  return m_secondVoiceActive ? m_secondNormalization : m_firstNormalization;
}
double PlayerService::activeOutputVolume() const {
  return (m_secondVoiceActive ? m_secondOutput : m_audioOutput).volume();
}
double PlayerService::expectedOutputVolume() const {
  return m_secondVoiceActive ? m_secondExpectedVolume : m_firstExpectedVolume;
}
bool PlayerService::activeOutputMuted() const {
  return (m_secondVoiceActive ? m_secondOutput : m_audioOutput).isMuted();
}
bool PlayerService::normalizationOutputMatches() const {
  // Independently verify the steady-state equation, not just the value written by applyVolume().
  const auto &info = activeNormalization().info;
  const double expected = m_fading ? expectedOutputVolume() :
      m_volume * (m_normalizationEnabled ? info.gain : 1.0);
  return Playback::outputMatches(expected, activeOutputVolume()) && activeOutputMuted() == m_muted;
}
int PlayerService::normalizationState() const {
  if (nativeOutput() || !m_normalizationEnabled) return NormOff;
  if (activeNormalization().trackId.isEmpty()) return NormNoTrack;
  if (!normalizationOutputMatches()) return NormMismatch;
  if (m_fading) return NormFade;
  const auto &info = activeNormalization().info;
  if (info.source == Playback::NormalizationSource::Missing) return NormMissing;
  if (info.source == Playback::NormalizationSource::Invalid) return NormInvalid;
  if (m_muted || m_volume <= 0.0f) return NormSilent;
  return info.gain < 1.0 - 1e-8 ? NormApplied : NormUnity;
}
QString PlayerService::normalizationDisplay() const {
  switch (normalizationState()) {
    case NormOff: return tr("Выкл.");
    case NormApplied: return tr("%1 дБ").arg(Playback::gainDb(activeNormalization().info.gain), 0, 'f', 1);
    case NormUnity: return tr("0 дБ");
    case NormMissing: return tr("Нет данных");
    case NormInvalid: case NormMismatch: return tr("Ошибка");
    case NormFade: return tr("Переход");
    case NormSilent: return tr("Без звука");
    default: return QStringLiteral("—");
  }
}
QString PlayerService::normalizationStatus() const {
  const auto &info = activeNormalization().info;
  switch (normalizationState()) {
    case NormOff: return tr("Нормализация выключена");
    case NormNoTrack: return tr("Нормализация включена: нет активного источника");
    case NormMissing: return tr("Нормализация: сервер не передал данные громкости");
    case NormInvalid: return tr("Нормализация: некорректные данные громкости");
    case NormMismatch: return tr("Нормализация: ошибка установки громкости");
    case NormFade: return tr("Нормализация: переход между треками");
    case NormSilent: return tr("Нормализация: звук отключён");
    case NormUnity: return tr("Нормализация: 0 дБ, ослабление не требуется");
    case NormApplied: return tr("Нормализация: %1 дБ, уровень установлен%2")
        .arg(Playback::gainDb(info.gain), 0, 'f', 2)
        .arg(isPlaying() ? QString() : tr(" (нет воспроизведения)"));
  }
  return {};
}
QString PlayerService::normalizationReport() const {
  if(nativeOutput())return tr("Прямой вывод: DSP и нормализация отключены; QAudioOutput не используется. Измерение ЦАП не выполнено.");
  const auto &voice = activeNormalization();
  const auto &info = voice.info;
  QString source;
  switch (info.source) {
    case Playback::NormalizationSource::Missing: source = "missing"; break;
    case Playback::NormalizationSource::Invalid: source = "invalid"; break;
    case Playback::NormalizationSource::R128: source = "R128"; break;
    case Playback::NormalizationSource::Legacy: source = "legacy"; break;
  }
  QString id = voice.trackId;
  id.replace('\n', ' ').replace('\r', ' ');
  const double expected = m_fading ? expectedOutputVolume() :
      m_volume * (m_normalizationEnabled ? info.gain : 1.0);
  const double actual = activeOutputVolume();
  const QString observedGain = m_volume > 0.0f && actual > 0.0 && !m_fading
      ? QString::number(Playback::gainDb(actual / m_volume), 'f', 3) : QStringLiteral("n/a");
  QString result;
  if (!m_normalizationEnabled) result = "OFF";
  else if (voice.trackId.isEmpty()) result = "NO_SOURCE";
  else if (!normalizationOutputMatches()) result = "FAIL_OUTPUT";
  else if (m_fading) result = "CROSSFADE_RETRY";
  else if (!info.valid()) result = "NO_VALID_METADATA";
  else if (m_muted || m_volume <= 0.0f) result = "SILENT";
  else if (!isPlaying()) result = "NOT_PLAYING";
  else if (info.gain >= 1.0 - 1e-8) result = "PASS_UNITY";
  else result = "PASS_GAIN";
  return QStringLiteral("result=%1 track=%2 source=%3 enabled=%4 playing=%5 muted=%6 crossfade=%7\n"
                        "metadata_level=%8 metadata_peak=%9 calculated_gain_db=%10\n"
                        "user_volume=%11 expected_output=%12 observed_QAudioOutput=%13 observed_gain_db=%14\n"
                        "output_readback_match=%15 (software output control, not PCM loopback)")
      .arg(result, id.isEmpty() ? QStringLiteral("none") : id, source)
      .arg(m_normalizationEnabled).arg(isPlaying()).arg(activeOutputMuted()).arg(m_fading)
      .arg(info.valid() ? QString::number(info.level, 'f', 3) : QStringLiteral("n/a"))
      .arg(info.valid() ? QString::number(info.peak, 'f', 3) : QStringLiteral("n/a"))
      .arg(Playback::gainDb(info.gain), 0, 'f', 3)
      .arg(m_volume, 0, 'f', 6).arg(expected, 0, 'f', 6).arg(actual, 0, 'f', 6)
      .arg(observedGain).arg(normalizationOutputMatches());
}

// Native routes are opt-in. The helper is an independent process, so a failed
// vendor driver is killed without blocking Qt's GUI. No automatic shared fallback.
PlayerService::~PlayerService(){
  setMeterEnabled(false);
  m_endpointVolumeProcess.disconnect(this);
  resetEndpointVolume();
  if(m_endpointVolumeProcess.state()!=QProcess::NotRunning)m_endpointVolumeProcess.waitForFinished(1000);
  m_nativePhase=NativePhase::Idle;
  m_nativeLaunchTimer.stop();m_nativeWatchdog.stop();m_nativeStageTimer.stop();m_nativePreparationDeadline.stop();m_nativeDiscoveryWatchdog.stop();
  if(m_nativeStaging)m_nativeStaging->cancelled.store(true,std::memory_order_release);
  m_toneDeadline.stop();m_toneProcess.disconnect(this);
  if(toneRunning()){m_toneProcess.kill();m_toneProcess.waitForFinished(2000);}
  m_nativeProcess.disconnect(this);m_nativeDiscovery.disconnect(this);
  if(m_nativeProcess.state()!=QProcess::NotRunning){m_nativeProcess.kill();m_nativeProcess.waitForFinished(2000);}
  if(m_nativeDiscovery.state()!=QProcess::NotRunning){m_nativeDiscovery.kill();m_nativeDiscovery.waitForFinished(2000);}
#ifdef Q_OS_WIN
  for(auto event:m_meterEvents)if(event)CloseHandle(event);
#endif
}
QString PlayerService::nativeHelperPath() const {
#ifdef Q_OS_WIN
  return QDir(QCoreApplication::applicationDirPath()).filePath("YaMusicNativeAudio.exe");
#else
  return {};
#endif
}
void PlayerService::startExclusiveTone(int rate){
  if(toneRunning())return;
  if(!wasapiExclusiveOutput() || !(rate==44100||rate==48000||rate==88200||rate==96000||rate==192000))return;
  if(m_nativePhase!=NativePhase::Idle || m_hasSource || m_nativeProcess.state()!=QProcess::NotRunning || m_nativeDiscovery.state()!=QProcess::NotRunning || (!m_hardwareVolume && (m_endpointVolumeBusy||m_endpointVolumeRetiring))){
    m_toneStatus=tr("Сначала остановите воспроизведение и дождитесь освобождения устройства");emit toneChanged();return;
  }
  const QString helper=nativeHelperPath();
  if(helper.isEmpty()||!QFileInfo(helper).isFile()){m_toneStatus=tr("Модуль прямого вывода недоступен");emit toneChanged();return;}
  const QString endpoint=selectedEndpointId();
  if(endpoint.isEmpty()){m_toneStatus=tr("Не подтверждён идентификатор WASAPI; обновите список устройств");emit toneChanged();return;}
  const QString path=QDir(PortablePaths::root()).filePath("YaMusic-exclusive-tone.log");
  m_toneProcess.setProcessChannelMode(QProcess::MergedChannels);
  m_toneProcess.setStandardOutputFile(path,QIODevice::Truncate);
  m_toneCancelled=false;m_toneStatus=tr("Тест 1 кГц, 5 секунд, уровень −30 dBFS…");
  m_toneDeadline.start(20000);
  m_toneProcess.start(helper,{"--tone",m_preferredOutputId,QString::number(rate),m_exclusiveOptions.polling?"polling":"event",QString::number(m_exclusiveOptions.pcm),QString::number(m_exclusiveOptions.latency),"--endpoint",endpoint});
  emit toneChanged();
}
void PlayerService::stopExclusiveTone(){
  if(!toneRunning())return;
  m_toneCancelled=true;m_toneDeadline.stop();m_toneProcess.kill();
  m_toneStatus=tr("Тест остановлен или истёк тайм-аут. См. журнал");emit toneChanged();
}
void PlayerService::discoverNativeOutputs(){
  if(!m_discoverNative||toneRunning())return;
  const QString helper=nativeHelperPath();
  if(helper.isEmpty()||!QFileInfo(helper).isFile()){
#ifdef Q_OS_WIN
    m_discoveryStatus=tr("Модуль прямого вывода не установлен");
#endif
    return;
  }
  if(m_nativeDiscovery.state()!=QProcess::NotRunning||m_nativeProcess.state()!=QProcess::NotRunning||m_nativePhase==NativePhase::LaunchPending)return;
  m_nativeDiscoveryOverflow = false;
  m_nativeDiscovery.start(helper,{"--list"});
  m_nativeDiscoveryWatchdog.start(12000);
}
void PlayerService::stopNativeProcess(bool releaseSource){
  if(toneRunning())stopExclusiveTone();
  ++m_nativeGeneration;
  m_meterClock.invalidate();
  m_nativePhase=NativePhase::Idle;m_nativeExactCandidate=false;m_nativeProgressConfirmed=false;m_nativeLaunchTimer.stop();m_nativeWatchdog.stop();
  m_nativeStageTimer.stop();m_nativePreparationDeadline.stop();if(m_nativeStaging){m_nativeStaging->cancelled.store(true,std::memory_order_release);m_nativeStaging.reset();}
  m_nativeMessages.clear();
  if(m_nativeProcess.state()!=QProcess::NotRunning)m_nativeProcess.kill();
  m_listeningActive=false;
  if(releaseSource){
    m_nativePath.clear();m_nativeCueStart=-1;m_nativeCueEnd=-1;m_nativeStatus.clear();m_nativeWarningForSource=false;m_nativeWarningPlayed=false;m_nativeWarningPending=false;m_nativeWarningSkipFuture=false;
    if(m_nativeTemp)m_nativeRetired.push_back(std::move(m_nativeTemp));
    if(m_nativeProcess.state()==QProcess::NotRunning)m_nativeRetired.clear();
  }
}
void PlayerService::nativeFailure(const QString &message){
  stopNativeProcess(false);m_nativePhase=NativePhase::Error;m_nativeStatus=message;logNative("OUTPUT_ERROR "+message);emit audioOutputsChanged();emit playingChanged();emit errorOccurred(message);
}
void PlayerService::clearUnlaunchedNativeWarning(){
  m_nativeWarningPending=false; m_nativeWarningSkipFuture=true;
  // Once launched, preserve protocol flags until the helper reports its
  // warning completion. Never kill a potentially running music stream.
  if(m_nativePhase!=NativePhase::Starting && m_nativePhase!=NativePhase::Running && m_nativePhase!=NativePhase::Draining)
    m_nativeWarningForSource=false;
}
void PlayerService::beginNativeFile(const QString &path,qint64 startFrame,qint64 endFrame){
  const bool warning=m_nativeWarningPending;
  stopNativeProcess(true);
  m_nativeWarningForSource=warning;m_nativeWarningPlayed=false;
  m_nativeCueStart=startFrame;m_nativeCueEnd=endFrame;
  publishNativeFile(path,true);
}
void PlayerService::publishNativeFile(const QString &path,bool start){
  m_nativePath=path;m_nativePosition=0;m_currentUrl=QUrl::fromLocalFile(path).toString();
  resetListeningProgress();m_hasSource=true;m_nativePhase=NativePhase::Paused;
  const auto generation=m_nativeGeneration;
  emit currentUrlChanged();
  if(generation!=m_nativeGeneration)return;
  emit positionChanged(0);
  if(start && generation==m_nativeGeneration && m_nativePhase==NativePhase::Paused && m_nativePath==path)requestNativeStart();
}
void PlayerService::playNativeBytes(const QByteArray &bytes){
  if(!nativeOutput())return;
  if(bytes.isEmpty()||bytes.size()>256LL*1024*1024){nativeFailure(tr("Некорректный размер аудиофайла"));return;}
  const auto dir=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if(dir.isEmpty()||!QDir().mkpath(dir)){nativeFailure(tr("Не удалось создать каталог аудиокэша"));return;}
  const auto job=std::make_shared<NativeStaging>();
  const bool warning=m_nativeWarningPending;
  stopNativeProcess(true);m_nativeWarningPending=warning;
  auto lease=audioBufferBudget().acquire(static_cast<std::size_t>(bytes.size()));
  if(!lease){nativeFailure(tr("Предыдущая подготовка аудио ещё освобождает память; повторите запуск"));return;}
  m_nativeStaging=job;m_nativePhase=NativePhase::Staging;
  m_nativeStatus=tr("Подготовка локального аудиофайла…");
  auto payload=std::make_shared<NativeStagePayload>(NativeStagePayload{std::move(lease),bytes});
  QThreadPool::globalInstance()->start([job,payload,dir](){
    const auto &bytes=payload->bytes;
    if(job->cancelled.load(std::memory_order_acquire)){job->ready.store(true,std::memory_order_release);return;}
    QTemporaryFile file(QDir(dir).filePath("native-XXXXXX.audio"));
    if(!file.open())job->error=QStringLiteral("Не удалось создать файл прямого вывода");
    else {
      constexpr qsizetype chunk=1024*1024;
      for(qsizetype offset=0;offset<bytes.size()&&!job->cancelled.load(std::memory_order_acquire);){
        const auto n=qMin(chunk,bytes.size()-offset);
        if(file.write(bytes.constData()+offset,n)!=n){job->error=QStringLiteral("Не удалось записать файл прямого вывода");break;}offset+=n;
      }
      if(job->error.isEmpty()&&!job->cancelled.load(std::memory_order_acquire)){
        if(!file.flush())job->error=QStringLiteral("Не удалось завершить запись файла прямого вывода");
        else {job->path=file.fileName();file.setAutoRemove(false);}
      }
      file.close();
    }
    job->ready.store(true,std::memory_order_release);
  });
  m_nativePreparationDeadline.start(60000);m_nativeStageTimer.start();emit audioOutputsChanged();
}
void PlayerService::requestNativeStart(){
  if(m_nativePath.isEmpty()||!QFileInfo(m_nativePath).isFile()){nativeFailure(tr("Локальный аудиофайл недоступен"));return;}
  if(!nativeVolumeAllowed()){pause();m_nativeStatus=tr("Прямой вывод: установите громкость 100%, выключите mute и отрегулируйте уровень на ЦАП");emit audioOutputsChanged();return;}
  m_nativePhase=NativePhase::LaunchPending;m_nativeStatus=tr("Открытие прямого аудиовыхода…");
  m_nativePreparationDeadline.start(30000);m_nativeLaunchTimer.start();emit audioOutputsChanged();
}
void PlayerService::startNativeProcess(){
  if(m_nativePhase!=NativePhase::LaunchPending||!nativeOutput())return;
  if(!nativeVolumeAllowed()){nativeFailure(tr("Прямой вывод требует громкости 100% и выключенного mute"));return;}
  if(toneRunning()){stopExclusiveTone();m_nativeLaunchTimer.start();return;}
  if(m_nativeProcess.state()!=QProcess::NotRunning){m_nativeLaunchTimer.start();return;}
  if(m_nativeDiscovery.state()!=QProcess::NotRunning || (wasapiExclusiveOutput() && !m_volumeEndpoint.isEmpty() && !m_hardwareVolume && (m_endpointVolumeBusy || m_endpointVolumeRetiring))){m_nativeLaunchTimer.start();return;}
  if(m_discoverNative && wasapiExclusiveOutput() && selectedEndpointId().isEmpty()){nativeFailure(tr("Не подтверждён точный ID устройства WASAPI; обновите список аудиовыходов"));return;}
  m_nativeRetired.clear();m_nativeMessages.clear();m_nativeHadUnderrun=false;m_nativeExactCandidate=false;m_nativeProgressConfirmed=false;
  m_nativeClockBucket=0;m_nativeLastUnderrunLogMs=-1;m_nativeLoggedMissing=0;m_nativeLoggedHost=0;
  m_nativePreparationDeadline.stop();
  m_nativePhase=NativePhase::Starting;
  // A CUE seek may decode the prefix of a large album. The worker stays cancellable.
  m_nativeWatchdog.start(m_nativeCueStart>=0?120000:30000);
  for(const auto &item:m_nativeOutputs){const auto row=item.toMap();if(row.value("id").toString()==m_preferredOutputId){logNative("OUTPUT_REQUEST "+row.value("title").toString());break;}}
  if(wasapiExclusiveOutput())logNative(QString("OUTPUT_OPTIONS timing=%1 pcm=%2 requested_latency_ms=%3")
      .arg(m_exclusiveOptions.polling?"polling":"event").arg(m_exclusiveOptions.pcm).arg(m_exclusiveOptions.latency));
  // A paused/stopped helper must not replay a warning disabled during startup.
  if(m_nativeWarningSkipFuture)m_nativeWarningForSource=false;
  QStringList args={"--play",m_preferredOutputId,m_nativePath,QString::number(m_nativePosition),m_nativeWarningForSource&&!m_nativeWarningPlayed?"warning":"music",
      m_exclusiveOptions.polling?"polling":"event",QString::number(m_exclusiveOptions.pcm),QString::number(m_exclusiveOptions.latency)};
  if(m_nativeCueStart>=0)args<<QString::number(m_nativeCueStart)<<QString::number(m_nativeCueEnd);
  const QString endpoint=selectedEndpointId();
  if(!endpoint.isEmpty())args<<QStringLiteral("--endpoint")<<endpoint;
  #ifdef Q_OS_WIN
  if(m_meterEventName.isEmpty()){
    const QString name=QStringLiteral("Local\\YaMusic-meter-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool complete=true;
    for(int i=0;i<3;++i){
      const QString eventName=name+QStringLiteral("-")+QString::number(i);
      HANDLE event=CreateEventW(nullptr,TRUE,FALSE,reinterpret_cast<LPCWSTR>(eventName.utf16()));
      if(event && GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(event);event=nullptr;}
      if(!event){complete=false;break;}
      m_meterEvents[i]=event;
    }
    if(complete){m_meterEventName=name;updateNativeMeterEvents();}
    else for(auto &event:m_meterEvents){if(event)CloseHandle(event);event=nullptr;}
  }
  if(!m_meterEventName.isEmpty())args<<QStringLiteral("--meter-events")<<m_meterEventName;
#endif
  m_nativeProcess.start(nativeHelperPath(),args);
}
void PlayerService::readNativeMessages(){
  if(!NativeAudio::acceptsEvents(m_nativePhase)) return;
  const auto generation=m_nativeGeneration;
  if(!ProcessReadLimits::append(m_nativeProcess, QProcess::StandardOutput, m_nativeMessages, 65536)) {
    nativeFailure(tr("Превышен лимит или ошибка чтения ответа аудиодвижка"));return;
  }
  for(;;){
    const auto newline=m_nativeMessages.indexOf('\n');if(newline<0){if(m_nativeMessages.size()>4096)nativeFailure(tr("Слишком длинное сообщение аудиодвижка"));return;}
    if (newline > 4096) { nativeFailure(tr("Слишком длинное сообщение аудиодвижка")); return; }
    QJsonParseError parseError;
    const auto doc=QJsonDocument::fromJson(m_nativeMessages.left(newline), &parseError);m_nativeMessages.remove(0,newline+1);
    if(parseError.error!=QJsonParseError::NoError || !doc.isObject()) { nativeFailure(tr("Некорректный JSON аудиодвижка")); return; }
    const auto o=doc.object();
    const auto event=o.value("event").toString();
    const auto invalid=[this](){nativeFailure(tr("Некорректное сообщение аудиодвижка"));};
    if(event=="started"){
      const auto format=o.value("format").toString().toStdString(), mode=o.value("mode").toString().toStdString();
      if(m_nativePhase!=NativePhase::Starting || !NativeAudio::Protocol::started(o.value("rate").toDouble(-1),
          o.value("channels").toDouble(-1),o.value("containerBits").toDouble(-1),format,mode) ||
          !NativeAudio::Protocol::requestedPrecision(o.value("containerBits").toDouble(-1),o.value("requestedValidBits").toDouble(-1),format,mode) ||
          (m_preferredOutputId.startsWith("native:3:") && mode!="ASIO") ||
          (m_preferredOutputId.startsWith("native:13:") && mode!="WASAPI Exclusive")) {invalid();return;}
      if(!NativeAudio::Protocol::buffering(o.value("driverLatencyMs").toDouble(-2),o.value("ringFrames").toDouble(-1),o.value("prefillFrames").toDouble(-1))) {invalid();return;}
      const auto rawDuration=o.value("durationMs").toDouble(0);
      if((o.contains("durationMs")&&!o.value("durationMs").isDouble()) || !NativeAudio::Protocol::integer(rawDuration,0,86400000)){invalid();return;}
      m_nativePhase=NativePhase::Running;m_nativeWarningPlayed=true;m_nativeWatchdog.start(10000);
      if(m_trackDurationMs<=0 && rawDuration>0){setTrackDuration(qint64(rawDuration));if(generation!=m_nativeGeneration)return;}
      const QString type=o.value("format").toString()=="float"?QStringLiteral("Float32"):tr("PCM %1 бит").arg(o.value("containerBits").toInt());
      m_nativeStatus=tr("%1: %2 Гц · %3 кан. · %4 (контейнер), без DSP").arg(o.value("mode").toString()).arg(o.value("rate").toInt()).arg(o.value("channels").toInt()).arg(type);
      m_nativeExactCandidate=false;
      if(mode=="WASAPI Exclusive") {
        const int ar=o.value("actualRate").toInt(),
          ab=o.value("actualContainerBits").toInt(), av=o.value("actualValidBits").toInt();
        const bool formatConfirmed=NativeAudio::Protocol::reportedWasapiFormat(o.value("formatQueryResult").toDouble(-1),
           o.value("actualRate").toDouble(-1),o.value("actualChannels").toDouble(-1),
           o.value("actualContainerBits").toDouble(-1),o.value("actualValidBits").toDouble(-1),o.value("actualTag").toDouble(-1),
           o.value("rate").toDouble(-1),o.value("channels").toDouble(-1),o.value("requestedValidBits").toDouble(-1),format);
        m_nativeExactCandidate=formatConfirmed && format=="integer" && o.value("exactLosslessInteger").isBool() && o.value("exactLosslessInteger").toBool();
        if(formatConfirmed)
          m_nativeStatus+=tr("; WASAPI: %1 Гц · %2 значащих / %3 бит").arg(ar).arg(av).arg(ab);
        else m_nativeStatus+=tr("; фактический формат WASAPI не подтверждён");
      }
      m_nativeStatus+=format=="float" ? tr("; Float32, Bit-perfect до ЦАП не измерен") : tr("; Bit-perfect до ЦАП не измерен");
      logNative(QStringLiteral("OUTPUT_STARTED ")+m_nativeStatus+QString("; requested valid bits=%1; driver_latency_ms=%2; ring_frames=%3; prefill_frames=%4")
        .arg(o.value("requestedValidBits").toInt()).arg(o.value("driverLatencyMs").toDouble(),0,'f',3)
        .arg(o.value("ringFrames").toInt()).arg(o.value("prefillFrames").toInt()));
      if(mode=="WASAPI Exclusive") logNative(QStringLiteral("OUTPUT_WASAPI ")+QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
      m_listeningActive=true;m_listeningPosition=m_nativePosition;m_listeningClock.restart();emit audioOutputsChanged();
      if(generation!=m_nativeGeneration)return;
      emit playingChanged();if(generation!=m_nativeGeneration)return;
      emit playbackStarted();
    }else if(event=="position"){
      const auto rawMs=o.value("ms").toDouble(-1);
      if(m_nativePhase!=NativePhase::Running || !NativeAudio::Protocol::position(rawMs,o.value("underrun").toDouble(-1),o.value("hostEvents").toDouble(-1))) {invalid();return;}
      const auto ms=qint64(rawMs);if(ms<m_nativePosition){invalid();return;}
      if(m_meterEnabled && o.value("meterValid").toBool() && o.value("meterMode").toInt(-1)==m_meterMode){
        const auto l=o.value("meterL").toDouble(-1), r=o.value("meterR").toDouble(-1);
        if(std::isfinite(l) && std::isfinite(r) && l>=0 && l<=1 && r>=0 && r<=1){m_meterLeft=float(l);m_meterRight=float(r);m_meterClock.start();}
      }
      if(ms>m_nativePosition)m_nativeWatchdog.start(10000);
      const auto missing=o.value("underrun").toDouble(), host=o.value("hostEvents").toDouble();
      const auto elapsed=o.value("elapsedMs").toDouble(-1), consumed=o.value("consumedFrames").toDouble(-1);
      if(wasapiExclusiveOutput() && NativeAudio::Protocol::counter(elapsed) && NativeAudio::Protocol::counter(consumed) && elapsed>=1000 && qint64(elapsed)/5000>m_nativeClockBucket){
        m_nativeClockBucket=qint64(elapsed)/5000;
        logNative(QString("OUTPUT_CLOCK elapsed_ms=%1 consumed_frames=%2 mean_frames_per_sec=%3").arg(elapsed,0,'f',0).arg(consumed,0,'f',0).arg(consumed*1000/elapsed,0,'f',2));
      }
      if((missing!=m_nativeLoggedMissing||host!=m_nativeLoggedHost) &&
          (m_nativeLastUnderrunLogMs<0||ms-m_nativeLastUnderrunLogMs>=1000)){
        logNative(QString("OUTPUT_UNDERRUN position_ms=%1 missing_frames=%2 host_events=%3").arg(ms).arg(missing,0,'f',0).arg(host,0,'f',0));
        m_nativeLastUnderrunLogMs=ms;m_nativeLoggedMissing=missing;m_nativeLoggedHost=host;
      }
      if(!m_nativeHadUnderrun&&(missing>0||host>0)){
        m_nativeHadUnderrun=true;m_nativeStatus+=tr("; пропуски буфера (Bit-perfect не подтверждён)");emit audioOutputsChanged();
        if(generation!=m_nativeGeneration)return;
      }
      if(!m_nativeProgressConfirmed && NativeAudio::Protocol::counter(consumed) && consumed>0){
        m_nativeProgressConfirmed=true;emit audioOutputsChanged();if(generation!=m_nativeGeneration)return;
      }
      if(m_listeningClock.isValid())m_listenedMs+=ListeningProgress::credit(m_listeningPosition,ms,m_listeningClock.elapsed(),m_listeningActive);
      m_nativePosition=ms;m_listeningPosition=ms;m_listeningClock.restart();emit positionChanged(ms);
    }else if(event=="done"){if(m_nativePhase!=NativePhase::Running){nativeFailure(tr("Некорректное завершение аудиодвижка"));return;}m_nativePhase=NativePhase::Draining;m_listeningActive=false;logNative("OUTPUT_DONE");emit audioOutputsChanged();}
    else if(event=="error"){
      const auto message=o.value("message").toString();if(message.isEmpty()){invalid();return;}
      QString display=tr("Прямой аудиовыход: %1").arg(message.left(950));
      if(wasapiExclusiveOutput() && (message.startsWith("WASAPI Exclusive ") || message.startsWith("Start ")))
        display += tr(". Проверьте монопольный доступ Windows (Настройки YaMusic → Устройство вывода звука), занятость устройства и поддержку формата.");
      nativeFailure(display);return;
    }
    else if(event=="warning_finished"||event=="warning_failed") {
      if(m_nativePhase!=NativePhase::Starting || m_nativeWarningPlayed || !m_nativeWarningForSource){invalid();return;}
      logNative(event);m_nativeWarningPlayed=true;if(event=="warning_failed")m_nativeStatus=tr("Не удалось воспроизвести предупреждение MP3 на выбранном устройстве");emit audioOutputsChanged();
    } else if(event=="underrun") {
      const auto frames=o.value("frames").toDouble(-1), host=o.value("hostEvents").toDouble(-1);
      if(m_nativePhase!=NativePhase::Running || !NativeAudio::Protocol::counter(frames) || !NativeAudio::Protocol::counter(host)){invalid();return;}
      if(frames>0 || host>0){m_nativeHadUnderrun=true;m_nativeStatus+=tr("; недоставленные кадры: %1, сбои драйвера: %2").arg(frames).arg(host);logNative(m_nativeStatus);emit audioOutputsChanged();}
    } else {invalid();return;}
    if(generation!=m_nativeGeneration||!NativeAudio::acceptsEvents(m_nativePhase))return;
  }
}
