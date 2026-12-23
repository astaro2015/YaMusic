#ifndef YAMUSIC_TEST_TOKEN_STORAGE
#error These tests require isolated token storage; never build against production credentials.
#endif
// Exercise production services without a real account or external network.
#include "../src/Yandex/Auth/YandexAuth.h"
#include "../src/Yandex/YandexClient.h"
#include "../src/Yandex/Catalog/ArtistService.h"
#include "../src/Yandex/Catalog/TrackService.h"
#include "../src/Yandex/Catalog/AiLabelProbe.h"
#include "../src/Yandex/Catalog/AiCredits.h"
#include "../src/Yandex/BoundedReply.h"
#include "../src/Yandex/Catalog/StationService.h"
#include "../src/Yandex/Personal/PlaylistService.h"
#include "../src/Yandex/Personal/MyWaveModel.h"
#include "../src/Yandex/Personal/LikesService.h"
#include "../src/Yandex/Parsers.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSettings>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstring>
#include <functional>

namespace {
struct Response { QByteArray bytes; int delay = 0; };
class FakeReply final : public QNetworkReply {
public:
  FakeReply(const QString &path, Response response, QObject *parent)
      : QNetworkReply(parent), payload(std::move(response.bytes)) {
    const QUrl url(QStringLiteral("https://example.invalid") + path);
    setUrl(url);
    setRequest(QNetworkRequest(url));
    setOperation(QNetworkAccessManager::GetOperation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    QTimer::singleShot(response.delay, this, [this]() {
      if (isFinished()) return;
      setFinished(true);
      emit readyRead();
      emit finished();
    });
  }
  void abort() override {
    if (isFinished()) return;
    setError(QNetworkReply::OperationCanceledError, QStringLiteral("test cancellation"));
    setFinished(true);
    emit errorOccurred(error());
    emit finished();
  }
  qint64 bytesAvailable() const override {
    return (isFinished() ? payload.size() - offset : 0) + QNetworkReply::bytesAvailable();
  }
protected:
  qint64 readData(char *data, qint64 maxSize) override {
    if (!isFinished()) return 0;
    const qint64 n = qMin(maxSize, qint64(payload.size()) - offset);
    if (n <= 0) return -1;
    std::memcpy(data, payload.constData() + offset, size_t(n));
    offset += n;
    return n;
  }
private:
  QByteArray payload;
  qint64 offset = 0;
};
class FakeClient final : public YandexClient {
public:
  explicit FakeClient(QObject *parent) : YandexClient(parent) {}
  std::function<Response(const QString &)> response;
  std::function<Response(const QString &, const QJsonObject &)> postResponse;
  std::function<Response(const QString &, const QUrlQuery &)> formResponse;
  QNetworkReply *postForm(const QString &path, const QUrlQuery &body) override {
    if (!formResponse) return YandexClient::postForm(path, body);
    return boundedReply(new FakeReply(path, formResponse(path, body), this), 1024 * 1024, 10000);
  }
  QNetworkReply *post(const QString &path, const QJsonObject &body) override {
    return new FakeReply(path, postResponse(path, body), this);
  }
  QNetworkReply *get(const QString &path) override {
    return new FakeReply(path, response(path), this);
  }
  QNetworkReply *getAiCredits(const QString &id) override {
    if (!AiLabelProbe::validId(id)) return nullptr;
    const auto path = QStringLiteral("/tracks/") + id + QStringLiteral("/credits");
    return boundedReply(new FakeReply(path, response(path), this), AiCredits::maxBytes, 10000);
  }
  QNetworkReply *getAiLabelProbe(const QString &id) override {
    if (!AiLabelProbe::validId(id)) return nullptr;
    const auto path = QStringLiteral("/tracks/") + id + QStringLiteral("/full-info");
    return boundedReply(new FakeReply(path, response(path), this), AiLabelProbe::maxBytes, 10000);
  }
};
class TestPlaylistService : public PlaylistService {
public:
  explicit TestPlaylistService(YandexAuth *auth) : PlaylistService(auth) {
    delete m_yandexClient;
    client = new FakeClient(this);
    m_yandexClient = client;
  }
  FakeClient *client;
};
class TestArtistService : public ArtistService {
public:
  explicit TestArtistService(YandexAuth *auth) : ArtistService(auth) {
    delete m_yandexClient;
    client = new FakeClient(this);
    m_yandexClient = client;
  }
  FakeClient *client;
};
class TestStationService : public StationService {
public:
  explicit TestStationService(YandexAuth *auth) : StationService(auth) {
    delete m_yandexClient;
    client = new FakeClient(this);
    m_yandexClient = client;
  }
  FakeClient *client;
};
class TestLikesService : public LikesService {
public:
  explicit TestLikesService(YandexAuth *auth) : LikesService(auth) {
    delete m_yandexClient;
    client = new FakeClient(this);
    m_yandexClient = client;
  }
  FakeClient *client;
};
class TestTrackService : public TrackService {
public:
  explicit TestTrackService(YandexAuth *auth) : TrackService(auth) {
    delete m_yandexClient;
    client = new FakeClient(this);
    m_yandexClient = client;
  }
  FakeClient *client;
};
Response playlistResponse(const QString &path) {
  if (path.contains("similar-entities")) return {R"({"result":{"items":[]}})", 0};
  if (path.endsWith("/list")) return {R"({"result":[]})", 0};
  const int kind = path.section('/', -1).toInt();
  const QByteArray id = QByteArray::number(kind);
  return {"{\"result\":{\"uid\":\"9007199254740991\",\"kind\":" + id +
          ",\"playlistUuid\":\"u" + id + "\",\"title\":\"test\"}}", kind == 1 ? 120 : 0};
}
}
class LifecycleTest : public QObject {
  Q_OBJECT
private:
  QTemporaryDir settings;
  static constexpr auto uid = "9007199254740991";
private slots:
  void initTestCase() {
    QVERIFY(settings.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    QSettings isolated(QSettings::IniFormat, QSettings::UserScope, "my.appyamusic", "appYaMusic");
    QVERIFY(QDir::fromNativeSeparators(isolated.fileName()).startsWith(QDir::fromNativeSeparators(settings.path()) + '/'));
    qunsetenv("YANDEX_MUSIC_TOKEN");
  }
  void latestPlaylistAndCachedRecommendations() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestPlaylistService service(&auth); service.client->response = playlistResponse;
    QList<int> received; int similar = 0; int errors = 0;
    connect(&service, &PlaylistService::playlistReceived, this, [&](const Playlist &p) { received.append(p.kind); });
    connect(&service, &PlaylistService::similarPlaylistsReceived, this, [&](const QList<Playlist> &) { ++similar; });
    connect(&service, &PlaylistService::errorOccurred, this, [&](const QString &) { ++errors; });
    service.loadPlaylist(uid, 1); service.loadPlaylist(uid, 2);
    QTRY_COMPARE(received.size(), 1); QCOMPARE(received.first(), 2);
    QTRY_COMPARE(similar, 1); QTest::qWait(150); QCOMPARE(received.size(), 1); QCOMPARE(errors, 0);
    service.loadPlaylist(uid, 2); QCOMPARE(received.size(), 2); QTRY_COMPARE(similar, 2);
  }
  void supersededBatchCompletesOnce() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestPlaylistService service(&auth); service.client->response = playlistResponse;
    QList<QList<Playlist>> batches;
    connect(&service, &PlaylistService::playlistsReceived, this, [&](const QList<Playlist> &p) { batches.append(p); });
    service.loadPlaylists({{uid, 1}}); service.loadPlaylists({{uid, 2}, {uid, 3}});
    QTRY_COMPARE(batches.size(), 1); QCOMPARE(batches.first().size(), 2);
    for (const auto &playlist : batches.first()) QVERIFY(playlist.kind == 2 || playlist.kind == 3);
    QTest::qWait(150); QCOMPARE(batches.size(), 1);
  }
  void emptyUserLibraryIsValid() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestPlaylistService service(&auth); service.client->response = playlistResponse;
    int empty = 0; int errors = 0;
    connect(&service, &PlaylistService::userPlaylistsReceived, this, [&](const QList<PersonalPlaylist> &p) { if (p.isEmpty()) ++empty; });
    connect(&service, &PlaylistService::errorOccurred, this, [&](const QString &) { ++errors; });
    service.loadUserPlaylists(uid); QTRY_COMPARE(empty, 1); QCOMPARE(errors, 0);
  }
  void artistTracksExpandNonemptyPopularPreview() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    QStringList trackQueries;
    service.client->response = [&](const QString &path) -> Response {
      if (path.endsWith("/brief-info"))
        return {R"({"result":{"artist":{"id":"7","name":"artist"},"popularTracks":[{"id":"2"},{"id":"1"},{"id":"2"}]}})",0};
      if (path.contains("/tracks?")) {
        trackQueries.append(path);
        if (path.contains("page=0"))
          return {R"({"result":{"tracks":[{"id":"1"},{"id":"3"}],"pager":{"page":0,"perPage":2,"total":4}}})",0};
        return {R"({"result":{"tracks":[{"id":"3"},{"id":"4"}],"pager":{"page":1,"perPage":2,"total":4}}})",0};
      }
      return {R"({"result":{}})",0};
    };
    QList<ArtistDetails> results;
    connect(&service, &ArtistService::artistReceived, this, [&](const ArtistDetails &a) { results.append(a); });
    service.loadArtist("7");
    QTRY_COMPARE(results.size(), 1);
    QCOMPARE(results.first().name, QString("artist"));
    QCOMPARE(results.first().popularTrackCount, 2);
    QStringList ids;
    for (const Track &track : results.first().tracks) ids.append(track.id);
    QCOMPARE(ids, QStringList({"2","1","3","4"}));
    QCOMPARE(trackQueries.size(), 2);
    QVERIFY(trackQueries.first().contains("page-size=100"));
    service.loadArtist("7");
    QCOMPARE(results.size(), 2); QCOMPARE(trackQueries.size(), 2);
  }
  void artistFirstPublicationContains100TracksWithoutWaitingForExtras() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    QStringList queries;
    service.client->response = [&](const QString &path) -> Response {
      queries.append(path);
      if (path.endsWith("/brief-info"))
        return {R"({"result":{"artist":{"id":"7","name":"artist"},"popularTracks":[{"id":"2"},{"id":"1"}]}})",30};
      if (path.contains("/tracks?")) {
        QJsonArray tracks;
        for (int i=1;i<=100;++i) tracks.append(QJsonObject{{"id",QString::number(i)}});
        return {QJsonDocument(QJsonObject{{"result",QJsonObject{{"tracks",tracks}}}}).toJson(),0};
      }
      if (path.endsWith("/similar")) return {R"({"result":{"artists":[{"id":"8","name":"similar"}]}})",600};
      return {R"({"result":{}})",0};
    };
    QList<ArtistDetails> primary, extras;
    connect(&service,&ArtistService::artistReceived,this,[&](const ArtistDetails &a){primary.append(a);});
    connect(&service,&ArtistService::artistExtrasReceived,this,[&](const ArtistDetails &a){extras.append(a);});
    service.loadArtist("7");
    QCOMPARE(queries.size(),5);
    QVERIFY(queries.first().contains("/tracks?page=0&page-size=100"));
    QTRY_COMPARE(primary.size(),1);
    QCOMPARE(primary.first().tracks.size(),100);
    QCOMPARE(primary.first().tracks.first().id,QString("2"));
    QCOMPARE(primary.first().tracks.at(1).id,QString("1"));
    QVERIFY(primary.first().similarArtists.isEmpty());
    QTRY_COMPARE(extras.size(),1);
    QCOMPARE(extras.first().similarArtists.size(),1);
    QCOMPARE(primary.size(),1);
    service.loadArtist("7");
    QCOMPARE(primary.size(),2);
    QCOMPARE(queries.size(),5);
    QCOMPARE(primary.last().similarArtists.size(),1);
  }
  void artistOldRepliesCannotReplaceNewCard() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    QStringList queries, received, extras;
    service.client->response = [&](const QString &path) -> Response {
      queries.append(path);
      const bool old=path.contains("/7/");
      if(path.endsWith("/brief-info")) return {old ? QByteArray("broken json") : QByteArray(R"({"result":{"id":"8","name":"new"}})"),old?150:0};
      if(path.contains("/tracks?")) return {R"({"result":{"tracks":[{"id":"10"}],"pager":{"perPage":1,"total":5}}})",old?150:0};
      return {R"({"result":{}})",old?150:0};
    };
    int errors=0;
    connect(&service,&ArtistService::artistReceived,this,[&](const ArtistDetails&a){received.append(a.requestedId);});
    connect(&service,&ArtistService::artistExtrasReceived,this,[&](const ArtistDetails&a){extras.append(a.requestedId);});
    connect(&service,&ArtistService::errorOccurred,this,[&](const QString&){++errors;});
    service.loadArtist("7"); service.loadArtist("8");
    QTRY_COMPARE(received,QStringList({"8"})); QTest::qWait(250);
    QCOMPARE(received,QStringList({"8"})); QCOMPARE(errors,0);
    for (const QString &id:extras) QCOMPARE(id,QString("8"));
    for (const QString &path:queries) QVERIFY(!path.contains("/7/tracks?page=1"));
  }
  void artistTracksFailurePreservesPopularPreview() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    service.client->response = [](const QString &path) -> Response {
      if (path.endsWith("/brief-info"))
        return {R"({"result":{"id":"8","name":"artist","popularTracks":[{"id":"5"}]}})",0};
      if (path.contains("/tracks?")) return {"broken json",0};
      return {R"({"result":{}})",0};
    };
    QList<ArtistDetails> results;
    connect(&service, &ArtistService::artistReceived, this, [&](const ArtistDetails &a) { results.append(a); });
    service.loadArtist("8"); QTRY_COMPARE(results.size(), 1);
    QCOMPARE(results.first().popularTrackCount, 1);
    QCOMPARE(results.first().tracks.size(), 1);
    QCOMPARE(results.first().tracks.first().id, QString("5"));
    QVERIFY(results.first().trackExpansionFailed);
    service.loadArtist("8");
    QTRY_COMPARE(results.size(), 2);
  }
  void artistAlbumOrderRequestsUseSeparateCacheKeys() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    QStringList queries;
    service.client->response = [&](const QString &path) -> Response {
      queries.append(path);
      return {R"({"result":{"albums":[{"id":"7","year":2024}]}})",0};
    };
    int received = 0;
    connect(&service, &ArtistService::artistAlbumsReceived, this,
            [&](const QString &, const QList<Album> &) { ++received; });
    service.loadArtistAlbums("7"); QTRY_COMPARE(received, 1);
    service.loadArtistAlbums("7", true); QTRY_COMPARE(received, 2);
    QCOMPARE(queries.size(), 2);
    QVERIFY(queries.at(0).contains("sort-by=year"));
    QVERIFY(queries.at(1).contains("sort-by=rating"));
    QVERIFY(queries.at(0).contains("page-size=100"));
    service.loadArtistAlbums("7"); QCOMPARE(received, 3); QCOMPARE(queries.size(), 2);
  }
  void radioIgnoresInvalidatedCatalogReply() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestArtistService service(&auth);
    service.client->response = [](const QString &path) -> Response {
      return {R"({"result":{"albums":[{"id":"7","title":"album"}]}})", path.contains("/1/") ? 120 : 0};
    };
    QStringList received;
    connect(&service, &ArtistService::artistAlbumsReceived, this, [&](const QString &id, const QList<Album> &) { received.append(id); });
    service.loadArtistAlbums("1"); service.invalidateListRequests(); service.loadArtistAlbums("2");
    QTRY_COMPARE(received.size(), 1); QCOMPARE(received.first(), QString("2")); QTest::qWait(150); QCOMPARE(received.size(), 1);
  }
  void stationSessionCancellationAndBatchAttribution() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestStationService service(&auth);
    QStringList sessions, batches, feedbackBatches; int errors=0, moreRequests=0;
    service.client->postResponse = [&](const QString &path, const QJsonObject &body) -> Response {
      if (path.endsWith("/new")) {
        const bool old=body.value("seeds").toArray().first().toString().contains("old");
        if (old) return {R"({"result":{"radioSessionId":"old","batchId":"old-batch","sequence":[{"track":{"id":"1"}}]}})",120};
        return {R"({"result":{"radioSessionId":"new","batchId":"first","sequence":[{"track":{"id":"2"}}]}})",0};
      }
      if (path.endsWith("/tracks")) { ++moreRequests; return {R"({"result":{"batchId":"second","sequence":[{"track":{"id":"3"}}]}})",20}; }
      feedbackBatches.append(body.value("batchId").toString());
      return {R"({"result":"ok"})",0};
    };
    connect(&service,&StationService::sessionStarted,this,[&](const QString &id,const QString &,const QList<Track>&){sessions.append(id);});
    connect(&service,&StationService::moreSessionTracksReceived,this,[&](const QString &id,const QList<Track>&){batches.append(id);});
    connect(&service,&StationService::errorOccurred,this,[&](const QString&){++errors;});
    service.startStationSession("genre","old"); service.startStationSession("genre","new");
    QTRY_COMPARE(sessions.size(),1); QCOMPARE(sessions.first(),QString("new"));
    service.loadMoreStationSession({"2"}); service.loadMoreStationSession({"2"});
    QTRY_COMPARE(batches.size(),1); QCOMPARE(moreRequests,1);
    service.sendStationFeedback("trackFinished","2",15); service.sendStationFeedback("trackStarted","3",0);
    QCOMPARE(feedbackBatches,QStringList({"first","second"}));
    service.loadMoreStationSession({"3"}); service.cancelContinuation(); QTest::qWait(150);
    QCOMPARE(batches.size(),1); QCOMPARE(sessions.size(),1); QCOMPARE(errors,0);
    service.cancelSession(); service.sendStationFeedback("skip","2",1); QCOMPARE(feedbackBatches.size(),2);
  }
  void localSwitchCancelsSimilarAndRejectsLocalRequests() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestTrackService service(&auth);
    QStringList requests, received; int errors=0, metadata=0;
    service.client->response = [&](const QString &path) -> Response {
      requests.append(path);
      return {R"({"result":{"tracks":[{"id":"7","title":"related"}]}})", path.contains("/1/") ? 120 : 0};
    };
    connect(&service, &TrackService::similarTracksReceived, this,
        [&](const QString &id, const QList<Track> &) { received.append(id); });
    connect(&service, &TrackService::errorOccurred, this, [&](const QString &) { ++errors; });
    connect(&service, &TrackService::downloadMetadataReceived, this,
        [&](const QString &, const Track &track) { if (track.id.isEmpty()) ++metadata; });
    service.loadSimilarTracks("1");
    service.cancelSimilarTracks(); // transition to a local queue
    service.loadSimilarTracks(" local:opaque ");
    service.loadDownloadMetadata("LOCAL:opaque", "local");
    QCOMPARE(metadata, 1);
    QCOMPARE(requests, QStringList({"/tracks/1/similar"}));
    service.loadSimilarTracks("2");
    QTRY_COMPARE(received, QStringList({"2"}));
    QTest::qWait(150);
    QCOMPARE(received, QStringList({"2"})); QCOMPARE(errors, 0);
    QCOMPARE(requests, QStringList({"/tracks/1/similar", "/tracks/2/similar"}));
  }
  void aiLabelProbeIsBoundedAndRedacted() {
    const QByteArray body = R"({"result":{"track":{"id":"123","title":"private-title","aiUsage":{"type":"FULLY_GENERATED","authorization":"private-secret","unknown":"private-value","label":"Трек полностью создан с использованием ИИ","flag":true}},"similarTracks":[{"aiUsage":"PARTIAL"}]}})";
    const auto info = AiLabelProbe::summarize(body, "123");
    QVERIFY(info.valid);
    QVERIFY(info.text.contains("result.track.aiUsage.type=enum:FULLY_GENERATED"));
    QVERIFY(info.text.contains("public-label:full"));
    QVERIFY(info.text.contains("bool:true"));
    QVERIFY(!info.text.contains("private-"));
    QVERIFY(!info.text.contains("authorization"));
    QVERIFY(!info.text.contains("enum:PARTIAL"));
    QVERIFY(!AiLabelProbe::summarize(body, "124").valid);
    QVERIFY(!AiLabelProbe::summarize(body, "local:123").valid);
    QVERIFY(!AiLabelProbe::summarize("{}", "123").valid);
    QVERIFY(!AiLabelProbe::summarize(QByteArray(AiLabelProbe::maxBytes + 1, 'x'), "123").valid);
    QVERIFY(!AiLabelProbe::validId("123/../456"));
    QVERIFY(!AiLabelProbe::validId("123\n"));
  }
  void aiLabelProbeFindsNestedCandidatesWithoutLoggingUnknownValues() {
    const auto nested = AiLabelProbe::summarize(R"({"result":{"track":{"id":123,"details":{"properties":{"aiGeneration":"FULLY_GENERATED","secretToken":"private-secret"},"other":"private-value"},"albums":[{"aiUsage":"PARTIAL"}]},"recommendations":[{"aiUsage":"PARTIAL"}],"labels":[{"type":"AI"}]}})", "123");
    QVERIFY(nested.valid);
    QVERIFY(nested.text.contains("result.track.details.properties.aiGeneration=enum:FULLY_GENERATED"));
    QVERIFY(nested.text.contains("result.labels[].type=enum:AI"));
    QVERIFY(!nested.text.contains("private-"));
    QVERIFY(!nested.text.contains("secretToken"));
    QVERIFY(!nested.text.contains("enum:PARTIAL"));
    const auto limited = AiLabelProbe::summarize(R"({"result":{"track":{"id":123,"labels":[true,true,true,true,true,true,true,true,true]}}})", "123");
    QVERIFY(limited.valid);
    QVERIFY(limited.text.contains("diagnostic-truncated"));
  }
  void aiLabelProbeCancelsAndRejectsLocalRequests() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestTrackService service(&auth);
    QStringList requests, received;
    QList<bool> valid;
    service.client->response = [&](const QString &path) -> Response {
      requests.append(path);
      if (path.contains("/3/")) return {QByteArray(AiLabelProbe::maxBytes + 1, 'x'), 0};
      const QByteArray id = path.section('/', 2, 2).toUtf8();
      return {QByteArray("{\"result\":{\"track\":{\"id\":\"") + id + "\"}}}", id == "1" ? 100 : 0};
    };
    connect(&service, &TrackService::aiLabelProbeFinished, this,
        [&](const QString &id, bool ok, const QString &) { received.append(id); valid.append(ok); });
    service.loadAiLabelProbe("1");
    service.loadAiLabelProbe("2");
    QTRY_COMPARE(received, QStringList({"2"}));
    QCOMPARE(valid, QList<bool>({true}));
    QTest::qWait(150);
    QCOMPARE(received, QStringList({"2"}));
    service.loadAiLabelProbe("local:1");
    QCOMPARE(valid.last(), false);
    QCOMPARE(requests, QStringList({"/tracks/1/full-info", "/tracks/2/full-info"}));
    service.loadAiLabelProbe("3");
    QTRY_COMPARE(received.last(), QString("3"));
    QCOMPARE(valid.last(), false);
  }
  void aiCreditsStrictCategories() {
    auto body = [](const QString &value) {
      return QJsonDocument(QJsonObject{{"result", QJsonObject{{"credits", QJsonArray{
          QJsonObject{{"title", QStringLiteral("Использование ИИ")}, {"value", value}}}}}}}).toJson();
    };
    QCOMPARE(AiCredits::parse(body(QStringLiteral("Трек полностью создан с использованием ИИ"))), AiCredits::Full);
    QCOMPARE(AiCredits::parse(body(QStringLiteral("Трек частично создан с использованием ИИ"))), AiCredits::Partial);
    QCOMPARE(AiCredits::parse(body(QStringLiteral("Возможно, трек создан с использованием ИИ"))), AiCredits::Possible);
    QCOMPARE(AiCredits::parse(body(QStringLiteral("Трек НЕ полностью создан с использованием ИИ"))), AiCredits::Unknown);
    QCOMPARE(AiCredits::parse(body(QStringLiteral("Новая неизвестная метка"))), AiCredits::Unknown);
    QCOMPARE(AiCredits::parse(R"({"result":{"credits":[]}})"), AiCredits::Unlabelled);
    QCOMPARE(AiCredits::parse(R"({"result":{"credits":[{"title":"other","value":"AI"}]}})"), AiCredits::Unlabelled);
    QCOMPARE(AiCredits::parse(R"({"result":{"credits":[{"title":"AI use","value":true}]}})"), AiCredits::Unknown);
    QCOMPARE(AiCredits::parse(R"({"result":{"credits":[{"title":"AI use","value":"x"},{"title":"AI use","value":"y"}]}})"), AiCredits::Unknown);
    QCOMPARE(AiCredits::parse(R"({"error":{},"result":{"credits":[]}})"), AiCredits::Failed);
    QCOMPARE(AiCredits::parse(R"({"result":{"credits":{}}})"), AiCredits::Failed);
    QCOMPARE(AiCredits::parse("{}"), AiCredits::Failed);
    QCOMPARE(AiCredits::parse(QByteArray(AiCredits::maxBytes + 1, 'x')), AiCredits::Failed);
  }
  void aiCreditsCancelsAndRejectsLocalRequests() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestTrackService service(&auth);
    QStringList requests, received;
    QList<int> marks;
    service.client->response = [&](const QString &path) -> Response {
      requests.append(path);
      if (path.contains("/3/")) return {QByteArray(AiCredits::maxBytes + 1, 'x'), 0};
      return {R"({"result":{"credits":[]}})", path.contains("/1/") ? 100 : 0};
    };
    connect(&service, &TrackService::aiCreditsFinished, this,
        [&](const QString &id, int mark) { received.append(id); marks.append(mark); });
    service.loadAiCredits("1");
    service.loadAiCredits("2");
    QTRY_COMPARE(received, QStringList({"2"}));
    QCOMPARE(marks.last(), int(AiCredits::Unlabelled));
    QTest::qWait(150);
    QCOMPARE(received, QStringList({"2"}));
    service.loadAiCredits("local:1");
    QCOMPARE(marks.last(), int(AiCredits::Failed));
    QCOMPARE(requests, QStringList({"/tracks/1/credits", "/tracks/2/credits"}));
    service.loadAiCredits("3");
    QTRY_COMPARE(received.last(), QString("3"));
    QCOMPARE(marks.last(), int(AiCredits::Failed));
  }
  void ratingSnapshotsAndAcknowledgements() {
    YandexAuth auth; QVERIFY(auth.setToken("local-test-placeholder"));
    TestLikesService service(&auth);
    int posts = 0;
    service.client->response = [](const QString &path) -> Response {
      if (path.contains("/dislikes/")) return {R"({"result":{"library":{"tracks":[{"id":"7"},{"id":"8"}]}}})", 120};
      return {R"({"result":{"library":{"tracks":[{"id":"7"}]}}})", 120};
    };
    service.client->formResponse = [&](const QString &path, const QUrlQuery &body) -> Response {
      if (path == "/tracks") return {R"({"result":[{"id":"7"}]})", 0};
      ++posts;
      if (body.queryItemValue("track-ids") == "9") return {R"({"result":false})", 0};
      if (body.queryItemValue("track-ids") == "10") return {R"({"result":"ok"})", 150};
      return {R"({"result":{"revision":2}})", 0};
    };
    service.loadLikedTracks(uid); service.loadDislikedTracks(uid);
    service.addLike(uid, "7"); service.addDislike(uid, "7");
    QCOMPARE(posts, 1);
    QTRY_VERIFY(service.isLiked("7"));
    QTest::qWait(200);
    QVERIFY(service.isLiked("7")); QVERIFY(!service.isDisliked("7")); QVERIFY(service.isDisliked("8"));
    service.addDislike(uid, "7");
    QTRY_VERIFY(service.isDisliked("7")); QVERIFY(!service.isLiked("7"));
    service.addLike(uid, "9");
    QTRY_VERIFY(!service.ratingPending("9")); QVERIFY(!service.isLiked("9"));
    service.addLike(uid, "10"); QVERIFY(service.ratingPending("10"));
    QVERIFY(auth.setToken("local-test-placeholder"));
    QVERIFY(!service.ratingPending("10")); QVERIFY(!service.isDisliked("7"));
    QTest::qWait(200); QVERIFY(!service.isLiked("10"));
  }
  void waveHistoryAndDuplicates() {
    MyWaveModel model;
    QList<Track> tracks;
    for (int i = 0; i < 250; ++i) { Track t; t.id = QString::number(i + 1); tracks.append(t); }
    model.setTracks(tracks); QCOMPARE(model.sourceTracks().size(), MyWaveModel::MaxHistoryTracks);
    QCOMPARE(model.sourceTracks().first().id, QString("51"));
    Track extra; extra.id = "251";
    model.appendTracks({tracks.last(), extra, extra});
    QCOMPARE(model.sourceTracks().size(), MyWaveModel::MaxHistoryTracks);
    QCOMPARE(model.lastTrack().id, QString("251")); QCOMPARE(model.sourceTracks().first().id, QString("52"));
    QCOMPARE(model.indexOfTrack("51"), -1);
    QCOMPARE(model.indexOfTrack("52"), 0);
    QCOMPARE(model.indexOfTrack("251"), 199);
    const TrackListModelBase &base = model;
    QCOMPARE(base.indexOfTrack("251"), 199);
    QCOMPARE(base.indexOfTrack(QString()), -1);
    TrackListModelBase::setTrackFilter([](const Track &t) { return t.id != "52"; });
    const int hidden = model.indexOfTrack("52");
    const int next = model.indexOfTrack("53");
    TrackListModelBase::setTrackFilter({});
    QCOMPARE(hidden, -1);
    QCOMPARE(next, 0);
    QCOMPARE(model.indexOfTrack("53"), 1);
  }
  void idOnlyArtistIsNotLost() {
    const QJsonObject obj{{"id", "track"}, {"artists", QJsonArray{QJsonObject{{"id", "123"}}}}};
    const auto track = parseTrack(obj); QCOMPARE(track.artists.size(), 1); QCOMPARE(track.artists.first().id, QString("123"));
  }
};
QTEST_GUILESS_MAIN(LifecycleTest)
#include "tst_service_lifecycle.moc"
