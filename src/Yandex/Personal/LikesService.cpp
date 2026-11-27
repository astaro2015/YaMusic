#include "../BoundedReply.h"
#include "LikesService.h"
#include "../Auth/YandexAuth.h"
#include "../YandexClient.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkReply>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <memory>

namespace {

// Список id из ответов /likes/tracks и /dislikes/tracks: элементом может
// быть как объект трека, так и голый id.
QStringList collectTrackIds(const QJsonArray &tracks) {
  QStringList trackIds;
  QSet<QString> uniqueIds;

  for (const QJsonValue &value : tracks) {
    QString trackId;

    if (value.isObject()) {
      const QJsonObject obj = value.toObject();
      const QJsonValue idValue = obj.value(QStringLiteral("id"));

      if (idValue.isString()) {
        trackId = idValue.toString();
      } else if (idValue.isDouble()) {
        trackId = QString::number(idValue.toInteger());
      }
    } else if (value.isString()) {
      trackId = value.toString();
    } else if (value.isDouble()) {
      trackId = QString::number(value.toInteger());
    }

    trackId = trackId.trimmed();
    if (trackId.isEmpty() || trackId == "0") continue;
    if (uniqueIds.contains(trackId)) continue;
    uniqueIds.insert(trackId);
    trackIds.append(trackId);
  }

  return trackIds;
}

} // namespace

LikesService::LikesService(YandexAuth *auth, QObject *parent) : YandexServiceBase(auth, parent) {}

void LikesService::loadLikedTracks(const QString &uid) {
  if (!ensureAuthenticated()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  if (uid.trimmed().isEmpty()) {
    emit errorOccurred(QStringLiteral("UID пользователя не указан"));
    return;
  }

  if (m_loadingTracks) return;
  if (!m_yandexClient->hasToken()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  m_loadingTracks = true;
  emit loadingChanged(true);
  const QString path = QStringLiteral("/users/%1/likes/tracks").arg(uid.trimmed());
  QNetworkReply *reply = m_yandexClient->get(path);

  if (reply == nullptr) {
    m_loadingTracks = false;
    emit loadingChanged(false);
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    const QByteArray data = boundedReadAll(reply);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString error = reply->errorString();
      reply->deleteLater();
      m_loadingTracks = false;
      emit loadingChanged(false);
      emit errorOccurred(error);
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
      reply->deleteLater();
      m_loadingTracks = false;
      emit loadingChanged(false);
      emit errorOccurred(QStringLiteral("Не удалось разобрать список понравившихся треков"));
      return;
    }

    if (!document.isObject()) {
      reply->deleteLater();
      m_loadingTracks = false;
      emit loadingChanged(false);
      emit errorOccurred(QStringLiteral("Некорректный ответ списка понравившихся треков"));
      return;
    }

    const QJsonObject root = document.object();
    const QJsonObject result = root.value(QStringLiteral("result")).toObject();
    const QJsonObject library = result.value(QStringLiteral("library")).toObject();
    if (!library.value(QStringLiteral("tracks")).isArray()) {
      reply->deleteLater();
      m_loadingTracks = false;
      emit loadingChanged(false);
      emit errorOccurred(QStringLiteral("Некорректная структура списка лайков"));
      return;
    }
    const QStringList trackIds =
        collectTrackIds(library.value(QStringLiteral("tracks")).toArray());

    // Заменяем кэш понравившихся треков только после успешного
    // разбора ответа сервера.
    m_likedTrackIds.clear();
    for (const QString &trackId : trackIds)
      m_likedTrackIds.insert(trackId);
    reply->deleteLater();

    if (trackIds.isEmpty()) {
      m_loadingTracks = false;
      emit loadingChanged(false);
      emit tracksReceived({});
      return;
    }

    loadTracksByIds(trackIds);
  });
}

