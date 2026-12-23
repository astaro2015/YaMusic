#pragma once

#include "../../Models/Track.h"
#include "../MemoryCache.h"
#include "../YandexServiceBase.h"
#include <QList>
#include <QString>
#include <functional>

struct ArtistDetails {
  QString id;
  QString requestedId; // distinguishes redirects/aliases from stale replies
  QString name;
  QString coverUri;
  QString description;
  QList<QString> genres;
  QList<Track> tracks;
  int popularTrackCount = 0; // prefix explicitly identified by brief-info
  bool trackExpansionFailed = false;
  QList<Album> popularAlbums;
  Album newRelease;
  QList<Artist> similarArtists;
};

class ArtistService : public YandexServiceBase {
  Q_OBJECT

public:
  explicit ArtistService(YandexAuth *auth, QObject *parent = nullptr);
  void loadArtist(const QString &id);
  void loadArtistAlbums(const QString &artistId, bool ratingOrder = false);
  void loadSimilarArtists(const QString &artistId);
  void invalidateListRequests() { ++m_listGeneration; }

signals:
  void artistReceived(const ArtistDetails &artist);
  void artistExtrasReceived(const ArtistDetails &artist);
  void artistLoadFailed(const QString &artistId, const QString &message);
  void artistAlbumsReceived(const QString &artistId, const QList<Album> &albums);
  void similarArtistsReceived(const QString &artistId, const QList<Artist> &artists);
  void errorOccurred(const QString &message);
  void artistAlbumsFailed(const QString &artistId, const QString &message);
  void similarArtistsFailed(const QString &artistId, const QString &message);

private:
  void loadExpandedTracks(const QString &artistId, ArtistDetails artist, int page, quint64 generation,
                          std::function<void(const ArtistDetails &)> done);
  quint64 m_artistGeneration = 0;
  quint64 m_listGeneration = 0;
  MemoryCache<ArtistDetails> m_artistCache;
  MemoryCache<QList<Album>> m_albumsCache;
};