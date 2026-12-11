#include "../BoundedReply.h"
#include "ArtistService.h"
#include "../Auth/YandexAuth.h"
#include "../Parsers.h"
#include "../YandexClient.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QSet>
#include <memory>
#include <utility>

namespace {
QJsonArray firstArray(const QJsonObject &object, const QStringList &keys) {
  for (const QString &key : keys) {
    const QJsonValue value = object.value(key);
    if (value.isArray()) {
      return value.toArray();
    }
  }
  return {};
}

void restoreArtistName(ArtistDetails &artist) {
  if (!artist.name.isEmpty()) {
    return;
  }
  for (const Track &track : artist.tracks) {
    for (const Artist &trackArtist : track.artists) {
      if ((!artist.id.isEmpty() && trackArtist.id == artist.id) || artist.id.isEmpty()) {
        if (!trackArtist.name.isEmpty()) {
          artist.name = trackArtist.name;
          return;
        }
      }
    }
  }
}

void restoreArtistArtwork(ArtistDetails &artist) {
  if (!artist.coverUri.isEmpty()) {
    return;
  }
  for (const Track &track : artist.tracks) {
    for (const Artist &trackArtist : track.artists) {
      if (trackArtist.coverUri.isEmpty()) continue;
      if (!artist.id.isEmpty() && !trackArtist.id.isEmpty() && trackArtist.id != artist.id)
        continue;
      artist.coverUri = trackArtist.coverUri;
      return;
    }
  }
  for (const Track &track : artist.tracks) {
    for (const Artist &trackArtist : track.artists) {
      if (!trackArtist.coverUri.isEmpty()) {
        artist.coverUri = trackArtist.coverUri;
        return;
      }
    }
  }
}

void restoreSimilarArtistArtwork(ArtistDetails &artist) {
  QList<Artist> unique;
  for (const Artist &similar : artist.similarArtists) {
    if (similar.id.isEmpty()) continue;
    bool duplicate = false;
    for (const Artist &existing : unique) {
      if (existing.id == similar.id) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) {
      unique.append(similar);
    }
  }
  artist.similarArtists = unique;
}
} // namespace

ArtistService::ArtistService(YandexAuth *auth, QObject *parent) : YandexServiceBase(auth, parent) {}

// TODO(YM-2246): вынести общую логику разбора ответа (parseError + unwrapResult) в общие хелперы
void ArtistService::loadArtistAlbums(const QString &id, bool ratingOrder) {
  const QString artistId = id.trimmed();
  const quint64 generation = m_listGeneration;
  if (!ensureAuthenticated()) {
    emit artistAlbumsFailed(artistId, "Токен Яндекс Музыки не установлен");
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  if (artistId.isEmpty()) {
    emit artistAlbumsFailed(artistId, "ID исполнителя не указан");
    emit errorOccurred("ID исполнителя не указан");
    return;
  }

  // L1-кэш: отдаём сразу, если данные ещё свежие.
  const QString cacheKey = (ratingOrder ? QStringLiteral("albums/rating/") : QStringLiteral("albums/year/")) + artistId;
  QList<Album> cached;
  if (m_albumsCache.get(cacheKey, cached)) {
    emit artistAlbumsReceived(artistId, cached);
    return;
  }

  QUrlQuery query;
  query.addQueryItem("page", "0");
  query.addQueryItem("page-size", "100");
  query.addQueryItem("sort-by", ratingOrder ? "rating" : "year");

  const QString path =
      QStringLiteral("/artists/%1/direct-albums?").arg(artistId) + query.toString(QUrl::FullyEncoded);
  QNetworkReply *reply = m_yandexClient->get(path);

  connect(reply, &QNetworkReply::finished, this, [this, reply, artistId, cacheKey, generation]() {
    if (generation != m_listGeneration) { reply->deleteLater(); return; }
    const QByteArray data = boundedReadAll(reply);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString message = reply->errorString();
      reply->deleteLater();
      emit artistAlbumsFailed(artistId, message);
      emit errorOccurred(message);
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      reply->deleteLater();
      emit artistAlbumsFailed(artistId, "Некорректный ответ альбомов исполнителя");
      emit errorOccurred("Некорректный ответ альбомов исполнителя");
      return;
    }

    const QJsonObject result = unwrapResult(document);
    const QJsonArray albumsArray = firstArray(result, {"albums", "items"});
    QList<Album> albums;

    for (const QJsonValue &value : albumsArray) {
      if (!value.isObject()) continue;
      const Album album = ::parseAlbum(value.toObject());
      if (album.id.isEmpty()) continue;
      albums.append(album);
    }

    reply->deleteLater();
    m_albumsCache.put(cacheKey, albums);
    emit artistAlbumsReceived(artistId, albums);
  });
}

