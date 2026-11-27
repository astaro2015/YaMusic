#include "../src/Player/StreamProxy.h"
#include "../src/Player/PlayerService.h"
#include <QDataStream>
#include <QGuiApplication>
#include <QCoreApplication>
#include <memory>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QUrl>
#include <future>
#include <chrono>

namespace {
// Actual Qt HTTP transport over loopback. No Yandex, credentials or internet.
class HttpFixture : public QObject {
public:
  HttpFixture() {
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    connect(&server, &QTcpServer::newConnection, this, [this]() {
      socket = server.nextPendingConnection();
      connect(socket.data(), &QTcpSocket::readyRead, this, [this]() {
        if (socket) request += socket->readAll();
      });
      if (socket) request += socket->readAll();
    });
  }
  bool listen() { return server.listen(QHostAddress::LocalHost, 0); }
  QNetworkReply *get() {
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/audio").arg(server.serverPort())));
    req.setRawHeader("Accept-Encoding", "identity");
    req.setTransferTimeout(5000);
    return manager.get(req);
  }
  bool requested() const { return socket && request.contains("\r\n\r\n"); }
  void send(const QByteArray &bytes, bool close = false) {
    Q_ASSERT(socket);
    socket->write(bytes);
    if (close) socket->disconnectFromHost();
    else socket->flush();
  }
  static QByteArray header(qint64 length, int status = 200) {
    return "HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK\r\n" : " Error\r\n")
        + "Content-Type: application/octet-stream\r\nContent-Length: " + QByteArray::number(length)
        + "\r\nConnection: close\r\n\r\n";
  }
  QTcpServer server;
  QNetworkAccessManager manager;
  QPointer<QTcpSocket> socket;
  QByteArray request;
};
QByteArray mp3(qsizetype size) {
  QByteArray a(size, '\0');
  a.replace(0, 4, QByteArray::fromHex("fffb9064"));
  return a;
}
QByteArray be32(quint32 n) {
  QByteArray a(4, '\0');
  for (int i = 3; i >= 0; --i) { a[i] = char(n & 255); n >>= 8; }
  return a;
}
QByteArray box(const QByteArray &type, const QByteArray &body) {
  return be32(quint32(body.size() + 8)) + type + body;
}
QByteArray flacMp4() {
  const auto entry = box("fLaC", QByteArray(28, '\0') + box("dfLa", QByteArray(4, '\0')));
  const auto stsd = box("stsd", be32(0) + be32(1) + entry);
  const auto track = box("trak", box("mdia", box("hdlr", QByteArray(8, '\0') + "soun")
      + box("minf", box("stbl", stsd))));
  return box("ftyp", "isom") + box("moov", track) + box("mdat", QByteArray(300 * 1024, 'x'));
}
class ReadableProxy : public StreamProxy {
public:
  using StreamProxy::readData;
};
}

