#include "../src/Yandex/Catalog/AiArtistList.h"
#include "../src/Yandex/Catalog/AiService.h"
#include "../src/Yandex/Catalog/AiTopPage.h"
#include "../src/Yandex/Catalog/AiTopCache.h"
#include "../src/Yandex/Personal/DislikeConfirmation.h"
#include <QTest>
#include <QSettings>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QSignalSpy>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QUuid>
#include <cstring>

namespace {
class TopReply : public QNetworkReply {
public:
  TopReply(const QNetworkRequest &request, int status, QObject *parent)
      : QNetworkReply(parent) {
    setRequest(request);
    setUrl(request.url());
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
    if (status == 0) setError(QNetworkReply::OperationCanceledError, QStringLiteral("transfer timed out"));
    if (status == 503) setRawHeader("Retry-After", "5");
    if (status == 200)
      m_body = QStringLiteral("<title>Fixture - ИИ Музыка TOP</title><h1>Fixture</h1>").toUtf8();
    open(QIODevice::ReadOnly);
    QTimer::singleShot(0, this, [this] {
      if (isFinished()) return;
      setFinished(true);
      emit readyRead();
      emit finished();
    });
  }

  void abort() override {
    if (isFinished()) return;
    setError(QNetworkReply::OperationCanceledError, QStringLiteral("cancelled"));
    setFinished(true);
    emit finished();
  }

  qint64 bytesAvailable() const override {
    return m_body.size() - m_read + QNetworkReply::bytesAvailable();
  }

protected:
  qint64 readData(char *data, qint64 maxLength) override {
    const auto size = qMin(maxLength, m_body.size() - m_read);
    if (!size) return -1;
    std::memcpy(data, m_body.constData() + m_read, size_t(size));
    m_read += size;
    return size;
  }

private:
  QByteArray m_body;
  qint64 m_read = 0;
};

class TopNetwork : public QNetworkAccessManager {
public:
  QList<int> statuses;
  int requests = 0;

protected:
  QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
    ++requests;
    return new TopReply(request, statuses.isEmpty() ? 404 : statuses.takeFirst(), this);
  }
};
}

