#include "../BoundedReply.h"
#include "PersonalLanding.h"

#include "../Auth/YandexAuth.h"
#include "../Parsers.h"
#include "../YandexClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QHash>
#include <QSet>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>

namespace {
const QString LandingBlocks =
    "personalplaylists,promotions,new-releases,new-playlists,mixes,playlists,podcasts";

const QStringList PlaylistSectionTypes = {"personal-playlists", "new-playlists", "playlists",
                                          "editorial-playlists"};

} // namespace

PersonalLanding::PersonalLanding(YandexAuth *auth, QObject *parent)
    : QObject(parent), m_auth(auth), m_yandexClient(new YandexClient(this)) {
  Q_ASSERT(m_auth);
}

void PersonalLanding::load() {
  if (!m_auth->isAuthenticated()) {
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  m_yandexClient->setToken(m_auth->token());
  QUrlQuery query;
  query.addQueryItem("blocks", LandingBlocks);
  const QString path = "/landing3?" + query.toString(QUrl::FullyEncoded);
  QNetworkReply *reply = m_yandexClient->get(path);

  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    const QByteArray data = boundedReadAll(reply);

    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      emit errorOccurred(reply->errorString());
      reply->deleteLater();
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      emit errorOccurred("Ошибка JSON landing3");
      reply->deleteLater();
      return;
    }

    const QJsonObject result = unwrapResult(document);
    const QJsonArray blocks = result.value("blocks").toArray();
    QList<PersonalLandingSection> sections;
    QList<PersonalPlaylist> allPlaylists;
    QList<Podcast> allPodcasts;
    QSet<QString> playlistIds;

    for (const QJsonValue &value : blocks) {
      if (!value.isObject()) continue;
      const QJsonObject block = value.toObject();
      PersonalLandingSection section = parseSection(block);

      // Для секций с альбомами (new-releases) извлекаем альбомы из items.
      if (section.type == "new-releases") {
        for (const PersonalLandingItem &item : section.items) {
          if (item.type != "album") continue;
          Album album = parseAlbum(item.data);
          if (album.id.isEmpty() && album.title.isEmpty()) continue;
          section.albums.append(album);
        }
      }

      // Для секций с плейлистами преобразуем items -> playlists внутри секции.
      if (PlaylistSectionTypes.contains(section.type)) {
        for (const PersonalLandingItem &item : section.items) {
          if (item.type != "personal-playlist" && item.type != "playlist") continue;
          const PersonalPlaylist playlist = parsePersonalPlaylist(item);
          if (playlist.title.isEmpty()) continue;

          // Плейлист должен находиться внутри своей секции.
          section.playlists.append(playlist);

          // Отдельный плоский кэш всех плейлистов.
          QString key = playlist.id;

          if (key.isEmpty()) {
            key = item.id;
          }

          if (key.isEmpty()) continue;
          if (playlistIds.contains(key)) continue;
          playlistIds.insert(key);
          allPlaylists.append(playlist);
        }
      }

      // Для секций с подкастами извлекаем подкасты из items.
      if (section.type == "podcasts") {
        for (const PersonalLandingItem &item : section.items) {
          if (item.type != "podcast") continue;
          const Podcast podcast = parsePodcast(item.data);
          if (podcast.id.isEmpty() && podcast.title.isEmpty()) continue;
          allPodcasts.append(podcast);
        }
      }

      sections.append(section);
    }

    // Сначала отдаём полноценные секции.
    emit loaded(sections);

    // Дополнительно сохраняем плоский список для других потребителей.
    if (!allPodcasts.isEmpty()) {
      emit podcastsReceived(allPodcasts);
    }

    // Дополнительно сохраняем плоский список для других потребителей.
    if (!allPlaylists.isEmpty()) {
      emit personalPlaylistsReceived(allPlaylists);
    }

    reply->deleteLater();
  });
}

PersonalLandingItem PersonalLanding::parseItem(const QJsonObject &object) const {
  PersonalLandingItem item;
  item.id = object.value("id").toString();
  item.type = object.value("type").toString();
  item.data = object.value("data").toObject();
  return item;
}

PersonalLandingSection PersonalLanding::parseSection(const QJsonObject &object) const {
  PersonalLandingSection section;
  section.id = object.value("id").toString();
  section.title = object.value("title").toString();
  section.type = object.value("type").toString();
  section.typeForFrom = object.value("typeForFrom").toString();
  section.description = object.value("description").toString();
  QJsonArray entities = object.value("entities").toArray();

  if (entities.isEmpty()) {
    entities = object.value("items").toArray();
  }

  for (const QJsonValue &value : entities) {
    if (!value.isObject()) continue;
    section.items.append(parseItem(value.toObject()));
  }

  return section;
}