void LikesService::loadLikedAlbums(const QString &uid) {
  if (!ensureAuthenticated()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  const QString userId = uid.trimmed();

  if (userId.isEmpty()) {
    emit errorOccurred(QStringLiteral("UID пользователя не указан"));
    return;
  }

  m_loadingAlbums = true;
  emit loadingChanged(true);
  const QString path = QStringLiteral("/users/%1/likes/albums").arg(userId);
  QNetworkReply *reply = m_yandexClient->get(path);

  if (reply == nullptr) {
    m_loadingAlbums = false;
    emit loadingChanged(false);
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    const QByteArray data = boundedReadAll(reply);
    m_loadingAlbums = false;
    emit loadingChanged(false);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString error = reply->errorString();
      reply->deleteLater();
      emit errorOccurred(error);
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      reply->deleteLater();
      emit errorOccurred("Некорректный ответ альбомов");
      return;
    }

    QList<Album> albums;
    const QJsonObject root = document.object();
    const QJsonObject result = root.value("result").toObject();
    const QJsonObject library = result.value("library").toObject();
    const QJsonArray albumData = library.value("albums").toArray();
    m_likedAlbumIds.clear();
    albums.reserve(albumData.size());

    for (const QJsonValue &value : albumData) {
      if (!value.isObject()) continue;
      const QJsonObject obj = value.toObject();
      Album album;
      const QJsonValue idValue = obj.value("id");

      if (idValue.isString())
        album.id = idValue.toString();
      else if (idValue.isDouble())
        album.id = QString::number(idValue.toInteger());
      if (!album.id.isEmpty()) m_likedAlbumIds.insert(album.id);
      album.title = obj.value("title").toString();
      const QJsonValue coverValue = obj.value("coverUri");
      album.coverUri = coverValue.toString();

      if (album.coverUri.isEmpty()) {
        const QJsonObject cover = obj.value("cover").toObject();
        album.coverUri = cover.value("uri").toString();
      }

      album.year = obj.value("year").toInt();
      if (!album.id.isEmpty() || !album.title.isEmpty()) albums.append(album);
    }

    reply->deleteLater();
    emit albumsReceived(albums);
  });
}

void LikesService::loadLikedArtists(const QString &uid) {
  if (!ensureAuthenticated()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  const QString userId = uid.trimmed();

  if (userId.isEmpty()) {
    emit errorOccurred(QStringLiteral("UID пользователя не указан"));
    return;
  }

  m_loadingArtists = true;
  emit loadingChanged(true);
  const QString path = QStringLiteral("/users/%1/likes/artists").arg(userId);
  QNetworkReply *reply = m_yandexClient->get(path);

  if (reply == nullptr) {
    m_loadingArtists = false;
    emit loadingChanged(false);
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    const QByteArray data = boundedReadAll(reply);
    m_loadingArtists = false;
    emit loadingChanged(false);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString error = reply->errorString();
      reply->deleteLater();
      emit errorOccurred(error);
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      reply->deleteLater();
      emit errorOccurred("Некорректный ответ исполнителей");
      return;
    }

    QList<Artist> artists;
    const QJsonObject root = document.object();
    const QJsonObject result = root.value("result").toObject();
    const QJsonObject library = result.value("library").toObject();
    const QJsonArray artistData = library.value("artists").toArray();
    m_likedArtistIds.clear();
    artists.reserve(artistData.size());

    for (const QJsonValue &value : artistData) {
      if (!value.isObject()) continue;
      const QJsonObject obj = value.toObject();
      Artist artist;
      const QJsonValue idValue = obj.value("id");

      if (idValue.isString())
        artist.id = idValue.toString();
      else if (idValue.isDouble())
        artist.id = QString::number(idValue.toInteger());
      if (!artist.id.isEmpty()) m_likedArtistIds.insert(artist.id);
      artist.name = obj.value("name").toString();
      const QJsonValue coverValue = obj.value("coverUri");
      artist.coverUri = coverValue.toString();

      if (artist.coverUri.isEmpty()) {
        const QJsonObject cover = obj.value("cover").toObject();
        artist.coverUri = cover.value("uri").toString();
      }

      if (!artist.id.isEmpty() || !artist.name.isEmpty()) artists.append(artist);
    }

    reply->deleteLater();
    emit artistsReceived(artists);
  });
}

void LikesService::loadDislikedTracks(const QString &uid) {
  if (!ensureAuthenticated()) {
    return;
  }

  const QString userId = uid.trimmed();

  if (userId.isEmpty()) {
    return;
  }

  if (!m_yandexClient->hasToken()) {
    return;
  }

  if (m_dislikesUid != userId) {
    m_dislikesUid = userId;
    m_dislikedTrackIds.clear();
    ++m_dislikesRevision;
  }
  const auto revision = m_dislikesRevision;
  const QString path = QStringLiteral("/users/%1/dislikes/tracks").arg(userId);
  QNetworkReply *reply = m_yandexClient->get(path);

  if (reply == nullptr) {
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply, userId, revision]() {
    if (userId != m_dislikesUid || revision != m_dislikesRevision) { reply->deleteLater(); return; }
    const QByteArray data = boundedReadAll(reply);

    // Дизлайки — только состояние кнопок, поэтому неудачу не показываем:
    // список просто останется пустым до следующей попытки.
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      reply->deleteLater();
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      reply->deleteLater();
      return;
    }

    const QJsonObject result = document.object().value(QStringLiteral("result")).toObject();
    const QJsonObject library = result.value(QStringLiteral("library")).toObject();
    if (!library.value(QStringLiteral("tracks")).isArray()) { reply->deleteLater(); return; }
    const QStringList trackIds =
        collectTrackIds(library.value(QStringLiteral("tracks")).toArray());

    m_dislikedTrackIds.clear();
    for (const QString &trackId : trackIds)
      m_dislikedTrackIds.insert(trackId);
    reply->deleteLater();
    emit dislikesLoaded();
  });
}