void ArtistService::loadSimilarArtists(const QString &id) {
  const QString artistId = id.trimmed();
  const quint64 generation = m_listGeneration;
  if (!ensureAuthenticated()) {
    emit similarArtistsFailed(artistId, "Токен Яндекс Музыки не установлен");
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  if (artistId.isEmpty()) {
    emit similarArtistsFailed(artistId, "ID исполнителя не указан");
    emit errorOccurred("ID исполнителя не указан");
    return;
  }

  QNetworkReply *reply = m_yandexClient->get(QStringLiteral("/artists/%1/similar").arg(artistId));

  connect(reply, &QNetworkReply::finished, this, [this, reply, artistId, generation]() {
    if (generation != m_listGeneration) { reply->deleteLater(); return; }
    const QByteArray data = boundedReadAll(reply);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      const QString message = reply->errorString();
      reply->deleteLater();
      emit similarArtistsFailed(artistId, message);
      emit errorOccurred(message);
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      reply->deleteLater();
      emit similarArtistsFailed(artistId, "Некорректный ответ похожих исполнителей");
      emit errorOccurred("Некорректный ответ похожих исполнителей");
      return;
    }

    const QJsonObject result = unwrapResult(document);
    QJsonArray artists =
        firstArray(result, {"similarArtists", "similar_artists", "artists", "similar", "items"});

    if (artists.isEmpty() && result.value("similarArtists").isObject()) {
      const QJsonObject similarObject = result.value("similarArtists").toObject();
      artists = firstArray(similarObject, {"artists", "items"});
    }

    QList<Artist> similar;
    for (const QJsonValue &value : artists) {
      if (!value.isObject()) continue;
      const Artist artist = ::parseArtist(value.toObject());
      if (artist.id.isEmpty() || artist.name.isEmpty()) continue;
      similar.append(artist);
    }

    reply->deleteLater();
    emit similarArtistsReceived(artistId, similar);
  });
}

