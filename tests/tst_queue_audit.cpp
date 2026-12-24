#include "../src/Queue/QueueService.h"
#include <QtTest>
static Track track(const QString &id, const QString &title = {}) { Track t; t.id=id; t.title=title; return t; }
class QueueAudit : public QObject {
 Q_OBJECT
private slots:
 void restoresWaveSourceFromCurrentAndLegacySessions() {
  QueueService original;
  QVERIFY(original.replaceTracks({track("101"),track("102")}, 1, QStringLiteral("Моя волна"), "myWave"));
  auto saved = original.sessionState();
  QueueService restored;
  QVERIFY(restored.restoreSessionState(saved));
  QCOMPARE(restored.sourceType(), QString("myWave"));
  QCOMPARE(restored.currentTrack().id, QString("102"));
  QVERIFY(!restored.hasNext());

  saved.insert("sourceType", "restored");
  QVERIFY(restored.restoreSessionState(saved));
  QCOMPARE(restored.sourceType(), QString("myWave"));
  saved.insert("sourceTitle", "Station");
  QVERIFY(restored.restoreSessionState(saved));
  QCOMPARE(restored.sourceType(), QString("restored"));
 }
 void sessionPreservesShuffleDuplicatesAndMetadata() {
  QueueService original;
  Track local = track("local:test", "Local CUE");
  local.localPath = "F:/Music/disc.flac";
  local.localCuePath = "F:/Music/disc.cue";
  local.cueStartFrame = 750; local.cueEndFrame = 1500; local.durationMs = 10000;
  local.normalization = Playback::r128Info(-8, -0.5);
  local.artists.append({"10", "Исполнитель", "cover"});
  local.albums.append({"20", "Альбом", "album-cover", 2026, "album"});
  QVERIFY(original.replaceTracks({track("dup","first"), local, track("dup","second")}, 2, "Playlist", "playlist"));
  original.setShuffleEnabled(true);
  original.setRepeatMode(QueueService::RepeatAll);
  QueueService restored;
  const auto saved = original.sessionState();
  QVERIFY(restored.restoreSessionState(saved));
  QCOMPARE(restored.sessionState(), saved);
  QCOMPARE(restored.currentTrack().title, QString("second"));
  restored.setShuffleEnabled(false);
  QCOMPARE(restored.trackAt(0).title, QString("first"));
  QCOMPARE(restored.currentIndex(), 2);
  const auto result = restored.trackAt(1);
  QCOMPARE(result.localPath, local.localPath);
  QCOMPARE(result.localCuePath, local.localCuePath);
  QCOMPARE(result.cueStartFrame, 750);
  QCOMPARE(result.cueEndFrame, 1500);
  QCOMPARE(result.normalization.gain, local.normalization.gain);
  QCOMPARE(result.artists.first().name, local.artists.first().name);
  QCOMPARE(result.albums.first().title, local.albums.first().title);
 }
 void sessionRejectsCorruptionAtomically() {
  QueueService queue;
  QVERIFY(queue.replaceTracks({track("one"),track("two")}, 1, "Saved", "playlist"));
  const auto saved = queue.sessionState();
  auto bad = saved;
  bad.insert("order", QJsonArray{0,0});
  QVERIFY(!queue.restoreSessionState(bad));
  QCOMPARE(queue.sessionState(), saved);
  bad = saved; bad.insert("index", 99);
  QVERIFY(!queue.restoreSessionState(bad));
  QCOMPARE(queue.sessionState(), saved);
  bad = saved; bad.insert("tracks", QJsonArray{QJsonObject{},QJsonObject{}});
  QVERIFY(!queue.restoreSessionState(bad));
  QCOMPARE(queue.sessionState(), saved);
  QueueService empty;
  QVERIFY(queue.restoreSessionState(empty.sessionState()));
  QCOMPARE(queue.count(), 0);
  QCOMPARE(queue.currentIndex(), -1);
 }
 void shuffleAndAppend() {
  QueueService q; q.setShuffleEnabled(true);
  QList<Track> input{track("one"),track(""),track("same","first"),track("same","selected"),track("last")};
  for(int n=0;n<64;++n) {
   QVERIFY(q.replaceTracks(input,3,"Radio","myWave"));
   QCOMPARE(q.currentTrack().title,QString("selected")); QCOMPARE(q.currentIndex(),0); QCOMPARE(q.count(),4);
   QVERIFY(q.next()); auto before=q.tracks(); int index=q.currentIndex(); q.addTrack(track("new"));
   QCOMPARE(q.currentIndex(),index);
   for(int i=0;i<before.size();++i) { QCOMPARE(q.trackAt(i).id,before[i].id); QCOMPARE(q.trackAt(i).title,before[i].title); }
   QCOMPARE(q.trackAt(4).id,QString("new"));
  }
 }
 void duplicatesKeepOccurrence() {
  QueueService q;
  QVERIFY(q.replaceTracks({track("dup","first"),track("x"),track("dup","second")},2,"Album","album"));
  for(int n=0;n<64;++n) {
   q.setShuffleEnabled(true); QCOMPARE(q.currentTrack().title,QString("second"));
   q.setShuffleEnabled(false); QCOMPARE(q.currentIndex(),2);
  }
  q.setShuffleEnabled(true); q.removeTrack(0); q.setShuffleEnabled(false);
  QCOMPARE(q.count(),2); QCOMPARE(q.trackAt(0).title,QString("first"));
  QCOMPARE(q.trackAt(1).id,QString("x"));
 }
 void invalidAndRemoval() {
  QueueService q; QVERIFY(q.replaceTracks({track("a"),track("b"),track("c")},1,"Album","album"));
  QSignalSpy spy(&q,&QueueService::currentChanged);
  QVERIFY(!q.replaceTracks({track("")},0,"Bad","bad")); QCOMPARE(spy.count(),0); QCOMPARE(q.currentTrack().id,QString("b"));
  q.removeTrack(1); QCOMPARE(spy.count(),1); QCOMPARE(q.currentTrack().id,QString("c"));
  q.removeTrack(0); q.removeTrack(0); QCOMPARE(q.count(),0); QCOMPARE(q.currentIndex(),-1); QVERIFY(q.sourceTitle().isEmpty()); QVERIFY(q.sourceType().isEmpty());
 }
};
QTEST_GUILESS_MAIN(QueueAudit)
#include "tst_queue_audit.moc"