class AiArtistListTest : public QObject {
  Q_OBJECT
private slots:
  void topRedirectsKeepArtistIdentity() {
    using R = AiTopPage::Redirect;
    const QUrl original("https://iimuzyka.top/971145");
    QCOMPARE(AiTopPage::redirectTarget(original.resolved(QUrl("/971145/")), "971145"), R::Artist);
    QCOMPARE(AiTopPage::redirectTarget(original.resolved(QUrl("/")), "971145"), R::Home);
    for (const auto &url : {"https://iimuzyka.top/7598038", "http://iimuzyka.top/971145",
                            "https://example.com/971145", "https://iimuzyka.top:444/971145",
                            "https://user@iimuzyka.top/971145", "https://iimuzyka.top/971145?q=1",
                            "https://iimuzyka.top/971145#other"}) {
      QCOMPARE(AiTopPage::redirectTarget(QUrl(url), "971145"), R::Rejected);
    }
  }
  void aiTopPageRequiresMatchingTitleAndHeading() {
    const auto html=QStringLiteral("<title>PHURS - ИИ Музыка TOP</title><h1>PHURS</h1>").toUtf8();
    QVERIFY(AiTopPage::matches(html,QStringLiteral("PHURS")));
    QVERIFY(!AiTopPage::matches(html,QStringLiteral("Other")));
    QVERIFY(!AiTopPage::matches(html+"<h1>PHURS</h1>",QStringLiteral("PHURS")));
    QVERIFY(!AiTopPage::matches("<h1>PHURS</h1>",QStringLiteral("PHURS")));
    QVERIFY(!AiTopPage::matches(QByteArray(AiTopPage::maxBytes+1,'x'),QStringLiteral("PHURS")));
  }
  void aiTopPageMaddoxChainWithInlineHeading() {
    using R=AiTopPage::Result;
    const auto card=QStringLiteral("<title>Maddox Chain - ИИ Музыка TOP</title><h1><span class='artist'>Maddox</span> <strong>Chain</strong></h1><p>Graveyard Whiskey Burn</p>").toUtf8();
    const auto name=QStringLiteral("Maddox Chain");
    QVERIFY(AiTopPage::inspect(card,name)==R::Matched);
    QVERIFY(AiTopPage::inspect(card,QStringLiteral("Other"))==R::NameMismatch);
    QVERIFY(AiTopPage::inspect(card+"<h1>Maddox Chain</h1>",name)==R::Ambiguous);
    QVERIFY(AiTopPage::inspect(QByteArray("<p>Maddox Chain</p>"),name)==R::MissingTitle);
    auto noHeading=card; noHeading.replace("<h1>","<h2>");
    QVERIFY(AiTopPage::inspect(noHeading,name)==R::MissingHeading);
    auto unsupported=card; unsupported.replace("<strong>","<a>");
    QVERIFY(AiTopPage::inspect(unsupported,name)==R::UnsupportedMarkup);
    auto wrongTitle=card; wrongTitle.replace("<title>Maddox Chain", "<title>Other");
    QVERIFY(AiTopPage::inspect(wrongTitle,name)==R::TitleMismatch);
  }
  void topCacheRoundTripAndBounds() {
    using namespace AiTopCache;
    const qint64 now=1800000000000LL;
    Entries entries;
    entries.insert("26105827",Entry{QStringLiteral("Maddox Chain"),now-1000});
    entries.insert("2",Entry{QStringLiteral("Устарел"),now-ttlMs});
    entries.insert("3",Entry{QStringLiteral("Будущее"),now+1000});
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path=dir.filePath("ai_top_matches_v1.json");
    QVERIFY(save(path,entries,now));
    Entries restored;
    QVERIFY(load(path,now,restored));
    QCOMPARE(restored.size(),1);
    QCOMPARE(restored.value("26105827").name,QStringLiteral("Maddox Chain"));
    QCOMPARE(restored.value("26105827").checkedAt,now-1000);
    QVERIFY(load(path,now+ttlMs,restored));
    QVERIFY(restored.isEmpty());
    QVERIFY(load(path,now,restored));
    QVERIFY(!decode("{broken",now,restored));
    QVERIFY(!decode(R"({"schema":2,"matches":[]})",now,restored));
    QVERIFY(!decode(R"({"schema":1,"matches":[{"id":"local:1","name":"Bad","checkedAt":1800000000000}]})",now,restored));
    QVERIFY(!decode(R"({"schema":1,"matches":[{"id":"1","name":"A","checkedAt":1800000000000},{"id":"1","name":"B","checkedAt":1800000000000}]})",now,restored));
    QVERIFY(!decode(QByteArray(maxBytes+1,'x'),now,restored));
    QCOMPARE(restored.size(),1); // malformed input does not replace last good state
    Entries excessive;
    for(int i=1;i<=maxEntries+1;++i)excessive.insert(QString::number(i),Entry{"A",now});
    QVERIFY(!save(path,excessive,now));
    QVERIFY(load(path,now,restored));
    QCOMPARE(restored.size(),1);
    QVERIFY(save(path,{},now));
    QVERIFY(load(path,now,restored));
    QVERIFY(restored.isEmpty());
  }
  void topCacheRetryAfter() {
    const auto now=QDateTime::fromString("2026-11-30T12:00:00Z",Qt::ISODate);
    QCOMPARE(AiTopCache::retryAfterSeconds("",now),qint64(60));
    QCOMPARE(AiTopCache::retryAfterSeconds("not a delay",now),qint64(60));
    QCOMPARE(AiTopCache::retryAfterSeconds("0",now),qint64(5));
    QCOMPARE(AiTopCache::retryAfterSeconds("120",now),qint64(120));
    QCOMPARE(AiTopCache::retryAfterSeconds("-1",now),qint64(5));
    QCOMPARE(AiTopCache::retryAfterSeconds("5",now),qint64(5));
    QCOMPARE(AiTopCache::retryAfterSeconds("86400",now),qint64(86400));
    QCOMPARE(AiTopCache::retryAfterSeconds("86401",now),qint64(86400));
    QCOMPARE(AiTopCache::retryAfterSeconds("9223372036854775807",now),qint64(86400));
    QCOMPARE(AiTopCache::retryAfterSeconds("-9223372036854775808",now),qint64(5));
    QCOMPARE(AiTopCache::retryAfterSeconds("999999",now),qint64(86400));
    QCOMPARE(AiTopCache::retryAfterSeconds("Mon, 30 Nov 2026 12:02:00 GMT",now),qint64(120));
  }
  void topCurrentLookupRetriesAfterThrottle_data() {
    QTest::addColumn<bool>("prefetched");
    QTest::addColumn<int>("failure");
    QTest::addColumn<int>("response");
    QTest::newRow("current-recovers") << false << 503 << 200;
    QTest::newRow("prefetch-failure-current-recovers") << true << 503 << 200;
    QTest::newRow("timeout-current-recovers") << false << 0 << 200;
    QTest::newRow("two-failures-stop") << false << 503 << 503;
  }

  void topCurrentLookupRetriesAfterThrottle() {
    QFETCH(bool, prefetched);
    QFETCH(int, failure);
    QFETCH(int, response);
    QTemporaryDir settings;
    QVERIFY(settings.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("YaMusicAiTest"));
    QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    TopNetwork network;
    network.statuses = {failure, response};
    AiService service(nullptr, &network);
    service.setTopAutoEnabled(true);
    using Check = AiService::TopCheck;
    const auto id = QStringLiteral("3811475");
    const auto name = QStringLiteral("Fixture");
    QCOMPARE(service.checkTopArtist(id, name, prefetched ? Check::Prefetch : Check::Current), prefetched);
    QTRY_VERIFY(service.topStatus(id, name).contains(QStringLiteral("HTTP %1").arg(failure)));
    QCOMPARE(network.requests, 1);
    QVERIFY(!service.checkTopArtist(id, name, Check::Current));
    QCOMPARE(network.requests, 1);
    QTRY_VERIFY_WITH_TIMEOUT((service.checkTopArtist(id, name, Check::Current), network.requests == 2), 7500);
    QTRY_VERIFY(!service.topStatus(id, name).contains(QStringLiteral("проверка карточки")));
    QCOMPARE(service.topMatched(id, name), response == 200);
    QVERIFY(service.checkTopArtist(id, name, Check::Current));
    QCOMPARE(network.requests, 2);
    service.clearTopCache();
    QStandardPaths::setTestModeEnabled(false);
  }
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
