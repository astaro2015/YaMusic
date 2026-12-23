#include "ArtistController.h"
#include "../Playback/PlaybackController.h"
#include "../Queue/QueueService.h"
#include "../Yandex/Catalog/AlbumService.h"
#include "../Yandex/Catalog/ArtistService.h"
#include <algorithm>

ArtistController::ArtistController(ArtistService *artistService, ArtistService *radioService, AlbumService *albumService,
                                   PlaybackController *playbackController, QObject *parent)
    : QObject(parent), m_artistService(artistService), m_radioService(radioService), m_albumService(albumService),
      m_playbackController(playbackController), m_artistModel(new ArtistModel(this)),
      m_albumsModel(new ArtistAlbumsModel(this)), m_similarArtistsModel(new SimilarArtistsModel(this)) {
  Q_ASSERT(m_artistService != nullptr);
  Q_ASSERT(m_radioService != nullptr);
  Q_ASSERT(m_albumService != nullptr);
  Q_ASSERT(m_playbackController != nullptr);

  connect(m_artistService, &ArtistService::artistReceived, this,
          [this](const ArtistDetails &artist) {
            if ((artist.requestedId.isEmpty() ? artist.id : artist.requestedId) != m_requestedArtistId) return;
            m_loading = false;
            m_artistId = artist.id;
            m_artistName = artist.name;

            m_artistCoverUri = artist.coverUri;

            // В brief-info обложка может быть пустой — берём
            // обложку первого трека, а если и её нет,
            // то обложку популярного альбома.
            if (m_artistCoverUri.isEmpty()) {
              for (const Track &track : artist.tracks) {
                if (!track.coverUri.isEmpty()) {
                  m_artistCoverUri = track.coverUri;
                  break;
                }
              }
            }

            if (m_artistCoverUri.isEmpty()) {
              for (const Album &album : artist.popularAlbums) {
                if (!album.coverUri.isEmpty()) {
                  m_artistCoverUri = album.coverUri;
                  break;
                }
              }
            }

            m_artistDescription = artist.description;
            m_artistGenres = artist.genres.join(", ");
            m_newRelease = artist.newRelease;
            m_artistModel->setArtist(artist);

            // Не затираем модели альбомов популярной выборкой,
            // если полный список (direct-albums) уже пришёл —
            // иначе гонка между artistReceived и artistAlbumsReceived
            // оставляет на странице только популярные (или пусто).
            if (!m_fullAlbumsReceived) {
              m_allAlbums = artist.popularAlbums;
              applyAlbumFilter();
            }

            m_similarArtistsModel->setArtists(artist.similarArtists);

            emit loadingChanged();
            emit artistChanged();
            emit statusChanged(QStringLiteral("Исполнитель загружен: %1").arg(artist.name));
          });

  connect(m_artistService, &ArtistService::artistExtrasReceived, this,
          [this](const ArtistDetails &artist) {
            if (artist.requestedId != m_requestedArtistId || artist.id != m_artistId) return;
            m_newRelease = artist.newRelease;
            if (m_artistCoverUri.isEmpty()) {
              for (const Album &album : artist.popularAlbums) {
                if (!album.coverUri.isEmpty()) { m_artistCoverUri = album.coverUri; break; }
              }
            }
            if (!m_fullAlbumsReceived) {
              m_allAlbums = artist.popularAlbums;
              applyAlbumFilter();
            }
            m_similarArtistsModel->setArtists(artist.similarArtists);
            emit artistChanged();
          });

  connect(m_artistService, &ArtistService::artistLoadFailed, this, [this](const QString &id, const QString &message) {
    if (id != m_requestedArtistId) return;
    m_loading = false;
    emit loadingChanged();
    emit statusChanged(QStringLiteral("Ошибка загрузки исполнителя: %1").arg(message));
  });

  connect(m_artistService, &ArtistService::artistAlbumsReceived, this,
          [this](const QString &artistId, const QList<Album> &albums) {
            if (artistId == m_requestedArtistId) {
              m_fullAlbumsReceived = true;
              m_allAlbums = albums;
              applyAlbumFilter();
            }
          });

  connect(m_radioService, &ArtistService::artistAlbumsReceived, this,
          [this](const QString &artistId, const QList<Album> &albums) {
            if (m_radioActive && m_radioLoading && artistId == m_radioCurrentArtistId)
              startLoadingRadioAlbums(albums);
          });

  connect(m_radioService, &ArtistService::similarArtistsReceived, this,
          [this](const QString &artistId, const QList<Artist> &artists) {
            if (!m_radioActive || artistId != m_radioCurrentArtistId) {
              return;
            }

            QList<Artist> cleaned;
            for (const Artist &artist : artists) {
              if (artist.id.isEmpty()) continue;
              cleaned.append(artist);
            }

            m_radioSimilarPool = cleaned;
            m_radioSimilarLoaded = true;

            if (m_radioWaitingForSimilar) {
              m_radioWaitingForSimilar = false;
              continueRadioToNextArtist();
            }
          });

  connect(m_albumService, &AlbumService::albumReceived, this,
          [this](const AlbumDetails &details) {
            if (!m_radioActive || !m_radioLoading) {
              return;
            }

            const QString id = details.album.id;
            if (id.isEmpty() || m_pendingAlbumIds.isEmpty()) {
              return;
            }

            // Загружаем альбомы последовательно, сохраняя их порядок.
            if (m_pendingAlbumIds.first() != id) {
              emit statusChanged(QStringLiteral("Радио: сервер вернул другой альбом"));
              m_pendingAlbumIds.removeFirst();
              if (!m_pendingAlbumIds.isEmpty()) { loadRadioAlbum(m_pendingAlbumIds.first()); return; }
              m_radioLoading = false;
              emit radioLoadingChanged();
              continueIfStalled();
              return;
            }
            m_pendingAlbumIds.removeFirst();

            const auto generation = m_radioGeneration;
            appendRadioAlbumTracks(details.tracks);
            if (!m_radioActive || generation != m_radioGeneration) return;

            if (m_pendingAlbumIds.isEmpty()) {
              m_radioLoading = false;
              emit radioLoadingChanged();
              continueIfStalled();
            } else {
              loadRadioAlbum(m_pendingAlbumIds.first());
            }
          });
  connect(m_albumService, &AlbumService::errorOccurred, this, [this](const QString &message) {
    if (!m_radioActive || !m_radioLoading || m_pendingAlbumIds.isEmpty()) return;
    emit statusChanged(QStringLiteral("Радио: пропущен альбом: %1").arg(message));
    m_pendingAlbumIds.removeFirst();
    if (!m_pendingAlbumIds.isEmpty()) { loadRadioAlbum(m_pendingAlbumIds.first()); return; }
    m_radioLoading = false;
    emit radioLoadingChanged();
    continueIfStalled();
  });
  connect(m_radioService, &ArtistService::artistAlbumsFailed, this,
          [this](const QString &id, const QString &) {
    if (m_radioActive && m_radioCurrentArtistId == id)
      startLoadingRadioAlbums(id == m_artistId ? m_allAlbums : QList<Album>{});
  });
  connect(m_radioService, &ArtistService::similarArtistsFailed, this,
          [this](const QString &id, const QString &) {
    if (!m_radioActive || m_radioCurrentArtistId != id) return;
    m_radioSimilarLoaded = true;
    m_radioSimilarPool.clear();
    if (m_radioWaitingForSimilar) continueRadioToNextArtist();
  });
  auto *queue = m_playbackController->queueService();
  connect(queue, &QueueService::queueChanged, this, [this, queue]() {
    if (m_radioActive && queue->sourceType() != QStringLiteral("artistRadio")) endRadioArtist();
  });

}

