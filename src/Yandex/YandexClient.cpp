#include "YandexClient.h"
#include "ReplySlot.h"
#include "BoundedReply.h"
#include "Catalog/AiLabelProbe.h"
#include "Catalog/AiCredits.h"

#include "AccountParser.h"
#include "Catalog/SearchParser.h"
#include "Parsers.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

namespace {
constexpr auto YandexApiBaseUrl = "https://api.music.yandex.net";
}

// TODO(YM-2241): вынести общий разбор ответа (сетевая ошибка + JSON) в один колбэк.
YandexClient::YandexClient(QObject *parent) : QObject(parent) {}

void YandexClient::setToken(const QString &token) {
  m_token = token.trimmed();
}

bool YandexClient::hasToken() const {
  return !m_token.isEmpty();
}

QNetworkRequest YandexClient::createRequest(
    const QString &path) const {
  QUrl url;

  if (path.startsWith("http://") ||
      path.startsWith("https://")) {
    url = QUrl(path);
  } else {
    url = QUrl(
        QString(YandexApiBaseUrl) + path);
  }

  QNetworkRequest request{url};
  request.setTransferTimeout(30000);

  request.setHeader(
      QNetworkRequest::ContentTypeHeader,
      "application/json");

  request.setAttribute(
      QNetworkRequest::Http2AllowedAttribute,
      false);

  if (hasToken()) {
    request.setRawHeader(
        "Authorization",
        QByteArray("OAuth ") +
            m_token.toUtf8());
  }

  request.setRawHeader(
      "X-Yandex-Music-Client",
      "YandexMusicAndroid/24023621");

  return request;
}

QNetworkReply *YandexClient::get(
    const QString &path) {
  return boundedReply(m_networkManager.get(createRequest(path)));
}

QNetworkReply *YandexClient::getAiCredits(const QString &trackId) {
  if (!hasToken() || !AiLabelProbe::validId(trackId)) return nullptr;
  auto request = createRequest(QStringLiteral("/tracks/") + trackId + QStringLiteral("/credits"));
  request.setRawHeader("Accept-Language", "ru");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  request.setTransferTimeout(8000);
  return boundedReply(m_networkManager.get(request), AiCredits::maxBytes, 10000);
}

QNetworkReply *YandexClient::getAiLabelProbe(const QString &trackId) {
  if (!hasToken() || !AiLabelProbe::validId(trackId)) return nullptr;
  auto request = createRequest(QStringLiteral("/tracks/") + trackId + QStringLiteral("/full-info"));
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  request.setTransferTimeout(8000);
  return boundedReply(m_networkManager.get(request), AiLabelProbe::maxBytes, 10000);
}

QNetworkReply *YandexClient::post(
    const QString &path,
    const QJsonObject &body) {
  const QJsonDocument document(body);

  return boundedReply(m_networkManager.post(createRequest(path), document.toJson(QJsonDocument::Compact)));
}

QNetworkReply *YandexClient::postForm(
    const QString &path,
    const QUrlQuery &body) {
  QNetworkRequest request =
      createRequest(path);

  request.setHeader(
      QNetworkRequest::ContentTypeHeader,
      "application/x-www-form-urlencoded");

  return boundedReply(m_networkManager.post(request, body.query(QUrl::FullyEncoded).toUtf8()));
}

QNetworkReply *YandexClient::rawPost(
    const QNetworkRequest &request,
    const QByteArray &data) {
  return boundedReply(m_networkManager.post(request,data));
}

void YandexClient::cancelAccountStatus() { ReplySlot::cancel(m_accountReply); }

void YandexClient::getAccountStatus() {
  cancelAccountStatus();
  auto *reply = get("/account/status");
  m_accountReply = reply;
  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    if (m_accountReply != reply) { reply->deleteLater(); return; }
    m_accountReply.clear();
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto data = boundedReadAll(reply);
    const auto error = boundedReplyError(reply);
    reply->deleteLater();
    // Only an explicit HTTP 401 is evidence that credentials need replacing.
    if (status == 401) {
      emit accountRequestFailed(QStringLiteral("Яндекс отклонил сохранённый токен (HTTP 401)."), true);
      return;
    }
    if (error != QNetworkReply::NoError || status < 200 || status >= 300) {
      emit accountRequestFailed(status ? QStringLiteral("Не удалось проверить аккаунт (HTTP %1).").arg(status)
                                       : QStringLiteral("Не удалось связаться с Яндекс Музыкой."), false);
      return;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      emit accountRequestFailed(QStringLiteral("Некорректный ответ от Яндекс Музыки."), false);
      return;
    }
    const auto account = AccountParser::parse(document.object());
    if (account.uid <= 0) {
      emit accountRequestFailed(QStringLiteral("В ответе Яндекса отсутствует идентификатор аккаунта."), false);
      return;
    }
    emit accountReceived(account);
  });
}

