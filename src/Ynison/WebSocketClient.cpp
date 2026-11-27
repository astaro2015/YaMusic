#include "WebSocketClient.h"
#include "WebSocketFrame.h"
#include <QPointer>
#include <QList>
#include <QTimer>
#include <utility>

#include <QCryptographicHash>
#include <QHash>
#include <QHostAddress>
#include <QRandomGenerator>
#include <QSslSocket>
#include <QUrl>

#include <QtEndian>

namespace {

// RFC 6455 opcodes.
constexpr quint8 OpContinuation = 0x0;
constexpr quint8 OpText = 0x1;
constexpr quint8 OpBinary = 0x2;
constexpr quint8 OpClose = 0x8;
constexpr quint8 OpPing = 0x9;
constexpr quint8 OpPong = 0xA;

QByteArray randomMask() {
  QByteArray mask(4, Qt::Uninitialized);
  for (int i = 0; i < 4; ++i)
    mask[i] = static_cast<char>(QRandomGenerator::global()->generate() & 0xFF);
  return mask;
}

QByteArray applyMask(const QByteArray &payload, const QByteArray &mask) {
  QByteArray result = payload;
  for (int i = 0; i < result.size(); ++i)
    result[i] = result[i] ^ mask[i % 4];
  return result;
}

} // namespace

WebSocketClient::WebSocketClient(QObject *parent)
    : QObject(parent), m_socket(new QSslSocket(this)) {
  connect(m_socket, &QSslSocket::encrypted, this, [this]() {
    // Рукопожатие отправляется вручную после установления TCP+TLS,
    // потому что QSslSocket не знает про WebSocket Upgrade.
    const QUrl url(m_url);
    const QString host =
        url.host() + (url.port() > 0 ? QStringLiteral(":%1").arg(url.port()) : QString());

    // Случайный nonce для Sec-WebSocket-Accept.
    QByteArray nonce(16, Qt::Uninitialized);
    for (int i = 0; i < nonce.size(); ++i)
      nonce[i] = static_cast<char>(QRandomGenerator::global()->generate() & 0xFF);
    const QByteArray key = nonce.toBase64();
    m_expectedAccept=QCryptographicHash::hash(key+"258EAFA5-E914-47DA-95CA-C5AB0DC85B11",QCryptographicHash::Sha1).toBase64();

    QByteArray request;
    auto target=url.path(QUrl::FullyEncoded).toUtf8();
    if(target.isEmpty())target="/";
    if(url.hasQuery())target+="?"+url.query(QUrl::FullyEncoded).toUtf8();
    request += "GET " + target + " HTTP/1.1\r\n";
    request += "Host: " + host.toUtf8() + "\r\n";
    request += "Upgrade: websocket\r\n";
    request += "Connection: Upgrade\r\n";
    request += "Sec-WebSocket-Key: " + key + "\r\n";
    request += "Sec-WebSocket-Version: 13\r\n";

    for (auto it = m_headers.constBegin(); it != m_headers.constEnd(); ++it) {
      request += it.key() + ": " + it.value() + "\r\n";
    }

    request += "\r\n";
    QPointer<WebSocketClient> guard(this);
    const auto written=m_socket->write(request);
    if(guard&&written!=request.size())fail("WebSocket handshake write failed");
  });

  m_socket->setReadBufferSize(WsFrame::maxMessage+WsFrame::maxHeader+16);
  connect(m_socket, &QSslSocket::readyRead, this, &WebSocketClient::handleReadyRead);
  connect(m_socket, &QSslSocket::disconnected, this, [this]() {
    m_handshakeDone = false;
    emit disconnected();
  });

  connect(m_socket, &QSslSocket::errorOccurred, this, [this](QSslSocket::SocketError) {
    if (!m_handshakeDone) {
      emit errorOccurred(m_socket->errorString());
    }
  });
}

WebSocketClient::~WebSocketClient() = default;

