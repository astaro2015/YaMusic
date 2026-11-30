#include "../src/Player/PlayerService.h"
#include "../src/Core/PlaybackSettingsController.h"
#include "../src/Core/AudioQualityController.h"
#include "../src/Core/ThemeController.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QUrl>
#include <QStandardPaths>
#include <QVariantMap>
#include <QtTest>
#include <QGuiApplication>
#include <QThread>
#include <cstdio>
#include <cstring>
class AudioOutputTest : public QObject {
 Q_OBJECT
 void launchFakeEndpoint(PlayerService &player,const QString &mode){
  player.m_preferredOutputId="native:13:fake:1:1";
  player.m_nativeOutputs={QVariantMap{{"id",player.m_preferredOutputId},{"title","Fake device"},{"endpointId","fake-exact-id"}}};
  player.m_volumeEndpoint=player.m_volumeProcessEndpoint="fake-exact-id";
  player.m_endpointVolumeBusy=true;
  player.m_endpointVolumeDeadline.start(5000);
  player.m_endpointVolumeProcess.start(QCoreApplication::applicationFilePath(),{"--fake-endpoint-volume",mode});
 }
private slots:
 void meterSubscriptionDetachesOnNativeAndDisable(){
  PlayerService player(nullptr,false);
  QVERIFY(!player.m_player.audioBufferOutput());
  player.setMeterEnabled(true); QVERIFY(player.m_player.audioBufferOutput()); QVERIFY(player.m_secondPlayer.audioBufferOutput());
  player.setPreferredOutputId("native:13:fake:1:1");
  QVERIFY(!player.m_player.audioBufferOutput()); QVERIFY(!player.m_secondPlayer.audioBufferOutput());
  player.setPreferredOutputId({}); QVERIFY(player.m_player.audioBufferOutput());
  player.setMeterEnabled(false); QVERIFY(!player.m_player.audioBufferOutput()); QVERIFY(!player.m_secondPlayer.audioBufferOutput());
  QVERIFY(player.meterLevels().isEmpty());
 }
 void warningCancellationBeforeNativeLaunch(){
  using Phase=NativeAudio::Phase;
  PlayerService player(nullptr,false);
  for(const auto phase:{Phase::Idle,Phase::Staging,Phase::PausedStaging,Phase::Paused,Phase::LaunchPending}){
    player.m_nativePhase=phase; player.m_nativeWarningPending=true; player.m_nativeWarningForSource=true;
    player.clearUnlaunchedNativeWarning();
    QVERIFY(!player.m_nativeWarningPending); QVERIFY(!player.m_nativeWarningForSource);
  }
  for(const auto phase:{Phase::Starting,Phase::Running,Phase::Draining}){
    player.m_nativePhase=phase; player.m_nativeWarningPending=true; player.m_nativeWarningForSource=true;
    player.clearUnlaunchedNativeWarning();
    QVERIFY(!player.m_nativeWarningPending); QVERIFY(player.m_nativeWarningForSource); QVERIFY(player.m_nativeWarningSkipFuture);
  }
  player.m_nativePhase=Phase::Idle;
  player.setNativeWarningPending(); QVERIFY(!player.m_nativeWarningSkipFuture);
 }
 void meterVoicesResetOnDisableAndModeChange(){
  PlayerService player(nullptr,false);
  player.setMeterEnabled(true);
  for(auto &voice:player.m_sharedMeters){voice.clock.start(); voice.level={.5f,.5f};}
  player.setMeterMode(1);
  for(const auto &voice:player.m_sharedMeters){QVERIFY(!voice.fresh()); QCOMPARE(voice.level.left,0.f);}
  for(auto &voice:player.m_sharedMeters)voice.clock.start();
  player.setMeterEnabled(false);
  for(const auto &voice:player.m_sharedMeters)QVERIFY(!voice.fresh());
 }
 void isolatedEndpointCoalescingAndRouteChange(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  QSettings().setValue("playback/sharedVolume",0.375f);
  PlayerService player(nullptr,false,true); launchFakeEndpoint(player,"normal");
  QTRY_VERIFY(player.hardwareVolumeAvailable()); QCOMPARE(player.volume(),0.4f);
  player.setVolume(0.1f); player.setVolume(0.2f); player.setVolume(0.3f);
  QVERIFY(player.m_pendingEndpointVolume.has_value()); QCOMPARE(*player.m_pendingEndpointVolume,0.3f);
  QTRY_COMPARE(player.volume(),0.3f); QVERIFY(!player.m_pendingEndpointVolume); QVERIFY(!player.m_inFlightEndpointVolume);
  QTRY_VERIFY(player.hardwareMuted()); // fake external mute, no SetMute or pause
  player.setVolume(0.7f); QTRY_VERIFY(player.m_inFlightEndpointVolume.has_value());
  player.setPreferredOutputId({}); QTRY_VERIFY(player.m_endpointVolumeProcess.state()==QProcess::NotRunning);
  QVERIFY(!player.hardwareVolumeAvailable()); QVERIFY(!player.hardwareMuted()); QCOMPARE(player.volume(),0.375f);
 }
 void isolatedEndpointInvalidAndTimeout(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  { PlayerService player(nullptr,false); launchFakeEndpoint(player,"malformed");
    QTRY_VERIFY(player.m_endpointVolumeFailed); QTRY_VERIFY(player.m_endpointVolumeProcess.state()==QProcess::NotRunning);
    QVERIFY(!player.hardwareVolumeAvailable()); }
  { PlayerService player(nullptr,false); launchFakeEndpoint(player,"stall");
    QTRY_VERIFY(player.hardwareVolumeAvailable()); player.setVolume(0.2f); QTRY_VERIFY(player.m_inFlightEndpointVolume.has_value());
    player.m_endpointVolumeDeadline.start(100);
    QTRY_VERIFY(player.m_endpointVolumeFailed); QTRY_VERIFY(player.m_endpointVolumeProcess.state()==QProcess::NotRunning);
    QVERIFY(!player.hardwareVolumeAvailable()); QVERIFY(!player.m_pendingEndpointVolume); QVERIFY(!player.m_inFlightEndpointVolume); }
 }

