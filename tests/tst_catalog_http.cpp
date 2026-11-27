#include "../src/Yandex/YandexClient.h"
#include "../src/Yandex/BoundedReply.h"
#include "../src/Yandex/MemoryCache.h"
#include "../src/Yandex/Catalog/SearchParser.h"
#include "../src/Yandex/Personal/PodcastCatalogParser.h"
#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QVariant>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>
#include <QTimer>
#include <QPointer>
#include <QJsonDocument>

namespace {
// No production endpoint or credentials are changed. Only this test subclass
// routes GETs to a real loopback server and uses the production reply handlers.
class LocalClient : public YandexClient {
public:
  explicit LocalClient(quint16 port) : port(port) {
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
  }
  QNetworkReply *get(const QString &path) override {
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port) + path));
    req.setTransferTimeout(3000);
    return manager.get(req);
  }
private:
  quint16 port;
  QNetworkAccessManager manager;
};
// Deliver finished synchronously while timer events remain queued.
class ManualReply final : public QNetworkReply {
public:
  ManualReply() {
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute,200);
  }
  void abort() override {
    if (isFinished()) return;
    setError(QNetworkReply::OperationCanceledError,QStringLiteral("cancelled"));
    complete();
  }
  void complete() { setFinished(true); emit finished(); }
