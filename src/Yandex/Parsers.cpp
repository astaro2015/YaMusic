#include "Parsers.h"
#include "../Player/LoudnessNormalization.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

// TODO(YM-2243): парсить версии треков (version) и остальные поля альбомов.
QString parseId(const QJsonObject &object) {
  const QJsonValue idValue = object.value("id");
  if (idValue.isString()) {
    const QString id = idValue.toString();
    if (!id.isEmpty()) return id;
  }
  if (idValue.isDouble()) {
    const qint64 id = idValue.toInteger();
    if (id > 0) return QString::number(id);
  }
  const qint64 realId = object.value("realId").toInteger();
  if (realId > 0) return QString::number(realId);
  return {};
}

QString parseCoverUri(const QJsonObject &object) {
  QString uri = object.value("coverUri").toString();
  if (!uri.isEmpty()) return uri;

  const QJsonObject cover = object.value("cover").toObject();
  uri = cover.value("uri").toString();
  if (!uri.isEmpty()) return uri;
  return object.value("ogImage").toString();
}

Artist parseArtist(const QJsonObject &object) {
  QJsonObject obj = object;
  if (obj.value("artist").isObject()) {
    obj = obj.value("artist").toObject();
  }

  Artist artist;
  artist.id = parseId(obj);
  artist.name = obj.value("name").toString();
  artist.coverUri = parseCoverUri(obj);
  return artist;
}

Album parseAlbum(const QJsonObject &object) {
  QJsonObject obj = object;
  if (obj.value("album").isObject()) {
    obj = obj.value("album").toObject();
  }

  Album album;
  album.id = parseId(obj);
  album.title = obj.value("title").toString();
  album.coverUri = parseCoverUri(obj);
  album.year = obj.value("year").toInt();
  album.type = obj.value("type").toString().trimmed();
  return album;
}

Track parseTrack(const QJsonObject &object) {
  QJsonObject obj = object;
  if (obj.value("track").isObject()) {
    obj = obj.value("track").toObject();
  }

  Track track;
  track.id = parseId(obj);
  track.title = obj.value("title").toString();
  track.coverUri = parseCoverUri(obj);
  track.durationMs = obj.value("durationMs").toInt();
  const auto pubDate = obj.value("pubDate").toString();
  if (!pubDate.isEmpty()) {
    track.publicationDate = QDateTime::fromString(pubDate, Qt::ISODateWithMs);
    if (!track.publicationDate.isValid()) track.publicationDate = QDateTime::fromString(pubDate, Qt::ISODate);
  }
  // Поле отсутствует у части ответов (очередь, лайки) — считаем трек доступным.
  track.available = obj.value("available").toBool(true);
  const auto r128 = obj.value("r128").toObject();
  const auto legacy = obj.value("normalization");
  const auto norm = legacy.isObject() ? legacy.toObject() : (legacy.isArray() && legacy.toArray().size() == 1 ? legacy.toArray().first().toObject() : QJsonObject());
  if (!obj.value("r128").isUndefined() && !obj.value("r128").isNull()) {
    track.normalization.source = Playback::NormalizationSource::Invalid;
    if (r128.value("i").isDouble() && r128.value("tp").isDouble())
      track.normalization = Playback::r128Info(r128.value("i").toDouble(), r128.value("tp").toDouble());
  }
  // Valid legacy metadata can recover from incomplete R128 metadata.
  if (!track.normalization.valid() && !legacy.isUndefined() && !legacy.isNull()) {
    track.normalization.source = Playback::NormalizationSource::Invalid;
    const auto gain = norm.value("gain");
    bool ok = gain.isDouble();
    const double db = gain.isDouble() ? gain.toDouble() : gain.toString().toDouble(&ok);
    if (ok && norm.value("peak").isDouble())
      track.normalization = Playback::legacyInfo(db, norm.value("peak").toDouble());
  }

  // Состояние лайка трека: в некоторых ответах API (плейлисты, станции)
  // есть явное булево поле; иначе оно приходит строкой likeStatus
  // ("LIKE"/"DISLIKE"/"NEUTRAL").
  if (obj.contains(QStringLiteral("liked")) && !obj.value(QStringLiteral("liked")).isNull()) {
    track.liked = obj.value(QStringLiteral("liked")).toBool();
  } else {
    const QString likeStatus = obj.value(QStringLiteral("likeStatus")).toString();
    track.liked = (likeStatus == QLatin1String("LIKE"));
    track.disliked = (likeStatus == QLatin1String("DISLIKE"));
  }

  const QJsonArray artists = obj.value("artists").toArray();
  for (const QJsonValue &value : artists) {
    if (!value.isObject()) continue;
    const Artist artist = parseArtist(value.toObject());
    if (artist.id.isEmpty() && artist.name.isEmpty()) continue;
    track.artists.append(artist);
  }

  const QJsonArray albums = obj.value("albums").toArray();
  for (const QJsonValue &value : albums) {
    if (!value.isObject()) continue;
    const Album album = parseAlbum(value.toObject());
    if (album.id.isEmpty() && album.title.isEmpty()) continue;
    track.albums.append(album);
  }
  return track;
}

QList<Track> parseTrackArray(const QJsonArray &array) {
  QList<Track> tracks;
  for (const QJsonValue &value : array) {
    if (!value.isObject()) continue;
    const Track track = parseTrack(value.toObject());
    if (track.id.isEmpty()) continue;
    tracks.append(track);
  }
  return tracks;
}

QJsonObject unwrapResult(const QJsonDocument &document) {
  if (!document.isObject()) return {};

  const QJsonObject root = document.object();
  const QJsonValue result = root.value("result");
  if (result.isObject()) {
    return result.toObject();
  }
  return root;
}