void ArtistController::loadArtist(const QString &id) {
  const QString artistId = id.trimmed();

  if (artistId.isEmpty()) {
    emit statusChanged("ID исполнителя не указан");
    return;
  }

  if (m_loading && artistId == m_requestedArtistId) return;

  m_loading = true;
  emit loadingChanged();
  m_requestedArtistId = artistId;
  m_fullAlbumsReceived = false;
  m_artistId.clear();
  m_artistName.clear();
  m_artistCoverUri.clear();
  m_artistDescription.clear();
  m_artistGenres.clear();
  m_newRelease = {};
  m_albumFilterType.clear();
  m_allAlbums.clear();
  m_artistModel->clear();
  m_albumsModel->clear();
  m_similarArtistsModel->clear();
  emit artistChanged();
  emit albumFilterChanged();
  emit statusChanged(QStringLiteral("Загрузка исполнителя: %1").arg(artistId));
  m_artistService->loadArtist(artistId);
  m_artistService->loadArtistAlbums(artistId);
}

void ArtistController::selectTrack(int index) {
  const Track track = m_artistModel->trackAt(index);

  if (track.id.isEmpty()) {
    emit statusChanged("Некорректный трек исполнителя");
    return;
  }

  emit trackSelected(track);
  m_playbackController->playFromSource(m_artistModel->tracks(), index, m_artistName, "artist");
}