void LikesService::loadTracksByIds(const QStringList &trackIds) {
  // getTracks() эмитит либо tracksReceived(), либо requestError().
  // Используем одноразовые соединения — каждый загрузчик создаёт
  // новый запрос.

  auto tracksConnection = std::make_shared<QMetaObject::Connection>();

  *tracksConnection = connect(
      m_yandexClient, &YandexClient::tracksReceived, this,
      [this, tracksConnection](const QList<Track> &tracks) {
        disconnect(*tracksConnection);
        QList<Track> likedTracks = tracks;

        for (Track &track : likedTracks)
          track.liked = true;
        m_loadingTracks = false;
        emit loadingChanged(false);
        emit tracksReceived(likedTracks);
      },
      Qt::SingleShotConnection);

  auto errorConnection = std::make_shared<QMetaObject::Connection>();

  *errorConnection = connect(
      m_yandexClient, &YandexClient::requestError, this,
      [this, errorConnection](const QString &message) {
        disconnect(*errorConnection);
        m_loadingTracks = false;
        emit loadingChanged(false);
        emit errorOccurred(message);
      },
      Qt::SingleShotConnection);

  m_yandexClient->getTracks(trackIds);
}

void LikesService::addLike(const QString &uid, const QString &trackId) {
  changeLike(uid, trackId, true);
}

void LikesService::removeLike(const QString &uid, const QString &trackId) {
  changeLike(uid, trackId, false);
}

void LikesService::addDislike(const QString &uid, const QString &trackId) {
  changeDislike(uid, trackId, true);
}

void LikesService::removeDislike(const QString &uid, const QString &trackId) {
  changeDislike(uid, trackId, false);
}

bool LikesService::isLiked(const QString &trackId) const {
  const QString id = trackId.trimmed();
  if (id.isEmpty()) return false;
  return m_likedTrackIds.contains(id);
}

bool LikesService::isDisliked(const QString &trackId) const {
  const QString id = trackId.trimmed();
  if (id.isEmpty()) return false;
  return m_dislikedTrackIds.contains(id);
}

void LikesService::changeLike(const QString &uid, const QString &trackId, bool liked) {
  if (!ensureAuthenticated()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  const QString userId = uid.trimmed();
  const QString id = trackId.trimmed();

  if (userId.isEmpty()) {
    emit errorOccurred(QStringLiteral("UID пользователя не указан"));
    return;
  }

  if (id.isEmpty()) {
    emit errorOccurred(QStringLiteral("ID трека не указан"));
    return;
  }

  if (!m_yandexClient->hasToken()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    return;
  }

  const QString path = liked ? QStringLiteral("/users/%1/likes/tracks/add-multiple").arg(userId)
                              : QStringLiteral("/users/%1/likes/tracks/remove").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("track-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) return;

  connect(reply, &QNetworkReply::finished, this, [this, reply, id, liked]() {
    const QByteArray data = boundedReadAll(reply);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString error = reply->errorString();
      reply->deleteLater();
      emit errorOccurred(error);
      return;
    }

    if (liked)
      m_likedTrackIds.insert(id);
    else
      m_likedTrackIds.remove(id);

    // Лайк и дизлайк взаимоисключающие: сервер снимает дизлайк сам,
    // повторяем это в локальном состоянии.
    const bool hadDislike = liked && m_dislikedTrackIds.remove(id);
    reply->deleteLater();
    emit likeChanged(id, liked);

    if (hadDislike) emit dislikeChanged(id, false);
  });
}

void LikesService::changeDislike(const QString &uid, const QString &trackId, bool disliked) {
  const auto fail = [this, &uid, &trackId, disliked]() { emit dislikeRequestFinished(uid.trimmed(), trackId.trimmed(), disliked, false); };
  if (!ensureAuthenticated()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    fail();
    return;
  }

  const QString userId = uid.trimmed();
  const QString id = trackId.trimmed();

  if (userId.isEmpty()) {
    emit errorOccurred(QStringLiteral("UID пользователя не указан"));
    fail();
    return;
  }

  if (id.isEmpty()) {
    emit errorOccurred(QStringLiteral("ID трека не указан"));
    fail();
    return;
  }

  if (!m_yandexClient->hasToken()) {
    emit errorOccurred(QStringLiteral("Токен Яндекс Музыки не установлен"));
    fail();
    return;
  }

  if (m_dislikesUid != userId) {
    m_dislikesUid = userId;
    m_dislikedTrackIds.clear();
    ++m_dislikesRevision;
  }
  const QString path = disliked
                           ? QStringLiteral("/users/%1/dislikes/tracks/add-multiple").arg(userId)
                           : QStringLiteral("/users/%1/dislikes/tracks/remove").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("track-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) { fail(); return; }
  QTimer::singleShot(15000, reply, [reply]() { if (reply->isRunning()) reply->abort(); });

  connect(reply, &QNetworkReply::finished, this, [this, reply, id, disliked, userId]() {
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString error = reply->errorString();
      reply->deleteLater();
      emit errorOccurred(error);
      emit dislikeRequestFinished(userId, id, disliked, false);
      return;
    }

    if (userId != m_dislikesUid) { reply->deleteLater(); return; }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(boundedReadAll(reply), &parseError);
    const auto root = document.object();
    const auto result = root.value(QStringLiteral("result"));
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        root.contains(QStringLiteral("error")) || !((result.isObject() && !result.toObject().isEmpty()) ||
        (result.isBool() && result.toBool()) || result.toString() == QStringLiteral("ok"))) {
      reply->deleteLater();
      emit errorOccurred(QStringLiteral("Ответ сервера не подтверждает дизлайк"));
      emit dislikeRequestFinished(userId, id, disliked, false);
      return;
    }
    ++m_dislikesRevision;
    if (disliked)
      m_dislikedTrackIds.insert(id);
    else
      m_dislikedTrackIds.remove(id);

    const bool hadLike = disliked && m_likedTrackIds.remove(id);
    reply->deleteLater();
    emit dislikeChanged(id, disliked);
    emit dislikeRequestFinished(userId, id, disliked, true);

    if (hadLike) emit likeChanged(id, false);
  });
}

