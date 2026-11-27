#include "../src/Queue/QueueService.h"
#include <QtTest>
static Track track(const QString &id, const QString &title = {}) { Track t; t.id=id; t.title=title; return t; }
class QueueAudit : public QObject {
 Q_OBJECT
private slots:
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
