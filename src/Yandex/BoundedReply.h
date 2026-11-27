#pragma once
#include "../Core/ByteBudget.h"
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QDeadlineTimer>
#include <QVariant>
#include <optional>

// Reservations cover logical payload and one consumer copy, not Qt/TLS RSS.
inline ByteBudget &wholeReplyBudget() {
  static ByteBudget budget(512ULL*1024*1024);
  return budget;
}
inline bool boundedReplyRejected(QNetworkReply *reply) {
  const auto cap=reply->property("yamusicWholeReplyCap");
  if(!cap.isValid())return false;
  const auto limit=cap.toLongLong();
  const auto consumed=reply->property("yamusicWholeReplyConsumed").toLongLong();
  return reply->property("yamusicWholeReplyRejected").toBool() || limit<=0 ||
    consumed<0 || consumed>limit || reply->bytesAvailable()>limit-consumed ||
    reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>limit;
}
inline QNetworkReply::NetworkError boundedReplyError(QNetworkReply *reply) {
  return boundedReplyRejected(reply) ? QNetworkReply::UnknownContentError : reply->error();
}
inline QByteArray boundedReadAll(QNetworkReply *reply) {
  if(boundedReplyRejected(reply)){reply->setProperty("yamusicWholeReplyRejected",true);return {};}
  const auto cap=reply->property("yamusicWholeReplyCap");
  if(!cap.isValid())return reply->readAll();
  const auto limit=cap.toLongLong();
  const auto consumed=reply->property("yamusicWholeReplyConsumed").toLongLong();
  const auto remaining=limit-consumed;
  auto bytes=reply->read(remaining+1);
  if(bytes.size()>remaining){
    reply->setProperty("yamusicWholeReplyRejected",true);return {};
  }
  reply->setProperty("yamusicWholeReplyConsumed",consumed+bytes.size());
  if(boundedReplyRejected(reply)){
    reply->setProperty("yamusicWholeReplyRejected",true);return {};
  }
  return bytes;
}
// Whole-body consumer: require an installed cap, successful final HTTP status
// and recheck after reading the final chunk. No partial payload may escape.
inline std::optional<QByteArray> boundedSuccessfulBody(QNetworkReply *reply) {
  if(!reply->isFinished() || !reply->property("yamusicWholeReplyCap").isValid() ||
     boundedReplyError(reply)!=QNetworkReply::NoError ||
     reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) return std::nullopt;
  auto body=boundedReadAll(reply);
  if(boundedReplyError(reply)!=QNetworkReply::NoError) return std::nullopt;
  return body;
}
inline QNetworkReply *boundedReply(QNetworkReply *reply, qint64 limit=32LL*1024*1024, int deadlineMs=120000) {
  constexpr qint64 maxLimit=64LL*1024*1024;
  if(reply->property("yamusicWholeReplyCap").isValid())return reply;
  reply->setProperty("yamusicWholeReplyCap",limit);
  reply->setProperty("yamusicWholeReplyConsumed",qint64(0));
  auto lease=limit>0 && limit<=maxLimit ? wholeReplyBudget().acquire(static_cast<std::size_t>(2*(limit+1))) : nullptr;
  if(lease) {
    QObject::connect(reply,&QObject::destroyed,[lease](){});
    reply->setReadBufferSize(limit+1);
  } else {
    reply->setReadBufferSize(1);
    reply->setProperty("yamusicWholeReplyRejected",true);
  }
  // A queued timer event can arrive after finished when the owner is busy.
  // Already-finished replies are validated for size, not retroactively timed.
  const bool timed = !reply->isFinished();
  const QDeadlineTimer deadline(qMax(0,deadlineMs),Qt::PreciseTimer);
  const auto check=[reply, timed, deadline](){
    if(timed && deadline.hasExpired())
      reply->setProperty("yamusicWholeReplyRejected",true);
    if(!boundedReplyRejected(reply))return;
    reply->setProperty("yamusicWholeReplyRejected",true);
    if(reply->isRunning())reply->abort();
  };
  QObject::connect(reply,&QNetworkReply::metaDataChanged,reply,check);
  QObject::connect(reply,&QNetworkReply::readyRead,reply,check);
  QObject::connect(reply,&QNetworkReply::finished,reply,check);
  if(boundedReplyRejected(reply))reply->setProperty("yamusicWholeReplyRejected",true);
  QTimer::singleShot(0,reply,[reply,check](){if(reply->isRunning())check();});
  QTimer::singleShot(qMax(0,deadlineMs),Qt::PreciseTimer,reply,[reply](){if(reply->isRunning()){
    reply->setProperty("yamusicWholeReplyRejected",true);reply->abort();
  }});
  return reply;
}