PersonalPlaylist PersonalLanding::parsePersonalPlaylist(const PersonalLandingItem &item) const {
  PersonalPlaylist playlist;
  QJsonObject object = item.data;

  if (object.contains("data") && object.value("data").isObject()) {
    object = object.value("data").toObject();
  }

  if (object.contains("playlist") && object.value("playlist").isObject()) {
    object = object.value("playlist").toObject();
  }

  playlist.title = object.value("title").toString();
  playlist.description = object.value("description").toString();
  playlist.trackCount = object.value("trackCount").toInt();
  playlist.kind = object.value("kind").toInt();
  const qint64 uid = object.value("uid").toInteger();

  if (uid > 0) {
    playlist.uid = QString::number(uid);
  }

  if (!playlist.uid.isEmpty() && playlist.kind > 0) {
    playlist.id = playlist.uid + ":" + QString::number(playlist.kind);
  } else {
    playlist.id = item.id;
  }

  playlist.coverUri = object.value("coverUri").toString();

  if (playlist.coverUri.isEmpty()) {
    playlist.coverUri = object.value("cover").toObject().value("uri").toString();
  }

  return playlist;
}

Podcast PersonalLanding::parsePodcast(const QJsonObject &object) const {
  QJsonObject obj = object;

  if (obj.contains("data") && obj.value("data").isObject()) {
    obj = obj.value("data").toObject();
  }

  if (obj.contains("podcast") && obj.value("podcast").isObject()) {
    obj = obj.value("podcast").toObject();
  }

  Podcast podcast;
  podcast.id = ::parseId(obj);
  podcast.title = obj.value("title").toString();
  podcast.description = obj.value("description").toString();
  podcast.coverUri = ::parseCoverUri(obj);
  return podcast;
}
void PersonalLanding::loadWheel() {
  if (!m_auth->isAuthenticated()) {
    emit errorOccurred("Токен Яндекс Музыки не установлен");
    return;
  }

  m_yandexClient->setToken(m_auth->token());
  QNetworkReply *reply =
      m_yandexClient->post(QStringLiteral("/wheel/new"), QJsonObject());

  if (reply == nullptr) {
    emit errorOccurred("Не удалось создать запрос Колеса");
    return;
  }

  connect(reply, &QNetworkReply::finished, this, [this, reply]() {
    const QByteArray data = boundedReadAll(reply);
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      emit errorOccurred(reply->errorString());
      reply->deleteLater();
      return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
      emit errorOccurred("Ошибка JSON /wheel/new");
      reply->deleteLater();
      return;
    }

    const QJsonObject result = unwrapResult(document);
    const QJsonArray items = result.value("items").toArray();
    QVariantList out;

    for (const QJsonValue &value : items) {
      if (!value.isObject()) continue;
      const QJsonObject item = value.toObject();
      const QString type = item.value("type").toString();
      const QString id = item.value("id").toString();
      const QJsonObject data = item.value("data").toObject();

      QString title;
      QString coverUri;
      QString station;
      QString color;
      QString description;

      if (type.compare(QLatin1String("wave"), Qt::CaseInsensitive) == 0) {
        const QJsonObject wave = data.value("wave").toObject();
        const QJsonObject agent = data.value("agent").toObject();
        title = wave.value("name").toString();
        if (title.isEmpty()) title = QStringLiteral("Волна");
        const QJsonObject agentCover = agent.value("cover").toObject();
        // URI обложки лежит прямо в agent.cover.uri (без префикса http).
        coverUri = agentCover.value("uri").toString();
        // Цвет фона круга волны — как в mashiro: agent.cover.color.
        color = agentCover.value("color").toString();
        // Подпись: сначала своя у волны, затем общая у элемента.
        description = wave.value("description").toString();
        if (description.isEmpty()) {
          description = item.value("description").toString();
        }
        const QJsonArray seeds = wave.value("seeds").toArray();
        if (!seeds.isEmpty()) station = seeds.first().toString();
      } else if (type.compare(QLatin1String("album"), Qt::CaseInsensitive) == 0) {
        const QJsonObject album = data.value("album").toObject();
        title = album.value("title").toString();
        coverUri = parseCoverUri(album);
        color = album.value("cover").toObject().value("color").toString();
        description = item.value("description").toString();
      } else if (type.compare(QLatin1String("playlist"), Qt::CaseInsensitive) == 0 ||
                 type.compare(QLatin1String("personal-playlist"), Qt::CaseInsensitive) == 0) {
        const QJsonObject playlist = data.value("playlist").toObject();
        title = playlist.value("title").toString();
        coverUri = parseCoverUri(playlist);
        description = item.value("description").toString();
      } else if (type.compare(QLatin1String("track"), Qt::CaseInsensitive) == 0) {
        const QJsonObject track = data.value("track").toObject();
        title = track.value("title").toString();
        coverUri = track.value("coverUri").toString();
        description = item.value("description").toString();
      }

      QVariantMap map;
      map.insert("id", id);
      map.insert("type", type.toLower());
      map.insert("title", title);
      map.insert("coverUri", coverUri);
      map.insert("station", station);
      map.insert("color", color);
      map.insert("description", description);
      out.append(map);
    }

    emit wheelReceived(out);
    reply->deleteLater();
  });
}


