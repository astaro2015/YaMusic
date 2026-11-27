#include "../src/Player/PlayerService.h"
#include "../src/Core/PlaybackSettingsController.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QUrl>
#include <QStandardPaths>
#include <QVariantMap>
#include <QtTest>
class AudioOutputTest : public QObject {
 Q_OBJECT
private slots:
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
QTEST_MAIN(AudioOutputTest)
#include "tst_audio_output.moc"