void YandexClient::cancelSearch() { ReplySlot::cancel(m_searchReply); }
void YandexClient::cancelSuggestions() { ReplySlot::cancel(m_suggestReply); }

void YandexClient::search(
    const QString &query,
    int page) {
  cancelSearch();

  QUrlQuery queryParameters;

  queryParameters.addQueryItem(
      "text",
      query);

  queryParameters.addQueryItem(
      "page",
      QString::number(
          qMax(0, page)));

  queryParameters.addQueryItem(
      "type",
      "all");

  const QString path =
      "/search?" +
      queryParameters.toString(
          QUrl::FullyEncoded);

  QNetworkReply *reply =
      get(path);

  m_searchReply = reply;

  connect(
      reply,
      &QNetworkReply::finished,
      this,
      [this, reply, query, page]() {
        if (reply != m_searchReply) {
          reply->deleteLater();
          return;
        }

        m_searchReply.clear();

        const QByteArray data =
            boundedReadAll(reply);

        if (boundedReplyError(reply) !=
            QNetworkReply::NoError) {
          emit requestError(
              reply->errorString());

          reply->deleteLater();
          return;
        }

        QJsonParseError parseError;

        const QJsonDocument document =
            QJsonDocument::fromJson(
                data,
                &parseError);

        if (parseError.error !=
                QJsonParseError::NoError ||
            !document.isObject() || !document.object().value("result").isObject()) {
          emit requestError(
              "Некорректный ответ поиска");

          reply->deleteLater();
          return;
        }

        SearchResults results = SearchParser::parse(document.object());
        // Request identity is authoritative even when a category is absent.
        results.query = query;
        results.page = qMax(0, page);

        emit searchReceived(results);

        reply->deleteLater();
      });
}

void YandexClient::searchSuggest(
    const QString &part) {
  cancelSuggestions();

  const QString trimmed = part.trimmed();

  if (trimmed.isEmpty()) {
    emit searchSuggestionsReceived({}, {});
    return;
  }

  QUrlQuery queryParameters;

  queryParameters.addQueryItem(
      "part",
      trimmed);

  const QString path =
      "/search/suggest?" +
      queryParameters.toString(
          QUrl::FullyEncoded);

  QNetworkReply *reply =
      get(path);

  m_suggestReply = reply;

  connect(
      reply,
      &QNetworkReply::finished,
      this,
      [this, reply, trimmed]() {
        if (reply != m_suggestReply) {
          reply->deleteLater();
          return;
        }

        m_suggestReply.clear();

        const QByteArray data =
            boundedReadAll(reply);

        // Подсказки необязательны: при ошибке просто не показываем их.
        if (boundedReplyError(reply) !=
            QNetworkReply::NoError) {
          reply->deleteLater();
          emit searchSuggestionsReceived({}, {});
          return;
        }

        QJsonParseError parseError;

        const QJsonDocument document =
            QJsonDocument::fromJson(
                data,
                &parseError);

        if (parseError.error !=
                QJsonParseError::NoError ||
            !document.isObject()) {
          reply->deleteLater();
          emit searchSuggestionsReceived({}, {});
          return;
        }

        const QJsonObject object =
            document.object();

        QString best =
            object.value("best")
                .toObject()
                .value("text")
                .toString()
                .trimmed();

        QStringList suggestions;

        auto appendUnique = [&suggestions, &trimmed](const QString &text) {
          const QString value = text.trimmed();

          if (value.isEmpty()) return;

          for (const QString &existing : suggestions) {
            if (existing.compare(value, Qt::CaseInsensitive) == 0) {
              return;
            }
          }

          if (value.compare(trimmed, Qt::CaseInsensitive) == 0) {
            return;
          }

          suggestions.append(value);
        };

        appendUnique(best);

        const QJsonArray array =
            object.value("suggestions").toArray();

        for (const QJsonValue &value : array) {
          const QString text = value.isString()
              ? value.toString()
              : value.toObject().value("text").toString();

          appendUnique(text);
        }

        while (suggestions.size() > 10) {
          suggestions.removeLast();
        }

        if (!best.isEmpty()) {
          bool present = false;

          for (const QString &existing : suggestions) {
            if (existing.compare(best, Qt::CaseInsensitive) == 0) {
              present = true;
              break;
            }
          }

          if (!present) {
            best.clear();
          }
        }

        emit searchSuggestionsReceived(
            suggestions,
            best);

        reply->deleteLater();
      });
}