void PersonalLanding::loadReleaseIds(std::function<void(QStringList, QString)> done) {
  if (!m_auth->isAuthenticated()) { done({}, QStringLiteral("Нет авторизации")); return; }
  m_yandexClient->setToken(m_auth->token());
  auto *reply = m_yandexClient->get("/landing3/new-releases");
  QTimer::singleShot(15000, reply, [reply]() { if (!reply->isFinished()) reply->abort(); });
  connect(reply, &QNetworkReply::finished, this, [reply, done]() {
    const auto doc = QJsonDocument::fromJson(boundedReadAll(reply));
    const auto error = boundedReplyError(reply) != QNetworkReply::NoError ? reply->errorString() : QString();
    reply->deleteLater();
    if (!error.isEmpty()) { done({}, error); return; }
    const auto list = unwrapResult(doc).value("newReleases");
    if (!list.isArray()) { done({}, QStringLiteral("Нет списка newReleases")); return; }
    QStringList ids; QSet<QString> seen;
    for (const auto &v : list.toArray()) {
      const QString id = v.isString() ? v.toString() : (v.isDouble() ? QString::number(v.toInteger()) : parseId(v.toObject()));
      bool ok = false; const auto number = id.toLongLong(&ok);
      if (ok && number > 0 && !seen.contains(id)) { seen.insert(id); ids.append(id); }
    }
    done(ids, {});
  });
}
void PersonalLanding::loadReleaseAlbums(const QStringList &ids, std::function<void(QList<Album>, QString)> done) {
  if (!m_auth->isAuthenticated()) { done({}, QStringLiteral("Нет авторизации")); return; }
  m_yandexClient->setToken(m_auth->token());
  QUrlQuery form; form.addQueryItem("album-ids", ids.join(','));
  auto *reply = m_yandexClient->postForm("/albums", form);
  QTimer::singleShot(15000, reply, [reply]() { if (!reply->isFinished()) reply->abort(); });
  connect(reply, &QNetworkReply::finished, this, [reply, ids, done]() {
    const auto doc = QJsonDocument::fromJson(boundedReadAll(reply));
    const auto error = boundedReplyError(reply) != QNetworkReply::NoError ? reply->errorString() : QString();
    reply->deleteLater();
    if (!error.isEmpty()) { done({}, error); return; }
    const auto result = doc.object().value("result");
    if (!result.isArray()) { done({}, QStringLiteral("Некорректный список альбомов")); return; }
    QHash<QString, Album> byId;
    for (const auto &v : result.toArray()) { const auto a = parseAlbum(v.toObject()); if (!a.id.isEmpty()) byId.insert(a.id, a); }
    QList<Album> albums;
    for (const auto &id : ids) if (byId.contains(id)) albums.append(byId.value(id));
    done(albums, {});
  });
}
void PersonalLanding::loadReleaseTracks(const QString &id, std::function<void(QList<Track>, QString)> done) {
  if (!m_auth->isAuthenticated()) { done({}, QStringLiteral("Нет авторизации")); return; }
  m_yandexClient->setToken(m_auth->token());
  auto *reply = m_yandexClient->get(QStringLiteral("/albums/%1/with-tracks").arg(id));
  QTimer::singleShot(15000, reply, [reply]() { if (!reply->isFinished()) reply->abort(); });
  connect(reply, &QNetworkReply::finished, this, [reply, done]() {
    const auto doc = QJsonDocument::fromJson(boundedReadAll(reply));
    const auto error = boundedReplyError(reply) != QNetworkReply::NoError ? reply->errorString() : QString();
    reply->deleteLater();
    if (!error.isEmpty()) { done({}, error); return; }
    const auto album = unwrapResult(doc);
    if (album.isEmpty()) { done({}, QStringLiteral("Пустой ответ альбома")); return; }
    QList<Track> tracks;
    for (const auto &volume : album.value("volumes").toArray()) tracks.append(parseTrackArray(volume.toArray()));
    if (tracks.isEmpty()) tracks = parseTrackArray(album.value("tracks").toArray());
    done(tracks, {});
  });
}
