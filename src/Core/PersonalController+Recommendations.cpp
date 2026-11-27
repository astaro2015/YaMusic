#include "PersonalController.h"
#include "../Playback/PlaybackController.h"
#include <QPointer>
#include <QTimer>

void PersonalController::connectRecommendations() {
  connect(m_personalLanding, &PersonalLanding::loaded, this,
          [this](const QList<PersonalLandingSection> &sections) {
            m_loadingRecommendations = false;
            emit loadingRecommendationsChanged();
            m_recommendationSections = sections;
            QList<PersonalPlaylist> playlists;

            for (const PersonalLandingSection &section : sections) {
              for (const PersonalPlaylist &playlist : section.playlists) {
                if (playlist.uid.isEmpty()) continue;
                playlists.append(playlist);
              }
            }

            m_recommendationPlaylists = playlists;

            m_personalPlaylistsModel->setSections(sections);

            emit recommendationsLoaded();
            emit statusChanged(
                QStringLiteral("Загружено блоков рекомендаций: %1").arg(sections.size()));
          });

  connect(m_personalLanding, &PersonalLanding::podcastsReceived, this,
          [this](const QList<Podcast> &podcasts) {
            m_podcasts = podcasts;
            emit podcastsChanged();

            if (!podcasts.isEmpty()) {
              emit statusChanged(
                  QStringLiteral("Подкастов загружено: %1").arg(podcasts.size()));
            }
          });

  connect(m_personalLanding, &PersonalLanding::wheelReceived, this,
          [this](const QVariantList &items) {
            m_wheelItems = items;
            emit wheelItemsChanged();
            if (!items.isEmpty()) {
              emit statusChanged(
                  QStringLiteral("Колесо: элементов %1").arg(items.size()));
            }
          });

  connect(m_personalLanding, &PersonalLanding::errorOccurred, this, [this](const QString &message) {
m_loadingRecommendations = false;
  emit loadingRecommendationsChanged();
  m_recommendationSections.clear();
  m_recommendationPlaylists.clear();
  m_podcasts.clear();
  emit podcastsChanged();

  m_personalPlaylistsModel->clear();

    emit statusChanged(QStringLiteral("Ошибка загрузки рекомендаций: %1").arg(message));
  });
}

void PersonalController::loadRecommendations() {
  if (m_loadingRecommendations) {
    return;
  }

  m_loadingRecommendations = true;
  emit loadingRecommendationsChanged();
  m_recommendationSections.clear();
  m_recommendationPlaylists.clear();
  m_podcasts.clear();
  emit podcastsChanged();

  m_personalPlaylistsModel->clear();

  emit statusChanged("Загрузка рекомендаций...");
  m_personalLanding->load();
  m_newPlaylistsService->load();
}

void PersonalController::selectPersonalPlaylist(const QString &uid, int kind) {
  const QString playlistUid = uid.trimmed();

  if (playlistUid.isEmpty() || kind <= 0) {
    emit statusChanged("Некорректный плейлист");
    return;
  }

  PersonalPlaylist selectedPlaylist;

  for (const PersonalPlaylist &playlist : m_recommendationPlaylists) {
    if (playlist.uid == playlistUid && playlist.kind == kind) {
      selectedPlaylist = playlist;
      break;
    }
  }

  if (selectedPlaylist.uid.isEmpty()) {
    for (const PersonalLandingSection &section : m_recommendationSections) {
      for (const PersonalPlaylist &playlist : section.playlists) {
        if (playlist.uid == playlistUid && playlist.kind == kind) {
          selectedPlaylist = playlist;
          break;
        }
      }

      if (!selectedPlaylist.uid.isEmpty()) {
        break;
      }
    }
  }

  if (selectedPlaylist.uid.isEmpty()) {
    emit statusChanged("Плейлист не найден");
    return;
  }

  m_myWaveQueueActive = false;
  m_waitingForMoreMyWave = false;
  emit personalPlaylistSelected(selectedPlaylist);
}
void PersonalController::loadWheel() {
  m_wheelItems.clear();
  emit wheelItemsChanged();
  emit statusChanged("Загрузка Колеса...");
  m_personalLanding->loadWheel();
}

QVariantList PersonalController::wheelItems() const {
  return m_wheelItems;
}

QVariantList PersonalController::newReleasesAlbums() const {
  QVariantList out;

  for (const PersonalLandingSection &section : m_recommendationSections) {
    if (section.type != "new-releases") continue;

    for (const Album &album : section.albums) {
      QVariantMap object;
      object.insert("albumId", album.id);
      object.insert("title", album.title);
      object.insert("coverUri", album.coverUri);
      object.insert("year", album.year);
      out.append(object);
    }
    break;
  }

  return out;
}


