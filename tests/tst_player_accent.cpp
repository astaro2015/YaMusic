#include "../src/Core/PlayerAccentService.h"
#include "../src/Yandex/Catalog/CoverArtUrl.h"
#include <QBuffer>
#include <QHostAddress>
#include <QVariant>
#include <QImage>
#include <QNetworkProxy>
#include <QSemaphore>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QThreadPool>
#include <QSignalSpy>
namespace {
QByteArray png(const QColor &color) {
  QImage image(32,32,QImage::Format_RGB32); image.fill(color);
  QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
  if (!image.save(&buffer,"PNG")) return {};
  return bytes;
}
class Server : public QObject {
public:
  QTcpServer server;
  int requests = 0;
  QByteArray requestedPath;
  QByteArray red = png(QColor(160,20,20)), green = png(QColor(20,160,20));
  Server() {
    connect(&server,&QTcpServer::newConnection,this,[this] {
      while (server.hasPendingConnections()) {
        auto *s = server.nextPendingConnection();
        connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);
        auto consume = [this,s] {
          auto request = s->property("request").toByteArray()+s->readAll();
          s->setProperty("request",request);
          if (!request.contains("\r\n\r\n") || s->property("sent").toBool()) return;
          s->setProperty("sent",true); ++requests;
          requestedPath = request.split(' ').value(1);
          auto body = request.startsWith("GET /red ") ? red : green;
          if (request.startsWith("GET /invalid ")) body = QByteArray("not an image");
          if (requestedPath == "/black") body = png(Qt::black);
          if (requestedPath == "/white") body = png(Qt::white);
          const QByteArray status = (requestedPath == "/missing" ||
                                     (requestedPath.startsWith("/cover/") && requestedPath != "/cover/100x100"))
                                        ? "404 Not Found" : "200 OK";
          s->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: image/png\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
          s->disconnectFromHost();
        };
        connect(s,&QTcpSocket::readyRead,this,consume); consume();
      }
    });
  }
  QString url(const QString &path) const { return QString("http://127.0.0.1:%1/").arg(server.serverPort())+path; }
};
struct Gate {
  QThreadPool *pool = QThreadPool::globalInstance();
  int old = pool->maxThreadCount();
  QSemaphore entered, release;
  bool open = false;
  Gate() { pool->setMaxThreadCount(1); pool->start([this] {entered.release(); release.acquire();}); }
  void unblock() { if (!open) {open=true; release.release();} }
  ~Gate() {unblock(); pool->waitForDone(); pool->setMaxThreadCount(old);}
};
}
class AccentTest : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() { QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy)); }
  void decodeAndCache() {
    Server s; QVERIFY(s.server.listen(QHostAddress::LocalHost)); QVERIFY(!s.red.isEmpty());
    PlayerAccentService service;
    service.updateForCover(s.url("red"));
    QTRY_COMPARE(service.accentColor(),QColor(160,20,20).lighter(115));
    service.updateForCover({}); QCOMPARE(service.accentColor(),QColor("#7C4DFF"));
    service.updateForCover(s.url("red")); QCOMPARE(service.accentColor(),QColor(160,20,20).lighter(115));
    QCOMPARE(s.requests,1);
  }
  void resolvesSizeInAbsoluteCoverUrl() {
    Server s;
    QVERIFY(s.server.listen(QHostAddress::LocalHost));
    for (const auto &path : {QStringLiteral("cover/%%"), QStringLiteral("cover/%25%25")}) {
      PlayerAccentService service;
      service.updateForCover(s.url(path));
      QTRY_COMPARE(s.requestedPath, QByteArray("/cover/100x100"));
      QTRY_COMPARE(service.accentColor(), QColor(20, 160, 20).lighter(115));
    }
  }
  void resolvesCoverUrlPreservingEscapedDelimiters() {
    const QString size = QStringLiteral("200x200");
    const QString url = QStringLiteral("avatars.yandex.net/get-cover/a%2Fb/%%?key=x%26y");
    const auto expected = QByteArray("https://avatars.yandex.net/get-cover/a%2Fb/200x200?key=x%26y");
    QCOMPARE(CoverArtUrl::resolve(url, size).toEncoded(), expected);
    QCOMPARE(CoverArtUrl::resolve(QStringLiteral("//") + url, size).toEncoded(), expected);
    QCOMPARE(CoverArtUrl::resolve(QStringLiteral("https://") + url, size).toEncoded(), expected);
    QCOMPARE(CoverArtUrl::resolve(QStringLiteral("/get-cover/%%"), size).toEncoded(),
             QByteArray("https://avatars.mds.yandex.net/get-cover/200x200"));
    QVERIFY(CoverArtUrl::resolve(QStringLiteral("file:///cover.png"), size).isEmpty());
  }
  void usesNeutralColorsForMonochromeCovers() {
    Server s;
    QVERIFY(s.server.listen(QHostAddress::LocalHost));
    PlayerAccentService service;
    service.updateForCover(s.url("red"));
    QTRY_COMPARE(service.accentColor(), QColor(160, 20, 20).lighter(115));
    service.updateForCover(s.url("black"));
    QTRY_COMPARE(service.accentColor(), QColor(Qt::black));
    service.updateForCover(s.url("white"));
    QTRY_COMPARE(service.accentColor(), QColor(Qt::white));
  }
  void clearsPreviousAccentOnFailure() {
    Server s;
    QVERIFY(s.server.listen(QHostAddress::LocalHost));
    PlayerAccentService service;
    for (const auto &path : {QStringLiteral("missing"), QStringLiteral("invalid")}) {
      service.updateForCover(s.url("red"));
      QTRY_COMPARE(service.accentColor(), QColor(160, 20, 20).lighter(115));
      service.updateForCover(s.url(path));
      QTRY_COMPARE(service.accentColor(), QColor("#7C4DFF"));
    }
  }
  void coalescesAndRejectsLateColor() {
    Server s; QVERIFY(s.server.listen(QHostAddress::LocalHost));
    PlayerAccentService service; QSignalSpy spy(&service,&PlayerAccentService::accentColorChanged);
    Gate gate; QVERIFY(gate.entered.tryAcquire(1,3000));
    service.updateForCover(s.url("red")); QTRY_COMPARE(s.requests,1);
    QTRY_VERIFY(service.findChildren<QNetworkReply *>().isEmpty());
    service.updateForCover(s.url("invalid")); service.updateForCover(s.url("green"));
    QCOMPARE(s.requests,1); QCOMPARE(spy.size(),0);
    gate.unblock();
    QTRY_COMPARE(service.accentColor(),QColor(20,160,20).lighter(115));
    QCOMPARE(s.requests,2); QCOMPARE(spy.size(),1);
  }
  void destructionWhileQueued() {
    Server s; QVERIFY(s.server.listen(QHostAddress::LocalHost));
    Gate gate; QVERIFY(gate.entered.tryAcquire(1,3000));
    { PlayerAccentService service; service.updateForCover(s.url("red"));
      QTRY_COMPARE(s.requests,1); QTRY_VERIFY(service.findChildren<QNetworkReply *>().isEmpty()); }
    gate.unblock();
  }
};
QTEST_GUILESS_MAIN(AccentTest)
#include "tst_player_accent.moc"