 void miniThemePersistsIndependently(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  { ThemeController theme; QCOMPARE(theme.miniTheme(),0); QVERIFY(!theme.darkTheme());
    QSignalSpy changed(&theme,&ThemeController::miniThemeChanged);
    theme.setMiniTheme(3); theme.setDarkTheme(true); QCOMPARE(theme.miniTheme(),3);
    theme.setMiniTheme(-1); theme.setMiniTheme(7); theme.setMiniTheme(3); QCOMPARE(changed.count(),1);
    QSettings().sync(); }
  { ThemeController restored; QCOMPARE(restored.miniTheme(),3); QVERIFY(restored.darkTheme());
    restored.setDarkTheme(false); QCOMPARE(restored.miniTheme(),3); }
  QSettings().setValue("theme/mini",42); ThemeController invalid; QCOMPARE(invalid.miniTheme(),0);
 }
 void miniThemeMigrationAndAllStyles(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest");
  for(int old=0;old<=4;++old){
    QSettings settings; settings.clear(); settings.setValue("theme/mini",old); settings.sync();
    ThemeController migrated; QCOMPARE(migrated.miniTheme(),old==4?3:old);
    QCOMPARE(settings.value("theme/miniStyleVersion").toInt(),1);
  }
  for(int style=0;style<=6;++style){
    { ThemeController theme; theme.setMiniTheme(style); theme.setDarkTheme(true); QSettings().sync(); }
    ThemeController restored; QCOMPARE(restored.miniTheme(),style); QVERIFY(restored.darkTheme());
  }
 }
 void miniMeterModePersistsIndependently(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  { ThemeController theme; QCOMPARE(theme.miniMeterMode(),0);
    QSignalSpy changed(&theme,&ThemeController::miniMeterModeChanged);
    theme.setMiniTheme(4); theme.setMiniMeterMode(2); theme.setMiniMeterMode(2); theme.setMiniMeterMode(-1); theme.setMiniMeterMode(3);
    QCOMPARE(changed.count(),1); QCOMPARE(theme.miniMeterMode(),2); QSettings().sync(); }
  { ThemeController restored; QCOMPARE(restored.miniMeterMode(),2); restored.setMiniTheme(0); QCOMPARE(restored.miniMeterMode(),2); }
  QSettings().setValue("theme/miniMeterMode",99); ThemeController invalid; QCOMPARE(invalid.miniMeterMode(),0);
 }
 void preferencesPersistWithoutNativeDiscovery(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  {
   PlayerService player(nullptr,false,true); QCOMPARE(player.volume(),1.0f);
   player.setVolume(0.375f); player.setPreferredOutputId("native:13:test:1:1"); QCOMPARE(player.volume(),1.0f);
   player.setPreferredOutputId({}); QCOMPARE(player.volume(),0.375f);
   AudioQualityController quality; QVERIFY(quality.mp3WarningEnabled()); QVERIFY(!quality.mp3FallbackEnabled());
   quality.setMp3WarningEnabled(false); quality.setMp3FallbackEnabled(true);
   QSettings().sync();
  }
  {
   PlayerService player(nullptr,false,true); QCOMPARE(player.volume(),0.375f);
   AudioQualityController quality; QVERIFY(!quality.mp3WarningEnabled()); QVERIFY(quality.mp3FallbackEnabled());
   player.setVolume(0.0f); QSettings().sync();
  }
  PlayerService silent(nullptr,false,true); QCOMPARE(silent.volume(),0.0f);
 }
 void nativeRoutePolicy(){
  PlayerService player(nullptr,false); player.setCrossfadeMs(6000);player.setNormalizationEnabled(true);
  QSignalSpy route(&player,&PlayerService::outputModeChanging);
  player.setPreferredOutputId("native:unavailable-test");
  QVERIFY(player.nativeOutput());QCOMPARE(player.selectedOutputId(),QString("native:unavailable-test"));
  QCOMPARE(player.crossfadeMs(),0);QCOMPARE(player.normalizationState(),int(PlayerService::NormOff));
  QSignalSpy error(&player,&PlayerService::errorOccurred);
  player.setVolume(0.5f);player.playUrl("file:///nonexistent.wav");QCOMPARE(error.count(),1);
  QVERIFY(!player.isPlaying());
  player.setPreferredOutputId({});QVERIFY(!player.nativeOutput());QCOMPARE(player.crossfadeMs(),6000);QCOMPARE(route.count(),2);
 }
 void exclusiveHelpRoute(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  QSettings().setValue("playback/audioOutputId", "native:13:abcd:1:1");
  PlayerService player(nullptr,false); PlaybackSettingsController controller(&player);
  QVERIFY(controller.wasapiExclusiveOutput()); // restored without discovery
  QCOMPARE(controller.exclusivePcm(),0); QCOMPARE(controller.exclusiveLatency(),0); QVERIFY(controller.exclusivePolling());
  controller.setExclusiveOptions(true,2432,100);
  QCOMPARE(controller.exclusivePcm(),2432); QCOMPARE(controller.exclusiveLatency(),100); QVERIFY(controller.exclusivePolling());
  controller.setExclusiveOptions(false,12,100); QCOMPARE(controller.exclusivePcm(),2432);
  PlayerService another(nullptr,false); PlaybackSettingsController restored(&another);
  QCOMPARE(restored.exclusivePcm(),2432); QCOMPARE(restored.exclusiveLatency(),100); QVERIFY(restored.exclusivePolling());

  player.setPreferredOutputId("native:13:other:1:1");
  QVERIFY(controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),0); QCOMPARE(controller.exclusiveLatency(),0);
  controller.setExclusiveOptions(false,16,50);
  player.setPreferredOutputId("native:13:abcd:1:1");
  QVERIFY(controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),2432); QCOMPARE(controller.exclusiveLatency(),100);
  player.setPreferredOutputId("native:13:other:1:1");
  QVERIFY(!controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),16); QCOMPARE(controller.exclusiveLatency(),50);
  player.setPreferredOutputId("native:13:abcd:1:1");
  QSignalSpy changed(&controller,&PlaybackSettingsController::audioOutputsChanged);
  player.setPreferredOutputId("native:3:abcd:1:1"); QVERIFY(!controller.wasapiExclusiveOutput());
  player.setPreferredOutputId("native:130:abcd:1:1"); QVERIFY(!controller.wasapiExclusiveOutput());
  player.setPreferredOutputId({}); QVERIFY(!controller.wasapiExclusiveOutput());
  QVERIFY(changed.count()>=3);
  player.setPreferredOutputId("native:13:abcd:1:1"); QVERIFY(controller.wasapiExclusiveOutput());
 }
 void exclusiveLegacyMigration(){
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  QSettings().setValue("playback/audioOutputId", "native:13:legacy:1:1");
  QSettings().setValue("playback/exclusivePolling",false);
  QSettings().setValue("playback/exclusivePcm",24);
  QSettings().setValue("playback/exclusiveLatency",50);
  PlayerService player(nullptr,false); PlaybackSettingsController controller(&player);
  QVERIFY(!controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),24); QCOMPARE(controller.exclusiveLatency(),50);
  player.setPreferredOutputId("native:13:new:1:1");
  QVERIFY(controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),0);
  player.setPreferredOutputId("native:13:legacy:1:1");
  QVERIFY(!controller.exclusivePolling()); QCOMPARE(controller.exclusivePcm(),24);
  PlayerService second(nullptr,false); PlaybackSettingsController restored(&second);
  QVERIFY(!restored.exclusivePolling()); QCOMPARE(restored.exclusiveLatency(),50);
 }
 void nativeStagingPause(){
  QStandardPaths::setTestModeEnabled(true);
  PlayerService player(nullptr,false);player.setPreferredOutputId("native:unavailable-test");
  QSignalSpy paused(&player,&PlayerService::playbackPaused);
  QSignalSpy errors(&player,&PlayerService::errorOccurred);
  player.playNativeBytes(QByteArray(1024*1024,'x'));
  player.setVolume(0.5f); // synchronous pause while the staging job is outstanding
  QCOMPARE(paused.count(),1);
  QTRY_VERIFY_WITH_TIMEOUT(!player.currentUrl().isEmpty(),5000);
  const auto path=QUrl(player.currentUrl()).toLocalFile();
  QVERIFY(QFileInfo::exists(path));QVERIFY(!player.isPlaying());QCOMPARE(errors.count(),0);
  player.stop();QVERIFY(!QFileInfo::exists(path));QVERIFY(player.currentUrl().isEmpty());
 }
 void nativeStagingStop(){
  QStandardPaths::setTestModeEnabled(true);
  PlayerService player(nullptr,false);player.setPreferredOutputId("native:unavailable-test");
  player.playNativeBytes(QByteArray(1024*1024,'x'));
  player.setMuted(true);player.stop();QTest::qWait(250);
  QVERIFY(player.currentUrl().isEmpty());QVERIFY(!player.isPlaying());
 }
 void nativeStagingRouteChange(){
  QStandardPaths::setTestModeEnabled(true);
  PlayerService player(nullptr,false);player.setPreferredOutputId("native:unavailable-test");
  player.playNativeBytes(QByteArray(1024*1024,'x'));
  player.setPreferredOutputId({});QTest::qWait(250);
  QVERIFY(player.currentUrl().isEmpty());QVERIFY(!player.nativeOutput());
 }
 void deviceSelection() {
  QTemporaryDir directory; QVERIFY(directory.isValid());
  QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
  QCoreApplication::setOrganizationName("YaMusicAudioOutputTest"); QCoreApplication::setApplicationName("AudioOutputTest"); QSettings().clear();
  PlayerService player(nullptr,false); PlaybackSettingsController controller(&player);
  auto choices=controller.audioOutputs(); QVERIFY(!choices.isEmpty()); QVERIFY(choices.first().toMap().value("id").toString().isEmpty());
  QSignalSpy spy(&controller,&PlaybackSettingsController::audioOutputsChanged); controller.refreshAudioOutputs(); QVERIFY(spy.count()>=1);
  QString missing="invalid-device-id"; controller.selectAudioOutput(missing); QVERIFY(player.preferredOutputId().isEmpty());
  player.setPreferredOutputId(missing); QCOMPARE(player.preferredOutputId(),missing); QVERIFY(controller.selectedOutputId().isEmpty());
  QVERIFY(player.effectiveAudioDevice()==QMediaDevices::defaultAudioOutput()); controller.selectAudioOutput(QString()); QVERIFY(player.preferredOutputId().isEmpty());
  const auto devices=QMediaDevices::audioOutputs();
  if(!devices.isEmpty() && !devices.first().id().isEmpty()) {
   QString id=QString::fromLatin1(devices.first().id().toHex()); controller.selectAudioOutput(id); QCOMPARE(controller.selectedOutputId(),id);
   QVERIFY(player.effectiveAudioDevice()==devices.first()); QCOMPARE(QSettings().value("playback/audioOutputId").toString(),id);
   PlayerService second(nullptr,false); PlaybackSettingsController restored(&second); QCOMPARE(restored.selectedOutputId(),id);
  }
 }
};
// Exercise the actual QProcess consumer without opening hardware or using real settings.
static int fakeEndpointVolume(const char *mode){
  if(std::strcmp(mode,"malformed")==0){std::puts("{\"event\":\"endpoint-volume\",\"supported\":true,\"volume\":2}");std::fflush(stdout);return 0;}
  double volume=0.4;bool muted=false;
  auto reply=[&]{std::printf("{\"event\":\"endpoint-volume\",\"supported\":true,\"volume\":%.9g,\"muted\":%s}\n",volume,muted?"true":"false");std::fflush(stdout);};
  reply();char line[128];
  while(std::fgets(line,sizeof line,stdin)){
    if(std::strncmp(line,"read",4)==0){muted=true;reply();continue;}
    if(std::strncmp(line,"set ",4)!=0)return 1;
    if(std::strcmp(mode,"stall")==0)QThread::msleep(10000);else QThread::msleep(200);
    bool ok=false;volume=QByteArray(line+4).trimmed().toDouble(&ok);if(!ok)return 1;reply();
  }
  return 0;
}
int main(int argc,char **argv){
  if(argc==3 && std::strcmp(argv[1],"--fake-endpoint-volume")==0)return fakeEndpointVolume(argv[2]);
  QGuiApplication app(argc,argv);AudioOutputTest test;return QTest::qExec(&test,argc,argv);
}
#include "tst_audio_output.moc"