void ArtistController::selectSimilarArtist(int index) {
  const Artist artist = m_similarArtistsModel->artistAt(index);

  if (artist.id.isEmpty()) {
    emit statusChanged("Некорректный похожий исполнитель");
    return;
  }

  emit similarArtistSelected(artist.id);
}

void ArtistController::playArtist() {
  startArtistRadio();
}

void ArtistController::continueFromAlbumRadio(const QString &artistId, const QString &artistName,
                                              const QStringList &playedTrackIds) {
  const QString id = artistId.trimmed();

  if (id.isEmpty()) {
    emit statusChanged("Нет исполнителя для продолжения альбома");
    return;
  }

  m_radioActive = false;
  m_radioService->invalidateListRequests();
  m_albumService->cancelLoad();
  m_radioVisitedArtists.clear();
  m_radioQueuedTrackIds.clear();

  for (const QString &trackId : playedTrackIds) {
    if (!trackId.isEmpty()) {
      m_radioQueuedTrackIds.insert(trackId);
    }
  }

  // Альбом уже играл — продолжаем с него, не перезапуская очередь.
  m_radioPlaying = true;
  m_radioNeedsResume = true;
  m_radioWaitingForSimilar = false;
  m_radioSimilarPool.clear();

  QueueService *queue = m_playbackController->queueService();
  queue->setSource(artistName, "artistRadio");
  queue->setRepeatMode(QueueService::RepeatOff);

  beginRadioArtist(id, artistName);
}

void ArtistController::startArtistRadio() {
  if (m_artistId.isEmpty()) {
    emit statusChanged("Нет исполнителя для радио");
    return;
  }

  m_radioActive = false;
  m_radioService->invalidateListRequests();
  m_albumService->cancelLoad();
  m_radioVisitedArtists.clear();
  m_radioQueuedTrackIds.clear();
  m_radioPlaying = false;
  m_radioNeedsResume = false;
  m_radioWaitingForSimilar = false;
  m_radioSimilarPool.clear();

  m_playbackController->stop();
  QueueService *queue = m_playbackController->queueService();
  queue->clear();
  queue->setSource(m_artistName, "artistRadio");
  queue->setRepeatMode(QueueService::RepeatOff);

  beginRadioArtist(m_artistId, m_artistName);
}

