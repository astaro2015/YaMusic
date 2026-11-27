#ifndef YAMUSIC_TEST_TOKEN_STORAGE
#error These tests require isolated token storage; never build against production credentials.
#endif
#include "../src/Core/AuthController.h"
#include "../src/Yandex/Account/AccountService.h"
#include "../src/Yandex/Auth/YandexAuth.h"
#include "../src/Yandex/Auth/YandexTokenStorage.h"
#include "../src/Yandex/YandexClient.h"
#include <QDir>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QPointer>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
namespace {
class LocalClient : public YandexClient {
public:
  explicit LocalClient(quint16 port) : port(port) { manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy)); }
  QNetworkReply *get(const QString &path) override {
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port) + path));
    req.setTransferTimeout(3000); return manager.get(req);
  }
private:
  quint16 port; QNetworkAccessManager manager;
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
          socket->setProperty("handled", true); ++requests;
          const QPointer<QTcpSocket> guarded(socket); const auto payload = body; const auto code = status;
          QTimer::singleShot(delay, this, [guarded, payload, code]() {
            if (!guarded || guarded->state() != QAbstractSocket::ConnectedState) return;
            guarded->write("HTTP/1.1 " + QByteArray::number(code) + " Test\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + QByteArray::number(payload.size()) + "\r\n\r\n" + payload);
            guarded->disconnectFromHost();
          });
        };
        connect(socket, &QTcpSocket::readyRead, this, receive); receive();
      }
    });
  }
  bool start() { return server.listen(QHostAddress::LocalHost, 0); }
  QTcpServer server; int status=200, delay=0, requests=0;
  QByteArray body=R"({"result":{"account":{"uid":123,"login":"test-user"}}})";
};
}
class AuthSessionTest : public QObject {
  Q_OBJECT
private:
  QTemporaryDir directory;
private slots:
  void initTestCase() {
    QVERIFY(directory.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,directory.path());
    // Never touch the real Windows registry or user settings.
    QSettings isolated(QSettings::IniFormat,QSettings::UserScope,"my.appyamusic","appYaMusic");
    QVERIFY(isolated.format()==QSettings::IniFormat);
    QVERIFY(QDir::fromNativeSeparators(isolated.fileName()).startsWith(QDir::fromNativeSeparators(directory.path())+'/'));
    qunsetenv("YANDEX_MUSIC_TOKEN");
  }
  void init() { QVERIFY(YandexTokenStorage::clearToken()); }
  void oldTestPlaceholderIsNotAStoredSession() {
    QVERIFY(YandexTokenStorage::saveToken("local-test-placeholder"));
    YandexAuth auth; QVERIFY(!auth.isAuthenticated());
  }
  void savedSessionSingleRequest() {
    QVERIFY(YandexTokenStorage::saveToken("dummy"));
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
    QVERIFY(ctrl.restoring()); QVERIFY(!ctrl.authenticated()); QCOMPARE(f.requests,0);
    ctrl.retryAccount(); ctrl.retryAccount(); service.loadAccount();
    QTRY_VERIFY(ctrl.authenticated()); QCOMPARE(f.requests,1);
    QCOMPARE(ctrl.login(),QString("test-user")); QCOMPARE(YandexTokenStorage::load(),QString("dummy"));
  }
  void temporaryFailureRetainsToken_data() {
    QTest::addColumn<int>("status"); QTest::addColumn<QByteArray>("body");
    QTest::newRow("503")<<503<<QByteArray("{}");
    QTest::newRow("403")<<403<<QByteArray("{}");
    QTest::newRow("429")<<429<<QByteArray("{}");
    QTest::newRow("bad-json")<<200<<QByteArray("{bad");
    QTest::newRow("missing-account")<<200<<QByteArray("{}");
  }
  void temporaryFailureRetainsToken() {
    QFETCH(int,status); QFETCH(QByteArray,body);
    QVERIFY(YandexTokenStorage::saveToken("dummy"));
    Fixture f; QVERIFY(f.start()); auto valid=f.body; f.status=status; f.body=body;
    LocalClient client(f.server.serverPort()); YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
    ctrl.retryAccount(); QTRY_VERIFY(!ctrl.checking()); QVERIFY(ctrl.restoring()); QVERIFY(!ctrl.authenticated());
    QCOMPARE(YandexTokenStorage::load(),QString("dummy"));
    f.status=200; f.body=valid; ctrl.retryAccount(); QTRY_VERIFY(ctrl.authenticated()); QCOMPARE(f.requests,2);
  }
  void rejectedToken() {
    QVERIFY(YandexTokenStorage::saveToken("dummy"));
    Fixture f; QVERIFY(f.start()); f.status=401;
    LocalClient client(f.server.serverPort()); YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
    ctrl.retryAccount(); QTRY_VERIFY(!ctrl.restoring()); QVERIFY(!ctrl.authenticated());
    QVERIFY(ctrl.statusMessage().contains("401")); QCOMPARE(YandexTokenStorage::load(),QString("dummy"));
    f.status=200; ctrl.loginWithToken("replacement"); QTRY_VERIFY(ctrl.authenticated()); QCOMPARE(YandexTokenStorage::load(),QString("replacement"));
  }
  void logoutDuringRequest() {
    QVERIFY(YandexTokenStorage::saveToken("dummy"));
    Fixture f; QVERIFY(f.start()); f.delay=350;
    LocalClient client(f.server.serverPort()); YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
    ctrl.retryAccount(); QTRY_COMPARE(f.requests,1); ctrl.logout();
    QTest::qWait(500); QVERIFY(!ctrl.restoring()); QVERIFY(!ctrl.authenticated()); QVERIFY(YandexTokenStorage::load().isEmpty());
  }
  void firstLoginPersistsAcrossInstances() {
    Fixture f; QVERIFY(f.start()); LocalClient client(f.server.serverPort());
    { YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
      QVERIFY(!ctrl.restoring()); ctrl.retryAccount(); QCOMPARE(f.requests,0);
      ctrl.loginWithToken("https://example.invalid/#access_token=dummy&token_type=bearer"); QTRY_VERIFY(ctrl.authenticated()); }
    YandexAuth auth; AccountService service(&auth,nullptr,&client); AuthController ctrl(&auth,&service);
    QVERIFY(ctrl.restoring()); ctrl.retryAccount(); QTRY_VERIFY(ctrl.authenticated()); QCOMPARE(f.requests,2);
  }
};
QTEST_GUILESS_MAIN(AuthSessionTest)
#include "tst_auth_session.moc"
