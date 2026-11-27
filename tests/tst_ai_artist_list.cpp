#include "../src/Yandex/Catalog/AiArtistList.h"
#include <QTest>
class AiArtistListTest : public QObject {
  Q_OBJECT
private slots:
  void acceptsMixedIds() {
    QSet<QString> out;
    QVERIFY(AiArtistList::parse(R"({"artists":["123",456,"123"," 789 "]})", out));
    QCOMPARE(out.size(), 3);
    QVERIFY(out.contains("123")); QVERIFY(out.contains("456")); QVERIFY(out.contains("789"));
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
QTEST_APPLESS_MAIN(AiArtistListTest)
#include "tst_ai_artist_list.moc"