void ArtistService::loadArtist(const QString &id) {
  if (!ensureAuthenticated()) {
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  const QString artistId = id.trimmed();

  if (artistId.isEmpty()) {
    emit errorOccurred("ID исполнителя не указан");
    return;
  }

  // L1-кэш: отдаём сразу, если данные ещё свежие.
  ArtistDetails cachedArtist;
  if (m_artistCache.get(artistId, cachedArtist)) {
    emit artistReceived(cachedArtist);
    return;
  }

  // Догружаем популярные альбомы, последний релиз и похожих исполнителей параллельно.
  // Ждём все три ответа через счётчик completed, затем собираем финальный объект.
  auto loadAdditionalData = [this, artistId](const ArtistDetails &sourceArtist) {
    auto artistData = std::make_shared<ArtistDetails>(sourceArtist);
    auto completed = std::make_shared<int>(0);

    auto finalize = [this, artistData, artistId, completed]() {
      ++(*completed);
      if (*completed < 3) {
        return;
      }

      restoreArtistName(*artistData);
      restoreArtistArtwork(*artistData);
      restoreSimilarArtistArtwork(*artistData);
      if (!artistData->trackExpansionFailed) m_artistCache.put(artistId, *artistData);
      emit artistReceived(*artistData);
    };

    QUrlQuery popularQuery;
    popularQuery.addQueryItem("page", "0");
    popularQuery.addQueryItem("page-size", "5");
    popularQuery.addQueryItem("sort-by", "rating");

    const auto popularAlbumsPath = QStringLiteral("/artists/%1/direct-albums?").arg(artistId) +
                                   popularQuery.toString(QUrl::FullyEncoded);
    QNetworkReply *popularAlbumsReply = m_yandexClient->get(popularAlbumsPath);

    connect(popularAlbumsReply, &QNetworkReply::finished, this,
            [artistData, popularAlbumsReply, finalize]() {
              const QByteArray data = boundedReadAll(popularAlbumsReply);

              if (boundedReplyError(popularAlbumsReply) == QNetworkReply::NoError) {
                QJsonParseError parseError;
                const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

                if (parseError.error == QJsonParseError::NoError && document.isObject()) {
                  const QJsonObject result = unwrapResult(document);
                  const QJsonArray albums = firstArray(result, {"albums", "items"});

                  for (const QJsonValue &value : albums) {
                    if (!value.isObject()) continue;
                    const Album album = ::parseAlbum(value.toObject());
                    if (!album.id.isEmpty()) {
                      artistData->popularAlbums.append(album);
                    }
                  }
                }
              }

              popularAlbumsReply->deleteLater();
              finalize();
            });

    QUrlQuery newestQuery;
    newestQuery.addQueryItem("page", "0");
    newestQuery.addQueryItem("page-size", "1");
    newestQuery.addQueryItem("sort-by", "year");

    const auto newestAlbumPath = QStringLiteral("/artists/%1/direct-albums?").arg(artistId) +
                                 newestQuery.toString(QUrl::FullyEncoded);
    QNetworkReply *newestAlbumReply = m_yandexClient->get(newestAlbumPath);

    connect(newestAlbumReply, &QNetworkReply::finished, this,
            [artistData, newestAlbumReply, finalize]() {
              const QByteArray data = boundedReadAll(newestAlbumReply);

              if (boundedReplyError(newestAlbumReply) == QNetworkReply::NoError) {
                QJsonParseError parseError;
                const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

                if (parseError.error == QJsonParseError::NoError && document.isObject()) {
                  const QJsonObject result = unwrapResult(document);
                  const QJsonArray albums = firstArray(result, {"albums", "items"});

                  if (!albums.isEmpty() && albums.first().isObject()) {
                    artistData->newRelease = ::parseAlbum(albums.first().toObject());
                  }
                }
              }

              newestAlbumReply->deleteLater();
              finalize();
            });

    const auto similarPath = QStringLiteral("/artists/%1/similar").arg(artistId);
    QNetworkReply *similarReply = m_yandexClient->get(similarPath);

    connect(similarReply, &QNetworkReply::finished, this, [artistData, similarReply, finalize]() {
      const QByteArray data = boundedReadAll(similarReply);

      if (boundedReplyError(similarReply) == QNetworkReply::NoError) {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

        if (parseError.error == QJsonParseError::NoError && document.isObject()) {
          const QJsonObject result = unwrapResult(document);
          QJsonArray artists =
              firstArray(result, {"similarArtists", "similar_artists", "artists", "similar", "items"});

          // API иногда прячет список в под-объекте similarArtists.
          if (artists.isEmpty() && result.value("similarArtists").isObject()) {
            const QJsonObject similarObject = result.value("similarArtists").toObject();
            artists = firstArray(similarObject, {"artists", "items"});
          }

          for (const QJsonValue &value : artists) {
            if (!value.isObject()) continue;
            const Artist similarArtist = ::parseArtist(value.toObject());
            if (similarArtist.id.isEmpty() || similarArtist.name.isEmpty()) continue;
            bool duplicate = false;
            for (const Artist &existing : artistData->similarArtists) {
              if (existing.id == similarArtist.id) {
                duplicate = true;
                break;
              }
            }
            if (!duplicate) {
              artistData->similarArtists.append(similarArtist);
            }
          }
        }
      }

      similarReply->deleteLater();
      finalize();
    });
  };

  const auto infoPath = QStringLiteral("/artists/%1/brief-info").arg(artistId);
  QNetworkReply *infoReply = m_yandexClient->get(infoPath);

  connect(infoReply, &QNetworkReply::finished, this,
          [this, infoReply, artistId, loadAdditionalData]() {
            const QByteArray data = boundedReadAll(infoReply);

            if (boundedReplyError(infoReply) != QNetworkReply::NoError) {
              emit errorOccurred(infoReply->errorString());
              infoReply->deleteLater();
              return;
            }

            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
              emit errorOccurred("Некорректный ответ исполнителя");
              infoReply->deleteLater();
              return;
            }

            const QJsonObject root = document.object();
            QJsonObject artistObject;

            // API возвращает либо {"result": {...}}, либо сам объект напрямую.
            if (root.value("result").isObject()) {
              artistObject = root.value("result").toObject();
            } else {
              artistObject = root;
            }

            if (artistObject.isEmpty()) {
              emit errorOccurred("Ответ исполнителя пуст");
              infoReply->deleteLater();
              return;
            }

            const QJsonObject metadata = artistObject.value("artist").isObject()
                ? artistObject.value("artist").toObject() : artistObject;
            ArtistDetails artist;
            artist.requestedId = artistId;
            artist.id = parseId(metadata);

            if (artist.id.isEmpty()) {
              artist.id = artistId;
            }

            artist.name = metadata.value("name").toString();
            artist.description = metadata.value("description").toString();
            artist.coverUri = parseCoverUri(metadata);
            const QJsonArray genres = metadata.value("genres").toArray();

            for (const QJsonValue &value : genres) {
              if (!value.isString()) continue;
              const QString genre = value.toString().trimmed();
              if (!genre.isEmpty()) {
                artist.genres.append(genre);
              }
            }

            QJsonArray popularTracks = artistObject.value("popularTracks").toArray();
            if (popularTracks.isEmpty()) popularTracks = metadata.value("popularTracks").toArray();
            QSet<QString> seen;
            for (const QJsonValue &value : popularTracks) {
              if (!value.isObject()) continue;
              const Track track = ::parseTrack(value.toObject());
              if (track.id.isEmpty() || seen.contains(track.id)) continue;
              seen.insert(track.id);
              artist.tracks.append(track);
            }
            artist.popularTrackCount = int(artist.tracks.size());
            infoReply->deleteLater();
            // brief-info is only a preview, not a complete artist track list.
            // Keep its explicitly popular prefix and append unique catalog tracks.
            loadExpandedTracks(artistId, std::move(artist), 0, loadAdditionalData);
          });
}