void PersonalController::loadReleases() {
  if (m_releasesBusy || m_releaseQueueBusy) return;
  m_releasesBusy = true; m_releasesStatus = QStringLiteral("Загрузка списка релизов…");
  emit releasesChanged();
  const QPointer<PersonalController> guard(this);
  m_personalLanding->loadReleaseIds([guard](QStringList ids, QString error) {
    if (!guard) return;
    auto *self = guard.data();
    self->m_releasesBusy = false;
    if (!error.isEmpty()) {
      self->m_releasesStatus = QStringLiteral("Не удалось обновить полный список: %1. Показаны ранее доступные релизы.").arg(error);
      if (self->m_releases.isEmpty()) self->m_releases = self->newReleasesAlbums();
      emit self->releasesChanged(); return;
    }
    self->m_releaseIds = ids; self->m_releaseOffset = 0; self->m_releases.clear();
    self->m_releasesStatus = ids.isEmpty() ? QStringLiteral("Сервис не вернул новых релизов") : QString();
    emit self->releasesChanged();
    self->loadMoreReleases();
  });
}
void PersonalController::loadMoreReleases() {
  if (m_releasesBusy || m_releaseQueueBusy || !releasesHaveMore()) return;
  m_releasesBusy = true;
  const auto ids = m_releaseIds.mid(m_releaseOffset, 50);
  m_releasesStatus = QStringLiteral("Загрузка альбомов…"); emit releasesChanged();
  const QPointer<PersonalController> guard(this);
  m_personalLanding->loadReleaseAlbums(ids, [guard, ids](QList<Album> albums, QString error) {
    if (!guard) return;
    auto *self = guard.data(); self->m_releasesBusy = false;
    if (!error.isEmpty()) { self->m_releasesStatus = error; emit self->releasesChanged(); return; }
    self->m_releaseOffset += ids.size();
    for (const auto &a : albums) self->m_releases.append(QVariantMap{{"albumId", a.id}, {"title", a.title}, {"coverUri", a.coverUri}, {"year", a.year}});
    self->m_releasesStatus = QStringLiteral("Показано %1 из %2 альбомов").arg(self->m_releases.size()).arg(self->m_releaseIds.size());
    if (albums.size() < ids.size()) self->m_releasesStatus += QStringLiteral(" (часть альбомов недоступна)");
    emit self->releasesChanged();
  });
}
void PersonalController::playAllReleases() {
  if (m_releaseQueueBusy || m_releasesBusy) return;
  m_queueReleaseIds = m_releaseIds;
  if (m_queueReleaseIds.isEmpty()) for (const auto &a : m_releases) {
    const auto id = a.toMap().value("albumId").toString(); if (!id.isEmpty()) m_queueReleaseIds.append(id);
  }
  if (m_queueReleaseIds.isEmpty()) return;
  m_releaseQueueBusy = true; m_queueReleaseOffset = 0; m_queueReleaseErrors = 0;
  m_releaseTracks.clear(); m_releaseTrackIds.clear();
  loadNextReleaseForQueue(++m_releaseQueueGeneration);
}
void PersonalController::cancelReleaseQueue() {
  if (!m_releaseQueueBusy) return;
  ++m_releaseQueueGeneration; m_releaseQueueBusy = false; m_releaseTracks.clear(); m_releaseTrackIds.clear();
  m_releasesStatus = QStringLiteral("Подготовка очереди отменена"); emit releasesChanged();
}
void PersonalController::loadNextReleaseForQueue(int generation) {
  if (!m_releaseQueueBusy || generation != m_releaseQueueGeneration) return;
  if (m_queueReleaseOffset >= m_queueReleaseIds.size()) {
    m_releaseQueueBusy = false;
    const auto tracks = m_releaseTracks; m_releaseTracks.clear(); m_releaseTrackIds.clear();
    m_releasesStatus = QStringLiteral("Треков в подборке: %1; ошибок загрузки альбомов: %2").arg(tracks.size()).arg(m_queueReleaseErrors);
    emit releasesChanged();
    if (!tracks.isEmpty()) {
      deactivateMyWave();
      m_playbackController->setShuffleEnabled(false);
      m_playbackController->playFromSource(tracks, 0, QStringLiteral("Новые релизы"), QStringLiteral("new-releases"));
    }
    return;
  }
  const QString id = m_queueReleaseIds.at(m_queueReleaseOffset++);
  m_releasesStatus = QStringLiteral("Подготовка очереди: альбом %1 из %2; треков %3").arg(m_queueReleaseOffset).arg(m_queueReleaseIds.size()).arg(m_releaseTracks.size());
  emit releasesChanged();
  const QPointer<PersonalController> guard(this);
  m_personalLanding->loadReleaseTracks(id, [guard, generation](QList<Track> tracks, QString error) {
    if (!guard || !guard->m_releaseQueueBusy || generation != guard->m_releaseQueueGeneration) return;
    if (!error.isEmpty()) ++guard->m_queueReleaseErrors;
    for (const auto &track : tracks) {
      if (!track.available || track.id.isEmpty() || guard->m_releaseTrackIds.contains(track.id)) continue;
      guard->m_releaseTrackIds.insert(track.id); guard->m_releaseTracks.append(track);
    }
    QTimer::singleShot(0, guard.data(), [guard, generation]() { if (guard) guard->loadNextReleaseForQueue(generation); });
  });
}