void ArtistController::beginRadioArtist(const QString &artistId, const QString &artistName) {
  const QString id = artistId.trimmed();

  if (id.isEmpty()) {
    if (m_radioActive) {
      endRadioArtist();
    }
    return;
  }

  m_radioService->invalidateListRequests();
  m_albumService->cancelLoad();
  m_radioActive = true;
  m_radioCurrentArtistId = id;
  m_radioCurrentArtistName = artistName;
  m_radioLoading = true;
  m_radioWaitingForSimilar = false;
  m_radioSimilarLoaded = false;
  ++m_radioGeneration;
  m_pendingAlbumIds.clear();
  m_radioVisitedArtists.insert(id);
  emit radioLoadingChanged();
  emit statusChanged(QStringLiteral("Радио исполнителя: %1").arg(artistName));

  // Для похожих исполнителей цепочки берём их список похожих, чтобы продолжать по ним.
  m_radioService->loadSimilarArtists(id);

  // The page is chronological; radio keeps its independent rating-order list.
  m_radioService->loadArtistAlbums(id, true);
}

void ArtistController::startLoadingRadioAlbums(const QList<Album> &albums) {
  m_pendingAlbumIds.clear();
  QSet<QString> seen;

  for (const Album &album : albums) {
    const QString id = album.id.trimmed();
    if (id.isEmpty() || seen.contains(id)) continue;
    seen.insert(id);
    m_pendingAlbumIds.append(id);
  }

  if (m_pendingAlbumIds.isEmpty()) {
    m_radioLoading = false;
    emit radioLoadingChanged();
    continueIfStalled();
    return;
  }

  loadRadioAlbum(m_pendingAlbumIds.first());
}

void ArtistController::loadRadioAlbum(const QString &albumId) {
  m_albumService->loadAlbum(albumId);
}

int ArtistController::appendRadioAlbumTracks(const QList<Track> &tracks) {
  QueueService *queue = m_playbackController->queueService();
  QList<Track> toAdd;

  for (const Track &track : tracks) {
    if (track.id.isEmpty()) continue;
    if (m_radioQueuedTrackIds.contains(track.id)) continue;
    m_radioQueuedTrackIds.insert(track.id);
    toAdd.append(track);
  }

  if (toAdd.isEmpty()) {
    return 0;
  }

  for (const Track &track : toAdd) {
    queue->addTrack(track);
  }
  queue->setSource(m_radioCurrentArtistName, "artistRadio");
  tryAdvanceRadio();
  return toAdd.size();
}

void ArtistController::tryAdvanceRadio() {
  QueueService *queue = m_playbackController->queueService();

  if (!m_radioPlaying) {
    if (queue->count() <= 0) {
      return;
    }
    m_radioPlaying = true;
    m_radioNeedsResume = false;
    if (!queue->setCurrentIndex(0)) {
      m_radioPlaying = false;
      return;
    }
    const Track first = queue->currentTrack();
    if (first.id.isEmpty()) {
      m_radioPlaying = false;
      return;
    }
    m_playbackController->playTrack(first);
    emit statusChanged(QStringLiteral("Радио исполнителя: %1").arg(m_radioCurrentArtistName));
    return;
  }

  if (!m_radioNeedsResume) {
    return;
  }

  m_radioNeedsResume = false;

  if (queue->hasNext()) {
    queue->next();
    const Track next = queue->currentTrack();
    if (!next.id.isEmpty()) {
      m_playbackController->playTrack(next);
    }
    return;
  }

  // Очередь пуста даже после добавления — значит артист не дал треков.
  m_radioNeedsResume = true;
}

void ArtistController::continueIfStalled() {
  if (!m_radioActive) {
    return;
  }

  QueueService *queue = m_playbackController->queueService();

  if (m_radioNeedsResume) {
    if (queue->hasNext()) {
      m_radioNeedsResume = false;
      queue->next();
      const Track next = queue->currentTrack();
      if (!next.id.isEmpty()) {
        m_radioPlaying = true;
        m_playbackController->playTrack(next);
      }
      return;
    }
    continueRadioToNextArtist();
    return;
  }

  // Ещё ни разу не запускались и очередь пуста — текущий артист не дал треков.
  if (!m_radioPlaying && queue->count() == 0) {
    continueRadioToNextArtist();
  }
}