void YandexClient::getTracks(
    const QStringList &trackIds) {
  if (m_tracksReply) {
    QNetworkReply *previous = m_tracksReply;
    m_tracksReply.clear();
    previous->abort();
    previous->deleteLater();
  }

  QStringList normalizedIds;

  for (const QString &trackId : trackIds) {
    const QString id =
        trackId.trimmed();

    if (id.isEmpty() || isLocalTrackId(id))
      continue;

    if (!normalizedIds.contains(id))
      normalizedIds.append(id);
  }

  if (normalizedIds.isEmpty()) {
    emit tracksReceived({});
    return;
  }

  QUrlQuery body;

  body.addQueryItem(
      "track-ids",
      normalizedIds.join(","));

  body.addQueryItem(
      "with-positions",
      "false");

  QNetworkReply *reply =
      postForm("/tracks", body);

  m_tracksReply = reply;

  connect(
      reply,
      &QNetworkReply::finished,
      this,
      [this, reply]() {
        if (reply != m_tracksReply) {
          reply->deleteLater();
          return;
        }

        m_tracksReply.clear();

        const QByteArray data =
            boundedReadAll(reply);

        if (boundedReplyError(reply) !=
            QNetworkReply::NoError) {
          emit requestError(
              reply->errorString());

          reply->deleteLater();
          return;
        }

        QJsonParseError parseError;

        const QJsonDocument document =
            QJsonDocument::fromJson(
                data,
                &parseError);

        if (parseError.error !=
                QJsonParseError::NoError ||
            !document.isObject()) {
          emit requestError(
              "Некорректный ответ списка треков");

          reply->deleteLater();
          return;
        }

        const QJsonObject result =
            unwrapResult(document);

        const QJsonArray results =
            result.value("result").toArray();

        const QList<Track> tracks =
            parseTrackArray(results);

        emit tracksReceived(tracks);

        reply->deleteLater();
      });
}

void YandexClient::reportPlayback(
    const QString &trackId,
    const QString &albumId,
    const QString &uid,
    int trackLengthSeconds,
    int playedSeconds,
    int endPositionSeconds) {
  if (isLocalTrackId(trackId) || trackId.trimmed().isEmpty() ||
      uid.trimmed().isEmpty()) {
    return;
  }

  /*
   * Yandex requires playId for /play-audio.
   *
   * It identifies this particular playback event.
   * The current PlaybackController sends one report
   * per track after the listening threshold is reached,
   * so generating it here is sufficient.
   */
  const QString playId =
      QUuid::createUuid()
          .toString(QUuid::WithoutBraces);

  QUrlQuery body;

  body.addQueryItem(
      "track-id",
      trackId.trimmed());

  body.addQueryItem(
      "album-id",
      albumId.trimmed());

  body.addQueryItem(
      "uid",
      uid.trimmed());

  body.addQueryItem(
      "from",
      "web-home_playlist-of-the-day-default");

  body.addQueryItem(
      "from-cache",
      "false");

  body.addQueryItem(
      "play-id",
      playId);

  body.addQueryItem(
      "playlist-id",
      "");

  const QString now =
      QDateTime::currentDateTimeUtc()
          .toString(Qt::ISODateWithMs);

  body.addQueryItem(
      "timestamp",
      now);

  body.addQueryItem(
      "client-now",
      now);

  body.addQueryItem(
      "track-length-seconds",
      QString::number(
          qMax(0, trackLengthSeconds)));

  body.addQueryItem(
      "total-played-seconds",
      QString::number(
          qMax(0, playedSeconds)));

  body.addQueryItem(
      "end-position-seconds",
      QString::number(
          qMax(0, endPositionSeconds)));

  QNetworkReply *reply =
      postForm("/play-audio", body);

  if (reply == nullptr) {
    emit playbackReported(false);
    return;
  }

  connect(
      reply,
      &QNetworkReply::finished,
      this,
      [this, reply]() {
        reply->deleteLater();

        emit playbackReported(
            boundedReplyError(reply) ==
            QNetworkReply::NoError);
      });
}