protected:
  qint64 readData(char *,qint64) override { return -1; }
};
class Fixture : public QObject {
public:
  Fixture() {
    connect(&server, &QTcpServer::newConnection, this, [this]() {
      while (server.hasPendingConnections()) {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        auto receive = [this, socket]() {
          auto request = socket->property("request").toByteArray() + socket->readAll();
          socket->setProperty("request", request);
          if (!request.contains("\r\n\r\n") || socket->property("handled").toBool()) return;
          socket->setProperty("handled", true);
          ++requests;
          const auto parts = request.split(' ');
          if (parts.size() < 2) { socket->disconnectFromHost(); return; }
          const QUrl url = QUrl::fromEncoded(parts.at(1));
          const QUrlQuery query(url);
          const bool suggest = url.path().endsWith("/suggest");
          const QString text = query.queryItemValue(suggest ? "part" : "text");
          if (text == "trickle") {
            socket->write("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n1\r\na\r\n");
            auto *timer = new QTimer(socket);
            connect(timer, &QTimer::timeout, socket, [socket]() { socket->write("1\r\nb\r\n"); });
            timer->start(40);
            return;
          }
          if (text == "chunked" || text == "chunked-large") {
            socket->write("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n4\r\nabcd\r\n");
            const QPointer<QTcpSocket> guarded(socket);
            QTimer::singleShot(100, this, [guarded, text]() {
              if (!guarded || guarded->state() != QAbstractSocket::ConnectedState) return;
              guarded->write(text == "chunked" ? "4\r\nefgh\r\n0\r\n\r\n" : "5\r\nefghi\r\n0\r\n\r\n");
              guarded->disconnectFromHost();
            });
            return;
          }
          QByteArray body;
          if (text == "bad") body = "{invalid";
          else if (text == "wrong-shape") body = "{}";
          else if (suggest) body = R"({"best":{"text":"corrected"},"suggestions":["corrected"]})";
          else body = R"({"result":{"albums":{"results":[]}}})";
          const int delay = text == "slow" ? 400 : 0;
          const QPointer<QTcpSocket> guarded(socket);
          QTimer::singleShot(delay, this, [guarded, body]() {
            if (!guarded || guarded->state() != QAbstractSocket::ConnectedState) return;
            guarded->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            guarded->disconnectFromHost();
          });
        };
        connect(socket, &QTcpSocket::readyRead, this, receive);
        receive();
      }
    });
  }
  bool start() { return server.listen(QHostAddress::LocalHost, 0); }
  QTcpServer server;
  int requests = 0;
};
}
class CatalogTest : public QObject {
  Q_OBJECT
private slots:
  void podcastCatalogParser() {
    using namespace PodcastCatalogParser;
    const auto list = QJsonDocument::fromJson(R"([1,"2",1,"01",-5,0,"../tracks/1",1.5,null,9007199254740993])").array();
    const QStringList expected{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("9007199254740993")};
    QCOMPARE(ids(list), expected);
    const auto response = QJsonDocument::fromJson(R"([{"id":2,"title":"Second","trackCount":24},{"id":1,"title":"First"},{"id":2,"title":"duplicate"},{"id":3,"title":"Other"},{"id":4,"title":"Book","type":"audiobook"},{"id":5,"title":"Book","metaType":"audiobook"},{"id":6,"title":""}])").array();
    const auto ordered = cards(response, QStringList{"1","2","4","5","6"});
    QCOMPARE(ordered.size(), 2);
    QCOMPARE(ordered.first().toMap().value("id").toString(), QStringLiteral("1"));
    QCOMPARE(ordered.last().toMap().value("trackCount").toInt(), 24);
    QCOMPARE(cards(response).size(), 3);
    QVERIFY(hasNext(0,20,45,20,20)); QVERIFY(hasNext(1,20,45,20,20));
    QVERIFY(!hasNext(2,20,45,5,5)); QVERIFY(!hasNext(1,20,100,20,0));
    QVERIFY(!hasNext(0,-1,-1,0,0)); QVERIFY(hasNext(0,-1,-1,5,5));
    QVERIFY(!hasNext(999,20,50000,20,20));
    const auto episode = parseTrack(QJsonDocument::fromJson(R"({"id":12,"title":"Episode","durationMs":123000,"pubDate":"2025-11-10T12:15:00Z"})").object());
    QVERIFY(episode.publicationDate.isValid()); QCOMPARE(episode.publicationDate.date(), QDate(2025,11,10));
    QCOMPARE(episode.durationMs,123000);
  }
  void deadlineBeforeTimerDelivery() {
    ManualReply late;
    boundedReply(&late,1024,10);
    QTest::qSleep(30); // intentionally do not process events
    late.complete();
    QVERIFY(boundedReplyRejected(&late));
    QVERIFY(!boundedSuccessfulBody(&late));
    ManualReply timely;
    boundedReply(&timely,1024,10000);
    timely.complete();
    QVERIFY(!boundedReplyRejected(&timely));
    ManualReply alreadyFinished;
    alreadyFinished.complete();
    boundedReply(&alreadyFinished,1024,0);
    QVERIFY(!boundedReplyRejected(&alreadyFinished));
  }
  void boundedReplies() {
    Fixture f; QVERIFY(f.start()); QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    const auto url=[&](const QString &text){return QUrl(QStringLiteral("http://127.0.0.1:%1/search?text=%2").arg(f.server.serverPort()).arg(text));};
    auto *small=boundedReply(manager.get(QNetworkRequest(url("new"))),1024,1000);
    QTRY_VERIFY(small->isFinished()); QCOMPARE(small->error(),QNetworkReply::NoError); QVERIFY(!small->readAll().isEmpty()); small->deleteLater();
    auto *large=boundedReply(manager.get(QNetworkRequest(url("new"))),8,1000);
    QTRY_VERIFY(large->isFinished()); QVERIFY(large->error()!=QNetworkReply::NoError); large->deleteLater();
    auto *slow=boundedReply(manager.get(QNetworkRequest(url("slow"))),1024,50);
    QTRY_VERIFY(slow->isFinished()); QVERIFY(slow->error()!=QNetworkReply::NoError); slow->deleteLater();
  }
  void cumulativeAndFinishedBounds() {
    Fixture f; QVERIFY(f.start()); QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    const auto request=[&](const QString &text){return QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/search?text=%2").arg(f.server.serverPort()).arg(text)));};
    for (const auto &name : {QString("chunked"), QString("chunked-large")}) {
      auto *reply=boundedReply(manager.get(request(name)),8,2000);
      QByteArray body;
      connect(reply,&QNetworkReply::readyRead,this,[&](){body+=boundedReadAll(reply);});
      QTRY_VERIFY(reply->isFinished()); body+=boundedReadAll(reply);
      if(name=="chunked") { QCOMPARE(boundedReplyError(reply),QNetworkReply::NoError); QCOMPARE(body,QByteArray("abcdefgh")); }
      else { QVERIFY(boundedReplyRejected(reply)); QVERIFY(body.size()<=8); }
      delete reply;
    }
    auto *finished=manager.get(request("new"));
    QTRY_VERIFY(finished->isFinished());
    boundedReply(finished,8,2000);
    QVERIFY(boundedReplyRejected(finished)); QVERIFY(boundedReadAll(finished).isEmpty());
    QCOMPARE(boundedReplyError(finished),QNetworkReply::UnknownContentError); delete finished;
    auto *cancelled=boundedReply(manager.get(request("slow")),1024,2000);
    cancelled->abort(); QTRY_VERIFY(cancelled->isFinished());
    QVERIFY(boundedReplyError(cancelled)!=QNetworkReply::NoError); delete cancelled;
  }
  void wholeBodyConsumers() {
    Fixture f; QVERIFY(f.start()); QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    const auto request=[&](const QString &text){
      QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/search?text=%2").arg(f.server.serverPort()).arg(text)));
      req.setTransferTimeout(2000); return req;
    };
    for (const auto &name : {QString("chunked"), QString("chunked-large"), QString("new")}) {
      auto *reply=boundedReply(manager.get(request(name)),8,2000);
      QVERIFY(!boundedSuccessfulBody(reply)); // not finished
      QTRY_VERIFY(reply->isFinished());
      const auto body=boundedSuccessfulBody(reply);
      if(name=="chunked") { QVERIFY(body.has_value()); QCOMPARE(*body,QByteArray("abcdefgh")); }
      else { QVERIFY(!body); QVERIFY(boundedReplyRejected(reply)); }
      delete reply;
    }
    auto *trickle=boundedReply(manager.get(request("trickle")),1024,300);
    QTRY_VERIFY(trickle->isFinished()); QVERIFY(boundedReplyRejected(trickle));
    QVERIFY(!boundedSuccessfulBody(trickle)); delete trickle;
    auto *cancelled=boundedReply(manager.get(request("slow")),1024,2000);
    cancelled->abort(); QTRY_VERIFY(cancelled->isFinished()); QVERIFY(!boundedSuccessfulBody(cancelled)); delete cancelled;
    auto *finished=manager.get(request("chunked")); QTRY_VERIFY(finished->isFinished());
    QVERIFY(!boundedSuccessfulBody(finished)); // no reservation installed
    boundedReply(finished,8,2000); const auto body=boundedSuccessfulBody(finished);
    QVERIFY(body.has_value()); QCOMPARE(*body,QByteArray("abcdefgh")); delete finished;
  }
  void supersededSearch() {
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    QList<SearchResults> results; int errors = 0;
    connect(&client, &YandexClient::searchReceived, this, [&](const SearchResults &r){ results.append(r); });
    connect(&client, &YandexClient::requestError, this, [&](const QString &){ ++errors; });
    client.search("slow"); QTRY_COMPARE(f.requests, 1);
    client.search("new", 3); QTRY_COMPARE(results.size(), 1);
    QCOMPARE(results.first().query, QString("new")); QCOMPARE(results.first().page, 3);
    QTest::qWait(500); QCOMPARE(results.size(), 1); QCOMPARE(errors, 0);
  }
  void clearCancelsBoth() {
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    int events = 0;
    connect(&client, &YandexClient::searchReceived, this, [&](const SearchResults &){ ++events; });
    connect(&client, &YandexClient::searchSuggestionsReceived, this, [&](const QStringList &, const QString &){ ++events; });
    connect(&client, &YandexClient::requestError, this, [&](const QString &){ ++events; });
    client.search("slow"); client.searchSuggest("slow"); QTRY_COMPARE(f.requests, 2);
    client.cancelSearch(); client.cancelSuggestions(); QTest::qWait(500); QCOMPARE(events, 0);
  }
  void malformedAndRecovery() {
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    int errors = 0, successes = 0;
    connect(&client, &YandexClient::requestError, this, [&](const QString &){ ++errors; });
    connect(&client, &YandexClient::searchReceived, this, [&](const SearchResults &){ ++successes; });
    client.search("bad"); QTRY_COMPARE(errors, 1);
    client.search("wrong-shape"); QTRY_COMPARE(errors, 2);
    client.search("valid"); QTRY_COMPARE(successes, 1);
  }
  void suggestionIndependent() {
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    int searches = 0, suggestions = 0, errors = 0; QString best;
    connect(&client, &YandexClient::searchReceived, this, [&](const SearchResults &){ ++searches; });
    connect(&client, &YandexClient::searchSuggestionsReceived, this, [&](const QStringList &, const QString &b){ ++suggestions; best=b; });
    connect(&client, &YandexClient::requestError, this, [&](const QString &){ ++errors; });
    client.search("slow"); client.searchSuggest("slow"); QTRY_COMPARE(f.requests, 2);
    client.searchSuggest("new"); QTRY_COMPARE(suggestions, 1); QCOMPARE(best, QString("corrected"));
    QTRY_COMPARE(searches, 1); QCOMPARE(errors, 0); QCOMPARE(suggestions, 1);
  }
  void largePlaylistUid() {
    const auto doc = QJsonDocument::fromJson(R"({"result":{"playlists":{"results":[{"uid":4294967297,"kind":1},{"uid":"9223372036854775806","kind":2},{"uid":null,"kind":3}]}}})");
    const auto r = SearchParser::parse(doc.object());
    QCOMPARE(r.playlists.size(), qsizetype(2));
    QCOMPARE(r.playlists.at(0).uid, QString("4294967297"));
    QCOMPARE(r.playlists.at(1).uid, QString("9223372036854775806"));
  }
  void boundedCache() {
    MemoryCache<int> cache(10000, 2); int value = 0;
    cache.put("a", 1); cache.put("b", 2); cache.put("a", 3); cache.put("c", 4);
    QCOMPARE(cache.size(), qsizetype(2)); QVERIFY(!cache.get("b", value));
    QVERIFY(cache.get("a", value)); QCOMPARE(value, 3); QVERIFY(cache.get("c", value));
    cache.clear(); QCOMPARE(cache.size(), qsizetype(0));
    MemoryCache<int> disabled(100, 0); disabled.put("a", 1); QVERIFY(!disabled.get("a", value));
  }
  void cacheExpiry() {
    MemoryCache<int> cache(20, 2); int value = 0;
    cache.put("a", 1); QTest::qWait(35); QVERIFY(!cache.get("a", value));
    cache.put("b", 2); QTest::qWait(35); cache.put("c", 3);
    QCOMPARE(cache.size(), qsizetype(1)); QVERIFY(!cache.get("b", value));
  }
};
QTEST_GUILESS_MAIN(CatalogTest)
#include "tst_catalog_http.moc"
