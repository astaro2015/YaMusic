#pragma once

#include "../../Models/PersonalPlaylist.h"
#include "../../Models/Podcast.h"
#include "../../Models/Track.h"
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <QPointer>
#include <QSet>
#include <QVariantList>

class QNetworkReply;

struct PersonalLandingItem {
  QString id;
  QString type;
  QJsonObject data;
};

struct PersonalLandingSection {
  QString id;
  QString title;
  QString type;
  QString typeForFrom;
  QString description;
  QList<PersonalLandingItem> items;
  QList<PersonalPlaylist> playlists;
  QList<Album> albums;
};

class YandexAuth;
class YandexClient;

class PersonalLanding : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantList podcastItems READ podcastItems NOTIFY podcastCatalogChanged)
  Q_PROPERTY(QString podcastQuery READ podcastQuery NOTIFY podcastCatalogChanged)
  Q_PROPERTY(QString podcastStatus READ podcastStatus NOTIFY podcastCatalogChanged)
  Q_PROPERTY(bool podcastBusy READ podcastBusy NOTIFY podcastCatalogChanged)
  Q_PROPERTY(bool podcastMore READ podcastMore NOTIFY podcastCatalogChanged)
  Q_PROPERTY(bool podcastAuthenticated READ podcastAuthenticated NOTIFY podcastCatalogChanged)

public:
  explicit PersonalLanding(YandexAuth *auth, QObject *parent = nullptr);
  void load();
  QVariantList podcastItems() const { return m_podcastItems; }
  QString podcastQuery() const { return m_podcastQuery; }
  QString podcastStatus() const { return m_podcastStatus; }
  bool podcastBusy() const { return m_podcastBusy; }
  bool podcastMore() const { return m_podcastMore; }
  bool podcastAuthenticated() const;
  Q_INVOKABLE void ensurePodcasts();
  Q_INVOKABLE void searchPodcasts(const QString &query);
  Q_INVOKABLE void loadMorePodcasts();
  void loadReleaseIds(std::function<void(QStringList, QString)> done);
  void loadReleaseAlbums(const QStringList &ids, std::function<void(QList<Album>, QString)> done);
  void loadReleaseTracks(const QString &id, std::function<void(QList<Track>, QString)> done);

  // Персональное «Колесо»: POST /wheel/new — подборки по трекам/альбомам.
  void loadWheel();

signals:
  void podcastCatalogChanged();
  void loaded(const QList<PersonalLandingSection> &sections);
  void personalPlaylistsReceived(const QList<PersonalPlaylist> &playlists);
  void podcastsReceived(const QList<Podcast> &podcasts);

  // Плоский список элементов «Колеса»: [{id, type, title, coverUri, ...}].
  void wheelReceived(const QVariantList &items);

  void errorOccurred(const QString &message);

private:
  PersonalLandingItem parseItem(const QJsonObject &object) const;
  PersonalLandingSection parseSection(const QJsonObject &object) const;
  PersonalPlaylist parsePersonalPlaylist(const PersonalLandingItem &item) const;
  Podcast parsePodcast(const QJsonObject &object) const;

  void resetPodcastCatalog();
  void requestPodcastIds();
  void requestPodcastPage();
  void podcastRequest(QNetworkReply *reply, std::function<void(const QJsonValue &)> success);
  void podcastFailure(const QString &message);
  int appendPodcastCards(const QVariantList &cards);
  QPointer<QNetworkReply> m_podcastReply;
  QPointer<QNetworkReply> m_landingReply;
  QVariantList m_podcastItems;
  QStringList m_podcastIds;
  QSet<QString> m_podcastSeen;
  QString m_podcastQuery;
  QString m_podcastStatus;
  int m_podcastOffset = 0;
  int m_podcastPage = 0;
  bool m_podcastBusy = false;
  bool m_podcastMore = false;
  bool m_podcastReady = false;
  bool m_podcastIdsLoaded = false;

  YandexAuth *m_auth = nullptr;
  YandexClient *m_yandexClient = nullptr;
};