void ArtistService::loadExpandedTracks(const QString &artistId, ArtistDetails artist, int page,
                                      std::function<void(const ArtistDetails &)> done) {
  constexpr int trackLimit = 100;
  constexpr int pageLimit = 5;
  if (artist.tracks.size() >= trackLimit || page >= pageLimit) {
    done(artist);
    return;
  }
  QUrlQuery query;
  query.addQueryItem("page", QString::number(page));
  query.addQueryItem("page-size", "100");
  const QString path = QStringLiteral("/artists/%1/tracks?").arg(artistId) + query.toString(QUrl::FullyEncoded);
  QNetworkReply *reply = m_yandexClient->get(path);
  connect(reply, &QNetworkReply::finished, this,
          [this, reply, artistId, artist = std::move(artist), page, done = std::move(done)]() mutable {
    const QByteArray bytes = boundedReadAll(reply);
    const auto error = boundedReplyError(reply);
    reply->deleteLater();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (error != QNetworkReply::NoError || parseError.error != QJsonParseError::NoError || !document.isObject()) {
      // A failure in enrichment must not discard a valid brief-info card
      // or cache an incomplete result for five minutes.
      artist.trackExpansionFailed = true;
      done(artist);
      return;
    }
    const QJsonObject result = unwrapResult(document);
    if (!result.value("tracks").isArray() && !result.value("popularTracks").isArray()) {
      artist.trackExpansionFailed = true;
      done(artist);
      return;
    }
    const QJsonArray tracks = firstArray(result, {"tracks", "popularTracks"});
    QSet<QString> seen;
    for (const Track &track : artist.tracks) seen.insert(track.id);
    const auto before = artist.tracks.size();
    for (const QJsonValue &value : tracks) {
      if (artist.tracks.size() >= trackLimit) break;
      if (!value.isObject()) continue;
      const Track track = ::parseTrack(value.toObject());
      if (track.id.isEmpty() || seen.contains(track.id)) continue;
      seen.insert(track.id);
      artist.tracks.append(track);
    }
    const QJsonObject pager = result.value("pager").toObject();
    const int perPage = pager.value("perPage").toInt(pager.value("per_page").toInt());
    const int total = pager.value("total").toInt();
    const bool more = perPage > 0 && qint64(page + 1) * perPage < total
        && !tracks.isEmpty() && (page == 0 || artist.tracks.size() > before);
    if (more && artist.tracks.size() < trackLimit && page + 1 < pageLimit) {
      loadExpandedTracks(artistId, std::move(artist), page + 1, std::move(done));
      return;
    }
    done(artist);
  });
}
