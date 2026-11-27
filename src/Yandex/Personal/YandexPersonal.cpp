#include "../BoundedReply.h"
#include "YandexPersonal.h"
#include "../Auth/YandexAuth.h"
#include "../Parsers.h"
#include "../YandexClient.h"
#include "../ReplySlot.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QSet>

YandexPersonal::YandexPersonal(YandexAuth *auth, QObject *parent)
    : QObject(parent), m_auth(auth), m_yandexClient(new YandexClient(this)) {
  Q_ASSERT(m_auth);
}

void YandexPersonal::loadMyWave() {
  loadMyWaveInternal({});
}

void YandexPersonal::loadMoreMyWave(const QString &queueTrackId) {
  const QString trackId = queueTrackId.trimmed();
  if (trackId.isEmpty()) {
    emit errorOccurred("Идентификатор последнего трека для продолжения Wave не задан");
    return;
  }

  loadMyWaveInternal(trackId);
}

void YandexPersonal::sendMyWaveFeedback(const QString &event, const QString &trackId,
                                         const QString &batchId, qint64 totalPlayedSeconds) {
  if (!m_auth->isAuthenticated()) {
    emit feedbackError("Токен Яндекс Музыки не установлен");
    return;
  }

  const QString type = event.trimmed();
  const QString id = trackId.trimmed();
  const QString batch = batchId.trimmed();
  if (type.isEmpty()) return;
  if (id.isEmpty()) {
    emit feedbackError("Для feedback не указан trackId");
    return;
  }
  if (batch.isEmpty()) {
    emit feedbackError("Для feedback не указан batchId");
    return;
  }
  if (type != "trackStarted" && type != "trackFinished" && type != "skip" && type != "dislike"
      && type != "undislike") {
    emit feedbackError("Неподдерживаемый тип feedback");
    return;
  }

  m_yandexClient->setToken(m_auth->token());
  QJsonObject body;
  body.insert("type", type);
  body.insert("timestamp", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
  body.insert("trackId", id);
  if (type == "trackFinished" || type == "skip") {
    body.insert("totalPlayedSeconds", qMax(0LL, totalPlayedSeconds));
  }

  QUrlQuery query;
  query.addQueryItem(QStringLiteral("batch-id"), batch);

  const QString path =
      "/rotor/station/user:onyourwave/feedback?" + query.toString(QUrl::FullyEncoded);
  QNetworkReply *reply = m_yandexClient->post(path, body);

  if (reply == nullptr) {
    emit feedbackError("Не удалось создать запрос feedback");
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply, type]() {
    const QByteArray response = boundedReadAll(reply);
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      QString message = reply->errorString();
      if (!response.isEmpty()) message += " | " + QString::fromUtf8(response);
      emit feedbackError(message);
      reply->deleteLater();
      return;
    }

    emit feedbackSent(type);
    reply->deleteLater();
  });
}

void YandexPersonal::cancelMyWave() {
  ReplySlot::cancel(m_waveReply);
}

void YandexPersonal::loadMyWaveInternal(const QString &queueTrackId) {
  cancelMyWave();

  if (!m_auth->isAuthenticated()) {
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  m_yandexClient->setToken(m_auth->token());
  QUrlQuery query;
  query.addQueryItem("settings2", "true");
  if (!queueTrackId.isEmpty()) {
    query.addQueryItem("queue", queueTrackId);
  }

  const QString path =
      "/rotor/station/user:onyourwave/tracks?" + query.toString(QUrl::FullyEncoded);
  QNetworkReply *reply = m_yandexClient->get(path);

  if (reply == nullptr) {
    emit errorOccurred("Не удалось создать запрос My Wave");
    return;
  }

  m_waveReply = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply, queueTrackId]() {
    if (reply != m_waveReply) { reply->deleteLater(); return; }
    m_waveReply.clear();
    auto fail = [&](const QString &msg) {
      emit errorOccurred(msg);
      reply->deleteLater();
    };

    const QByteArray data = boundedReadAll(reply);
    if (boundedReplyError(reply) != QNetworkReply::NoError) return fail(reply->errorString());
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
      return fail("Некорректный ответ My Wave");
    const QJsonObject result = unwrapResult(document);
    if (result.isEmpty()) return fail("Ответ My Wave пуст");
    const QString batchId = result.value("batchId").toString().trimmed();
    if (batchId.isEmpty()) return fail("В ответе My Wave отсутствует batchId");
    const QJsonArray sequence = result.value("sequence").toArray();
    if (sequence.isEmpty()) {
      const QString message = queueTrackId.isEmpty()
                                  ? "Яндекс Музыка не вернула первую партию My Wave"
                                  : "Яндекс Музыка не вернула следующую партию My Wave";
      return fail(message);
    }

    QList<Track> tracks;
    QSet<QString> seen;
    for (const QJsonValue &value : sequence) {
      if (!value.isObject()) continue;
      const QJsonObject item = value.toObject();
      const QJsonObject trackObject = item.value("track").toObject();
      if (trackObject.isEmpty()) continue;
      const QString type = item.value("type").toString();
      if (!type.isEmpty() && type != "track") continue;
      const Track track = parseTrack(trackObject);
      if (!track.id.isEmpty() && !seen.contains(track.id)) {
        seen.insert(track.id);
        tracks.append(track);
      }
    }

    if (tracks.isEmpty()) return fail("В ответе My Wave нет корректных треков");
    emit myWaveReceived(tracks, batchId);
    reply->deleteLater();
  });
}

Track YandexPersonal::parseTrack(const QJsonObject &object) const {
  return ::parseTrack(object);
}
