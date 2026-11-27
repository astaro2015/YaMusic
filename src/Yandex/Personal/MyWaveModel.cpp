#include "MyWaveModel.h"

#include <QStringList>
#include <QSet>

MyWaveModel::MyWaveModel(QObject *parent)
    : TrackListModelBase(parent) {}

QVariant MyWaveModel::data(
    const QModelIndex &index,
    int role) const {

  if (!index.isValid() ||
      index.row() < 0 ||
      index.row() >= m_tracks.size()) {
    return {};
  }

  const Track &track =
      m_tracks.at(index.row());

  switch (role) {

  case IdRole:
    return track.id;

  case TitleRole:
    return track.title;

  case ArtistRole: {
    QStringList names;

    for (const Artist &artist : track.artists) {
      if (!artist.name.isEmpty()) {
        names.append(artist.name);
      }
    }

    return names.join(", ");
  }

  case ArtistIdRole:
    return track.artists.isEmpty()
        ? QString()
        : track.artists.first().id;

  case AlbumRole:
    return track.albums.isEmpty()
        ? QString()
        : track.albums.first().title;

  case AlbumIdRole:
    return track.albums.isEmpty()
        ? QString()
        : track.albums.first().id;

  case CoverUriRole:
    return track.coverUri;

  case DurationMsRole:
    return track.durationMs;

  case ArtistsRole:
    return artistsToVariantList(track.artists);

  default:
    return {};
  }
}

QHash<int, QByteArray> MyWaveModel::roleNames() const {
  return {
      {IdRole, "trackId"},
      {TitleRole, "title"},
      {ArtistRole, "artist"},
      {ArtistIdRole, "artistId"},
      {AlbumRole, "album"},
      {AlbumIdRole, "albumId"},
      {CoverUriRole, "coverUri"},
      {DurationMsRole, "durationMs"},
      {ArtistsRole, "artists"}
  };
}

void MyWaveModel::setTracks(
    const QList<Track> &tracks) {

  QList<Track> unique;
  QSet<QString> seen;
  for (const Track &track : tracks) {
    if (track.id.isEmpty() || seen.contains(track.id)) continue;
    seen.insert(track.id);
    unique.append(track);
  }
  TrackListModelBase::setTracks(unique.mid(qMax<qsizetype>(0, unique.size() - MaxHistoryTracks)));
}

void MyWaveModel::appendTracks(
    const QList<Track> &tracks) {

  QList<Track> newTracks;
  QSet<QString> seen;
  for (const Track &existing : m_sourceTracks) seen.insert(existing.id);
  for (const Track &track : tracks) {
    if (track.id.isEmpty() || seen.contains(track.id)) continue;
    seen.insert(track.id);
    newTracks.append(track);
  }

  if (m_sourceTracks.size() + newTracks.size() > MaxHistoryTracks) {
    QList<Track> merged = m_sourceTracks;
    merged.append(newTracks);
    setTracks(merged);
  } else {
    appendTracksFiltered(newTracks);
  }
}

Track MyWaveModel::lastTrack() const {

  if (m_sourceTracks.isEmpty()) {
    return {};
  }

  return m_sourceTracks.last();
}