bool WebSocketClient::isConnected() const {
  return m_handshakeDone && m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

void WebSocketClient::open(const QString &url,
                           const QHash<QByteArray, QByteArray> &headers) {
  if (m_socket->state()!=QAbstractSocket::UnconnectedState)
    return;

  ++m_generation;
  m_url = url;
  m_headers = headers;
  m_incoming.clear();
  m_expectedAccept.clear();
  m_handshakeDone = false;
  m_closing = false;
  m_fragment.clear();
  m_fragmentOpcode = 0;

  const QUrl parsed(url);
  if(!parsed.isValid() || parsed.scheme()!="wss" || parsed.host().isEmpty()){fail("Invalid WebSocket URL");return;}
  QPointer<WebSocketClient> guard(this);
  m_socket->connectToHostEncrypted(parsed.host(), parsed.port(443));
  if(!guard)return;
  QTimer::singleShot(15000,this,[this,generation=m_generation]{
    if(generation==m_generation && !m_handshakeDone && m_socket->state()!=QAbstractSocket::UnconnectedState)fail("WebSocket handshake timeout");
  });
}

void WebSocketClient::close() {
  if (!isConnected()) {
    m_socket->abort();
    return;
  }
  if(m_closing)return;
  m_closing = true;
  QPointer<WebSocketClient> guard(this);
  sendFrame(OpClose, QByteArray());
  if(guard) QTimer::singleShot(2000,this,[this,generation=m_generation]{
    if(generation==m_generation && m_closing && isConnected())m_socket->abort();
  });
}

void WebSocketClient::abort() {
  m_socket->abort();
}

void WebSocketClient::sendText(const QString &message) {
  if (!isConnected()||m_closing)
    return;
  sendFrame(OpText, message.toUtf8());
}

void WebSocketClient::sendPing() {
  if (!isConnected()||m_closing)
    return;
  sendFrame(OpPing, QByteArray());
}

void WebSocketClient::handleReadyRead() {
  constexpr qsizetype limit=WsFrame::maxMessage+WsFrame::maxHeader+16;
  QPointer<WebSocketClient> guard(this);
  const auto generation=m_generation;
  // Read in bounded chunks so a batch of several valid frames cannot be
  // rejected merely because the previous frame was almost full.
  while(m_socket->bytesAvailable()>0){
    if(m_incoming.size()>=limit){fail("WebSocket receive buffer limit");return;}
    auto chunk=m_socket->read(qMin<qint64>(64*1024,limit-m_incoming.size()));
    if(chunk.isEmpty())return;
    m_incoming.append(chunk);
    if(!m_handshakeDone){
      const auto end=m_incoming.indexOf("\r\n\r\n");
      if(end<0){if(m_incoming.size()>qsizetype(WsFrame::maxHeader)+3){fail("WebSocket handshake too large");return;}continue;}
      if(end>qsizetype(WsFrame::maxHeader)){fail("WebSocket handshake too large");return;}
      QByteArray offered;
      for(auto it=m_headers.cbegin();it!=m_headers.cend();++it)
        if(it.key().toLower()=="sec-websocket-protocol")offered=it.value();
      if(!WsFrame::validHandshake({m_incoming.constData(),size_t(end)},
           {m_expectedAccept.constData(),size_t(m_expectedAccept.size())},
           {offered.constData(),size_t(offered.size())})){
        fail("Invalid WebSocket handshake");return;
      }
      m_incoming.remove(0,end+4);m_handshakeDone=true;
      emit connected();if(!guard||generation!=m_generation||!isConnected())return;
    }
    processFrames();
    if(!guard||generation!=m_generation||!isConnected())return;
  }
}

void WebSocketClient::processFrames() {
  const auto generation=m_generation;
  while(isConnected()){
    WsFrame::Frame f;
    const auto result=WsFrame::parse({m_incoming.constData(),size_t(m_incoming.size())},f);
    if(result==WsFrame::Status::incomplete)return;
    if(result==WsFrame::Status::invalid||!WsFrame::validSequence(m_fragmentOpcode,size_t(m_fragment.size()),f)){
      fail("Invalid WebSocket frame or message limit");return;
    }
    QByteArray payload=m_incoming.mid(qsizetype(f.offset),qsizetype(f.length));
    m_incoming.remove(0,qsizetype(f.offset+f.length));
    QPointer<WebSocketClient> guard(this);
    switch(f.opcode){
    case OpText: case OpBinary: case OpContinuation: {
      if(m_closing)break;
      if(f.opcode!=OpContinuation){m_fragmentOpcode=quint8(f.opcode);m_fragment.clear();}
      m_fragment.append(payload);
      if(!f.fin)break;
      auto message=std::move(m_fragment);m_fragment.clear();m_fragmentOpcode=0;
      // Ynison uses JSON text (also tolerate UTF-8 JSON in binary frames as before).
      if(!WsFrame::utf8({message.constData(),size_t(message.size())})){fail("Invalid WebSocket UTF-8");return;}
      emit textMessageReceived(QString::fromUtf8(message));break;
    }
    case OpPing: sendFrame(OpPong,payload);break;
    case OpPong: emit pongReceived();break;
    case OpClose:
      if(!WsFrame::validClose({payload.constData(),size_t(payload.size())})){fail("Invalid WebSocket close");return;}
      if(!m_closing){m_closing=true;sendFrame(OpClose,payload);if(!guard)return;}
      m_socket->disconnectFromHost();return;
    }
    if(!guard||generation!=m_generation)return;
  }
}

void WebSocketClient::sendFrame(quint8 opcode, const QByteArray &payload) {
  if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
    return;

  QByteArray frame;
  frame.append(static_cast<char>(0x80 | opcode));

  constexpr qint64 sendLimit=WsFrame::maxMessage+14;
  if(payload.size()>qsizetype(WsFrame::maxMessage) || m_socket->bytesToWrite()>sendLimit-14-payload.size()){fail("WebSocket send buffer limit");return;}
  const auto len = payload.size();
  if (len < 126) {
    frame.append(static_cast<char>(0x80 | len));
  } else if (len < 65536) {
    frame.append(static_cast<char>(0x80 | 126));
    const quint16 big = qToBigEndian<quint16>(static_cast<quint16>(len));
    frame.append(reinterpret_cast<const char *>(&big), 2);
  } else {
    frame.append(static_cast<char>(0x80 | 127));
    const quint64 big = qToBigEndian<quint64>(static_cast<quint64>(len));
    frame.append(reinterpret_cast<const char *>(&big), 8);
  }

  const QByteArray mask = randomMask();
  frame.append(mask);
  frame.append(applyMask(payload, mask));

  QPointer<WebSocketClient> guard(this);
  const auto written=m_socket->write(frame);
  if(guard&&written!=frame.size())fail("WebSocket frame write failed");
}

void WebSocketClient::fail(const QString &message) {
  m_handshakeDone = false;
  m_incoming.clear();m_fragment.clear();m_fragmentOpcode=0;
  QPointer<WebSocketClient> guard(this);
  m_socket->abort();
  if(guard)emit errorOccurred(message);
}