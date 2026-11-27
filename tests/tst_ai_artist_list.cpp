#include "../src/Yandex/Catalog/AiArtistList.h"
#include "../src/Yandex/Catalog/AiService.h"
#include "../src/Yandex/Personal/DislikeConfirmation.h"
#include <QTest>
#include <QSettings>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QSignalSpy>
class AiArtistListTest : public QObject {
  Q_OBJECT
private slots:
  void manualListsAreIndependentAndPersistent() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QCoreApplication::setOrganizationName(QStringLiteral("YaMusicAiTest"));
    QCoreApplication::setApplicationName(QStringLiteral("ManualLists"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, dir.path());
    {
      AiService service;
      QSignalSpy changes(&service, &AiService::listChanged);
      QVERIFY(service.setManualEntry("123", true, true));
      QVERIFY(service.setManualEntry("456", false, true));
      QCOMPARE(service.artistMatch("123"), 2);
      QCOMPARE(service.trackMatch("123"), 0);
      QCOMPARE(service.trackMatch("456"), 2);
      QVERIFY(!service.setManualEntry("local:456", false, true));
      QVERIFY(!service.setManualEntry("456", false, true));
      QCOMPARE(changes.size(), 2);
      service.setManualArtists(QStringLiteral("123, bad"));
      QCOMPARE(service.manualArtists(), QStringLiteral("123"));
      QVERIFY(service.status().contains(QStringLiteral("Некорректный список")));
      QCOMPARE(changes.size(), 2);
      service.setManualArtists(QStringLiteral("123"));
      QVERIFY(!service.status().contains(QStringLiteral("Некорректный список")));
      QSettings().sync();
    }
    {
      AiService service;
      QCOMPARE(service.artistMatch("123"), 2);
      QCOMPARE(service.trackMatch("456"), 2);
      QVERIFY(service.setManualEntry("456", false, false));
      QCOMPARE(service.trackMatch("456"), 0);
      QCOMPARE(service.artistMatch("123"), 2);
    }
  }
  void manualParserKeepsLastGoodOnInvalidInput() {
    QSet<QString> entries{QStringLiteral("42")};
    QVERIFY(AiArtistList::parseManual(QStringLiteral("1, 2; 3\n2"), entries));
    QCOMPARE(entries.size(), 3);
    QVERIFY(!AiArtistList::parseManual(QStringLiteral("9, local:1"), entries));
    QVERIFY(!AiArtistList::parseManual(QStringLiteral("123456789012345678901"), entries));
    QVERIFY(!AiArtistList::parseManual(QString(AiArtistList::maxManualChars + 1, QLatin1Char('1')), entries));
    QCOMPARE(entries, QSet<QString>({"1", "2", "3"}));
    QVERIFY(AiArtistList::parseManual(QString(), entries));
    QVERIFY(entries.isEmpty());
    QVERIFY(!AiArtistList::validId(QStringLiteral("123\n")));
  }
  void dislikeAckRejectsAmbiguousAndNegativeReplies() {
    using DislikeConfirmation::accepted;
    QVERIFY(accepted(R"({"result":{"revision":17}})"));
    QVERIFY(accepted(R"({"result":true})"));
    QVERIFY(accepted(R"({"result":"ok"})"));
    QVERIFY(!accepted(R"({"result":{"success":false}})"));
    QVERIFY(!accepted(R"({"result":{"revision":17,"success":false}})"));
    QVERIFY(!accepted(R"({"result":{"revision":-1}})"));
    QVERIFY(!accepted(R"({"result":{"revision":1.5}})"));
    QVERIFY(!accepted(R"({"result":{"unknown":true}})"));
    QVERIFY(!accepted(R"({"result":{"revision":17,"error":"denied"}})"));
    QVERIFY(!accepted(R"({"result":true,"error":{}})"));
    QVERIFY(!accepted(R"({"result":false})"));
    QVERIFY(!accepted("{}"));
  }
  void acceptsMixedIds() {
    QSet<QString> out;
    QVERIFY(AiArtistList::parse(R"({"artists":["123",456,"123"," 789 "]})", out));
    QCOMPARE(out.size(), 3);
    QVERIFY(out.contains("123")); QVERIFY(out.contains("456")); QVERIFY(out.contains("789"));
  }
  void optionalTracksAreAtomic() {
    QSet<QString> artists, tracks;
    bool hasTracks = false;
    QVERIFY(AiArtistList::parse(R"({"artists":[123],"tracks":["456",789]})", artists, &tracks, &hasTracks));
    QVERIFY(hasTracks);
    QVERIFY(tracks.contains("456")); QVERIFY(tracks.contains("789"));
    QVERIFY(!AiArtistList::parse(R"({"artists":[987],"tracks":[null]})", artists, &tracks, &hasTracks));
    QVERIFY(hasTracks);
    QVERIFY(artists.contains("123")); QCOMPARE(tracks.size(), 2);
    QVERIFY(AiArtistList::parse(R"({"artists":[123]})", artists, &tracks, &hasTracks));
    QVERIFY(!hasTracks);
    QVERIFY(tracks.isEmpty());
    QVERIFY(AiArtistList::parse(R"({"artists":[123],"tracks":[]})", artists, &tracks, &hasTracks));
    QVERIFY(hasTracks);
    QVERIFY(tracks.isEmpty());
  }
  void rejectsBadUpdates() {
    QSet<QString> out{QStringLiteral("42")};
    QVERIFY(!AiArtistList::parse("broken", out));
    QVERIFY(!AiArtistList::parse(R"({"artists":[]})", out));
    QVERIFY(!AiArtistList::parse(R"({"artists":[null,"bad",0,-1]})", out));
    QVERIFY(!AiArtistList::parse(R"({"artists":["123",null]})", out));
    QCOMPARE(out.size(), 1); QVERIFY(out.contains("42"));
  }
};
QTEST_GUILESS_MAIN(AiArtistListTest)
#include "tst_ai_artist_list.moc"