class StreamProxyTest : public QObject {
  Q_OBJECT
private slots:
  void smallComplete() {
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    proxy.setReply(server.get(), "mp3");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = mp3(512);
    server.send(HttpFixture::header(body.size()) + body, true);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QCOMPARE(error.count(), 0);
    QVERIFY(proxy.isPrimed());
    QCOMPARE(proxy.completedAudio().bytes,body);
    QCOMPARE(proxy.size(), qint64(body.size()));
    QCOMPARE(proxy.bytesAvailable(), qint64(body.size()));
    QCOMPARE(proxy.readAll(), body);
    QVERIFY(proxy.atEnd());
    QVERIFY(proxy.seek(0));
    QCOMPARE(proxy.read(4), body.left(4));
  }
  void snapshotKeepsReservationAfterAbort() {
    const auto baseline = audioBufferBudget().used();
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady);
    proxy.setReply(server.get(), "mp3");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = mp3(512);
    server.send(HttpFixture::header(body.size()) + body, true);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QCOMPARE(audioBufferBudget().used(), baseline + audioStreamReservation);
    {
      const auto snapshot = proxy.completedAudio();
      QCOMPARE(snapshot.bytes, body);
      proxy.abort();
      QCOMPARE(audioBufferBudget().used(), baseline + audioStreamReservation);
      QVERIFY(proxy.completedAudio().bytes.isEmpty());
      QCOMPARE(snapshot.bytes, body);
    }
    QCOMPARE(audioBufferBudget().used(), baseline);
  }
  void abortDuringReadySuppressesStaleInfo() {
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy info(&proxy, &StreamProxy::audioInfoAvailable);
    connect(&proxy, &StreamProxy::validatedReady, &proxy, [&proxy]() { proxy.abort(); });
    proxy.setReply(server.get(), "mp3");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = mp3(512);
    server.send(HttpFixture::header(body.size()) + body, true);
    QTRY_COMPARE_WITH_TIMEOUT(proxy.size(), 0LL, 3000);
    QVERIFY(!proxy.isPrimed()); QCOMPARE(info.count(), 0);
  }
  void partialAndSeek() {
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    proxy.setReply(server.get(), "mp3");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = mp3(350 * 1024);
    const int first = 270 * 1024;
    server.send(HttpFixture::header(body.size()) + body.left(first));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(proxy.bytesAvailable(), qint64(first), 3000);
    QCOMPARE(proxy.size(), qint64(body.size()));
    QVERIFY(proxy.completedAudio().bytes.isEmpty());
    QVERIFY(!proxy.atEnd());
    QVERIFY(!proxy.seek(first + 1));
    QVERIFY(proxy.seek(100));
    QCOMPARE(proxy.read(17), body.mid(100, 17));
    server.send(body.mid(first), true);
    QTRY_COMPARE_WITH_TIMEOUT(proxy.bytesAvailable(), qint64(body.size() - 117), 3000);
    QVERIFY(proxy.seek(body.size()));
    QTRY_VERIFY_WITH_TIMEOUT(proxy.atEnd(), 3000);
    QCOMPARE(proxy.completedAudio().bytes,body);
    proxy.abort();QVERIFY(proxy.completedAudio().bytes.isEmpty());
    QCOMPARE(ready.count(), 1);
    QCOMPARE(error.count(), 0);
  }
  void mp4WaitsForComplete() {
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    proxy.setReply(server.get(), "flac-mp4");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = flacMp4();
    const int first = 270 * 1024;
    server.send(HttpFixture::header(body.size()) + body.left(first));
    QTRY_COMPARE_WITH_TIMEOUT(proxy.bytesAvailable(), qint64(first), 3000);
    QVERIFY(!proxy.isPrimed());
    QCOMPARE(ready.count(), 0);
    server.send(body.mid(first), true);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QVERIFY(proxy.isPrimed());
    QCOMPARE(error.count(), 0);
    QCOMPARE(proxy.readAll(), body);
  }
  void failures_data() {
    QTest::addColumn<QByteArray>("response");
    QTest::addColumn<QString>("codec");
    QTest::newRow("truncated-length") << (HttpFixture::header(2000) + mp3(512)) << QString("mp3");
    QTest::newRow("http-404") << (HttpFixture::header(3,404) + "bad") << QString("mp3");
    QTest::newRow("empty") << HttpFixture::header(0) << QString("mp3");
    QTest::newRow("html-as-flac") << (HttpFixture::header(12) + "<html>bad!!!") << QString("flac");
    QTest::newRow("invalid-mp4") << (HttpFixture::header(8) + "bad data") << QString("flac-mp4");
    QTest::newRow("oversize-header") << HttpFixture::header(256LL * 1024 * 1024 + 1) << QString("mp3");
  }
  void failures() {
    QFETCH(QByteArray, response); QFETCH(QString, codec);
    HttpFixture server; QVERIFY(server.listen());
    StreamProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    proxy.setReply(server.get(), codec);
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    server.send(response, true);
    QTRY_COMPARE_WITH_TIMEOUT(error.count(), 1, 5000);
    QTest::qWait(50);
    QCOMPARE(ready.count(), 0);
    QCOMPARE(error.count(), 1);
    QVERIFY(!proxy.isPrimed());
  }
  void alreadyFinishedReply() {
    HttpFixture server; QVERIFY(server.listen());
    auto *reply = server.get();
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto body = mp3(512);
    server.send(HttpFixture::header(body.size()) + body, true);
    QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), 3000);
    StreamProxy proxy;
    proxy.setReply(reply, "mp3");
    // Connect after setReply as PlaybackController does.
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QCOMPARE(error.count(), 0);
    QCOMPARE(proxy.readAll(), body);
  }
  // Explicit hardware/backend acceptance test. Ordinary offline CTest does not
  // require an available sound device; enable with YAMUSIC_AUDIO_INTEGRATION=1.
  void realBackendDetachAndCrossfade() {
    if (qgetenv("YAMUSIC_AUDIO_INTEGRATION") != "1") QSKIP("Enable YAMUSIC_AUDIO_INTEGRATION=1 for Qt audio backend acceptance");
    QVERIFY2(!QMediaDevices::defaultAudioOutput().isNull(), "No default audio output available");
    QByteArray wav;
    QDataStream out(&wav, QIODevice::WriteOnly); out.setByteOrder(QDataStream::LittleEndian);
    constexpr int bytes = 48000*2*12;
    out.writeRawData("RIFF",4); out << quint32(bytes+36);
    out.writeRawData("WAVEfmt ",8); out << quint32(16) << quint16(1) << quint16(1)
      << quint32(48000) << quint32(96000) << quint16(2) << quint16(16);
    out.writeRawData("data",4); out << quint32(bytes);
    const QByteArray silence(bytes, '\0'); out.writeRawData(silence.constData(),silence.size());
    for (bool seek : {false,true}) {
      HttpFixture first, second;
      QVERIFY(first.listen()); QVERIFY(second.listen());
      auto a=std::make_unique<StreamProxy>(), b=std::make_unique<StreamProxy>();
      a->setReply(first.get()); b->setReply(second.get());
      QTRY_VERIFY_WITH_TIMEOUT(first.requested() && second.requested(),3000);
      first.send(HttpFixture::header(wav.size())+wav,true);
      second.send(HttpFixture::header(wav.size())+wav,true);
      QTRY_VERIFY_WITH_TIMEOUT(!a->completedAudio().bytes.isEmpty() && !b->completedAudio().bytes.isEmpty(),5000);
      PlayerService player(nullptr,false); player.setCrossfadeMs(4000); player.setVolume(0.0f);
      connect(&player,&PlayerService::sourceAboutToBeDetached,&player,[](QIODevice *device){
        if(auto *proxy=qobject_cast<StreamProxy *>(device)) proxy->abort();
      });
      QSignalSpy error(&player,&PlayerService::errorOccurred);
      player.playDevice(a.get());
      QTRY_VERIFY_WITH_TIMEOUT(player.isPlaying() && player.position()>0,5000);
      player.playDeviceFading(b.get()); QVERIFY(player.isCrossfading());
      QTRY_VERIFY_WITH_TIMEOUT(player.position()>0,5000);
      if(seek) player.seek(2000); else player.pause();
      QVERIFY(!player.isCrossfading()); QVERIFY(!player.usesDevice(a.get()));
      a.reset(); // Same deletion boundary as releaseStaleProxies in production.
      QTest::qWait(50);
      player.stop(); QVERIFY(!player.usesDevice(b.get())); b.reset();
      QTest::qWait(50);
      QCOMPARE(error.count(),0);
    }
  }
  void abortWakesReader() {
    HttpFixture server; QVERIFY(server.listen());
    ReadableProxy proxy;
    QSignalSpy ready(&proxy, &StreamProxy::validatedReady), error(&proxy, &StreamProxy::networkError);
    proxy.setReply(server.get(), "mp3");
    QTRY_VERIFY_WITH_TIMEOUT(server.requested(), 3000);
    const auto first = mp3(270 * 1024);
    server.send(HttpFixture::header(first.size() + 4096) + first);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(proxy.bytesAvailable(), qint64(first.size()), 3000);
    QVERIFY(proxy.seek(first.size()));
    auto reader = std::async(std::launch::async, [&proxy]() { char byte; return proxy.readData(&byte, 1); });
    QTest::qWait(50);
    const bool waiting = reader.wait_for(std::chrono::milliseconds(0)) == std::future_status::timeout;
    proxy.abort(); // Do this even if waiting check fails, so the test cannot leak the reader.
    QVERIFY(waiting);
    QVERIFY(reader.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    QCOMPARE(reader.get(), qint64(0));
    QTest::qWait(50);
    QCOMPARE(error.count(), 0);
    QVERIFY(!proxy.isPrimed());
  }
};
int main(int argc, char **argv) {
  // Preserve headless HTTP tests, but initialize the real multimedia GUI
  // environment when the owner explicitly requests hardware acceptance.
  if (qgetenv("YAMUSIC_AUDIO_INTEGRATION") == "1") {
    QGuiApplication app(argc, argv); StreamProxyTest test; return QTest::qExec(&test, argc, argv);
  }
  QCoreApplication app(argc, argv); StreamProxyTest test; return QTest::qExec(&test, argc, argv);
}
#include "tst_stream_proxy.moc"
