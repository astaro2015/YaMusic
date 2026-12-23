#pragma once

#include "ArtistService.h"
#include "TrackListModelBase.h"
#include <QHash>
#include <QString>
#include <QVariant>

class ArtistModel final : public TrackListModelBase {
  Q_OBJECT
  Q_PROPERTY(bool hasAdditionalTracks READ hasAdditionalTracks NOTIFY artistContentChanged)
  Q_PROPERTY(bool hasPopularTracks READ hasPopularTracks NOTIFY artistContentChanged)
  Q_PROPERTY(bool trackExpansionFailed READ trackExpansionFailed NOTIFY artistContentChanged)

public:
  enum Roles {
    IdRole = Qt::UserRole + 1,
    TitleRole,
    ArtistRole,
    ArtistIdRole,
    AlbumRole,
    AlbumIdRole,
    CoverUriRole,
    DurationMsRole,
    // Все исполнители трека: список карт {"id", "name"} для ссылок в строке.
    ArtistsRole
  };

  explicit ArtistModel(QObject *parent = nullptr);
  QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;
  bool hasAdditionalTracks() const { return m_artist.tracks.size() > m_artist.popularTrackCount; }
  bool hasPopularTracks() const { return m_artist.popularTrackCount > 0; }
  bool trackExpansionFailed() const { return m_artist.trackExpansionFailed; }
  void setArtist(const ArtistDetails &artist);
  void clear();
  QString id() const;
  QString name() const;
  QString coverUri() const;
  QString description() const;
  QString genres() const;

signals:
  void artistContentChanged();

private:
  ArtistDetails m_artist;
};