void LikesService::addAlbumLike(const QString &uid, const QString &albumId) {
  const QString userId = uid.trimmed();
  const QString id = albumId.trimmed();
  if (userId.isEmpty() || id.isEmpty()) return;
  if (!m_yandexClient->hasToken()) return;
  const QString path = QStringLiteral("/users/%1/likes/albums/add-multiple").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("album-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) return;

  connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      reply->deleteLater();
      return;
    }

    m_likedAlbumIds.insert(id);
    reply->deleteLater();
    emit albumLikeChanged(id, true);
  });
}

void LikesService::removeAlbumLike(const QString &uid, const QString &albumId) {
  const QString userId = uid.trimmed();
  const QString id = albumId.trimmed();
  if (userId.isEmpty() || id.isEmpty()) return;
  if (!m_yandexClient->hasToken()) return;
  const QString path = QStringLiteral("/users/%1/likes/albums/remove").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("album-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) return;

  connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      reply->deleteLater();
      return;
    }

    m_likedAlbumIds.remove(id);
    reply->deleteLater();
    emit albumLikeChanged(id, false);
  });
}

void LikesService::addArtistLike(const QString &uid, const QString &artistId) {
  const QString userId = uid.trimmed();
  const QString id = artistId.trimmed();
  if (userId.isEmpty() || id.isEmpty()) return;
  if (!m_yandexClient->hasToken()) return;
  const QString path = QStringLiteral("/users/%1/likes/artists/add-multiple").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("artist-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) return;

  connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      reply->deleteLater();
      return;
    }

    m_likedArtistIds.insert(id);
    reply->deleteLater();
    emit artistLikeChanged(id, true);
  });
}

void LikesService::removeArtistLike(const QString &uid, const QString &artistId) {
  const QString userId = uid.trimmed();
  const QString id = artistId.trimmed();
  if (userId.isEmpty() || id.isEmpty()) return;
  if (!m_yandexClient->hasToken()) return;
  const QString path = QStringLiteral("/users/%1/likes/artists/remove").arg(userId);
  QUrlQuery body;
  body.addQueryItem(QStringLiteral("artist-ids"), id);
  QNetworkReply *reply = m_yandexClient->postForm(path, body);
  if (reply == nullptr) return;

  connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      reply->deleteLater();
      return;
    }

    m_likedArtistIds.remove(id);
    reply->deleteLater();
    emit artistLikeChanged(id, false);
  });
}

bool LikesService::isAlbumLiked(const QString &albumId) const {
  const QString id = albumId.trimmed();
  return !id.isEmpty() && m_likedAlbumIds.contains(id);
}

bool LikesService::isArtistLiked(const QString &artistId) const {
  const QString id = artistId.trimmed();
  return !id.isEmpty() && m_likedArtistIds.contains(id);
}