void ArtistController::handleArtistRadioExhausted() {
  if (!m_radioActive) {
    return;
  }

  if (m_radioLoading || !m_pendingAlbumIds.isEmpty()) {
    // Ещё грузятся альбомы текущего артиста — дождёмся их.
    m_radioNeedsResume = true;
    return;
  }

  m_radioNeedsResume = true;
  continueRadioToNextArtist();
}

void ArtistController::continueRadioToNextArtist() {
  if (!m_radioActive) {
    return;
  }

  if (m_radioVisitedArtists.size() >= MaxRadioArtists) {
    endRadioArtist();
    return;
  }

  if (!m_radioSimilarLoaded) {
    m_radioWaitingForSimilar = true;
    return;
  }

  Artist next;
  for (const Artist &artist : m_radioSimilarPool) {
    if (artist.id.isEmpty()) continue;
    if (m_radioVisitedArtists.contains(artist.id)) continue;
    if (!m_radioCurrentArtistId.isEmpty() && artist.id == m_radioCurrentArtistId) continue;
    next = artist;
    break;
  }

  m_radioSimilarPool.clear();

  if (next.id.isEmpty()) {
    endRadioArtist();
    return;
  }

  m_radioWaitingForSimilar = false;
  beginRadioArtist(next.id, next.name);
}

void ArtistController::endRadioArtist() {
  ++m_radioGeneration;
  m_radioActive = false;
  m_radioService->invalidateListRequests();
  m_albumService->cancelLoad();
  m_radioLoading = false;
  m_radioNeedsResume = false;
  m_radioWaitingForSimilar = false;
  m_pendingAlbumIds.clear();
  emit radioLoadingChanged();
  emit statusChanged("Радио исполнителя завершено");
}

bool ArtistController::radioLoading() const {
  return m_radioLoading;
}

ArtistModel *ArtistController::artistModel() const {
  return m_artistModel;
}

ArtistAlbumsModel *ArtistController::albumsModel() const {
  return m_albumsModel;
}

SimilarArtistsModel *ArtistController::similarArtistsModel() const {
  return m_similarArtistsModel;
}

bool ArtistController::isLoading() const {
  return m_loading;
}

QString ArtistController::artistId() const {
  return m_artistId;
}

QString ArtistController::artistName() const {
  return m_artistName;
}

QString ArtistController::artistCoverUri() const {
  return m_artistCoverUri;
}

QString ArtistController::artistDescription() const {
  return m_artistDescription;
}

QString ArtistController::artistGenres() const {
  return m_artistGenres;
}

QString ArtistController::newReleaseId() const {
  return m_newRelease.id;
}

QString ArtistController::newReleaseTitle() const {
  return m_newRelease.title;
}

QString ArtistController::newReleaseCoverUri() const {
  return m_newRelease.coverUri;
}

int ArtistController::newReleaseYear() const {
  return m_newRelease.year;
}

QString ArtistController::albumFilterType() const {
  return m_albumFilterType;
}

void ArtistController::setAlbumFilterType(const QString &filterType) {
  const QString type = filterType.trimmed();

  if (type != "" && type != "album" && type != "single" && type != "compilation") {
    return;
  }

  if (m_albumFilterType == type) {
    return;
  }

  m_albumFilterType = type;
  emit albumFilterChanged();
  applyAlbumFilter();
}

void ArtistController::applyAlbumFilter() {
  QList<Album> filtered;

  for (const Album &album : m_allAlbums) {
    if (m_albumFilterType.isEmpty() || album.type == m_albumFilterType) {
      filtered.append(album);
    }
  }

  // Stable ordering for same-year releases; missing/invalid years go last.
  std::stable_sort(filtered.begin(), filtered.end(), [](const Album &a, const Album &b) {
    return std::max(0, a.year) > std::max(0, b.year);
  });
  m_albumsModel->setAlbums(filtered);
}