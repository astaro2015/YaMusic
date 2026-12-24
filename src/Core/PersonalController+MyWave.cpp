#include "../Playback/PlaybackController.h"
#include "../Player/PlayerService.h"
#include "../Queue/QueueService.h"
#include "../Yandex/Personal/YandexPersonal.h"
#include "PersonalController.h"

void PersonalController::connectMyWave() {
  auto *queue = m_playbackController->queueService();
  const auto cancelPendingBatch = [this] {
    if (!m_loadingMoreMyWave) return;
    m_yandexPersonal->cancelMyWave();
    m_loadingMoreMyWave = false;
    m_waitingForMoreMyWave = false;
    m_replaceMyWaveQueue = false;
    emit loadingMoreMyWaveChanged();
  };
  connect(m_playbackController, &PlaybackController::playbackIntentCancelled, this, cancelPendingBatch);
  connect(m_playbackController, &PlaybackController::currentTrackChanged, this, [this, cancelPendingBatch] {
    // A selection made while restoring the wave wins over its pending reply.
    if (!m_myWaveQueueActive) cancelPendingBatch();
  });
  connect(queue, &QueueService::queueChanged, this, [this, queue]() {
    if ((m_myWaveQueueActive || m_loadingMoreMyWave) && queue->sourceType() != QStringLiteral("myWave"))
      deactivateMyWave();
  });
  connect(m_yandexPersonal, &YandexPersonal::myWaveReceived, this,
          [this](const QList<Track> &tracks, const QString &batchId) {
            handleMyWaveReceived(tracks, batchId);
          });

  connect(m_yandexPersonal, &YandexPersonal::errorOccurred, this, [this](const QString &message) {
    if (m_loadingMyWave) {
      m_loadingMyWave = false;
      emit loadingMyWaveChanged();
    }

    if (m_loadingMoreMyWave) {
      m_loadingMoreMyWave = false;
      emit loadingMoreMyWaveChanged();
    }

    m_waitingForMoreMyWave = false;
    m_replaceMyWaveQueue = false;
    emit statusChanged(message);
  });
}

void PersonalController::loadMyWave() {
  if (m_loadingMyWave || m_loadingMoreMyWave || m_myWaveQueueActive) {
    return;
  }

  // Browsing / account warm-up must never replace a playing queue.
  m_myWaveQueueActive = false;
  m_waitingForMoreMyWave = false;
  m_currentMyWaveTrackId.clear();
  m_myWaveTrackStarted = false;
  m_replaceMyWaveQueue = false;
  m_loadingMyWave = true;
  emit loadingMyWaveChanged();
  m_myWaveTrackBatches.clear();
  m_myWaveContinuationId.clear();
  m_aiWaveSkipFeedback.clear();
  m_myWaveModel->clear();
  // Новая сессия волны: недавно сыгранное больше не ограничение.
  m_recentMyWaveTrackIds.clear();
  m_recentMyWaveOrder.clear();

  emit statusChanged("Загрузка моей волны...");
  m_yandexPersonal->loadMyWave();
}

void PersonalController::loadMoreMyWave() {
  if (!m_myWaveQueueActive || m_loadingMyWave || m_loadingMoreMyWave) {
    return;
  }

  const QString lastTrackId = m_myWaveContinuationId;

  if (lastTrackId.isEmpty()) {
    emit statusChanged("Нет трека для продолжения My Wave");
    return;
  }

  m_loadingMoreMyWave = true;
  emit loadingMoreMyWaveChanged();
  m_waitingForMoreMyWave = true;
  emit statusChanged("Загрузка следующей части моей волны...");
  m_yandexPersonal->loadMoreMyWave(lastTrackId);
}

void PersonalController::handleMyWaveReceived(const QList<Track> &tracks, const QString &batchId) {
  if (!m_loadingMyWave && !m_loadingMoreMyWave) return;
  const QString trimmedBatchId = batchId.trimmed();

  if (tracks.isEmpty()) {
    const bool wasLoadingMore = m_loadingMoreMyWave;
    m_loadingMyWave = false;
    m_loadingMoreMyWave = false;
    m_waitingForMoreMyWave = false;
    m_replaceMyWaveQueue = false;
    emit loadingMyWaveChanged();
    emit loadingMoreMyWaveChanged();

    emit statusChanged(wasLoadingMore ? "Моя волна вернула пустую следующую партию"
                                      : "Моя волна вернула пустую партию");
    return;
  }

  m_myWaveContinuationId = tracks.last().id;
  if (!trimmedBatchId.isEmpty()) {
    for (const Track &track : tracks) {
      if (track.id.isEmpty()) continue;
      if (m_replaceMyWaveQueue || !m_myWaveTrackBatches.contains(track.id))
        m_myWaveTrackBatches.insert(track.id, trimmedBatchId);
    }
  }

  const bool isMoreBatch = m_loadingMoreMyWave;
  m_loadingMyWave = false;
  m_loadingMoreMyWave = false;
  emit loadingMyWaveChanged();
  emit loadingMoreMyWaveChanged();

  if (!isMoreBatch) {
    m_myWaveModel->setTracks(tracks);
    trimMyWaveMetadata();
    m_waitingForMoreMyWave = false;
    emit statusChanged(QStringLiteral("Моя волна: %1 треков").arg(m_myWaveModel->count()));
    return;
  }

  /*
   * Пока запрос был в пути, пользователь ушёл в плейлист, альбом или
   * станцию — сессия закрыта. Устаревший ответ не должен перезаписывать
   * очередь и подменять чужой источник.
   */
  if (m_playbackController->queueService()->sourceType() != QStringLiteral("myWave")) {
    m_waitingForMoreMyWave = false;
    m_replaceMyWaveQueue = false;
    return;
  }

  const bool fromSavedQueue = !m_myWaveQueueActive;
  m_myWaveQueueActive = true;

  // Пропуск или дизлайк пересчитали последовательность: свежая партия
  // заменяет очередь целиком, чтобы слышно было уже новое.
  if (m_replaceMyWaveQueue) {
    m_replaceMyWaveQueue = false;
    m_waitingForMoreMyWave = false;

    QueueService *queue = m_playbackController->queueService();
    m_myWaveModel->setTracks(tracks);
    if (!queue->replaceTracks(tracks, 0, "Моя волна", "myWave")) {
      emit statusChanged("Не удалось заменить очередь моей волны");
      return;
    }
    trimMyWaveMetadata();

    emit statusChanged(QStringLiteral("Моя волна: %1 треков").arg(m_myWaveModel->count()));

    const Track firstTrack = queue->currentTrack();

    if (firstTrack.id.isEmpty()) {
      return;
    }

    m_currentMyWaveTrackId = firstTrack.id;
    m_myWaveTrackStarted = false;
    markMyWaveTrackPlayed(firstTrack.id);
    m_playbackController->playTrack(firstTrack);
    return;
  }

  // Пришедшее сыгранное не показываем снова, но партию без ничего
  // нового принимаем как есть — иначе волна оборвалась бы.
  QList<Track> batch;

  for (const Track &track : tracks) {
    if (track.id.isEmpty()) continue;
    if (m_recentMyWaveTrackIds.contains(track.id)) continue;
    batch.append(track);
  }

  if (batch.isEmpty()) {
    batch = tracks;
  }

  m_myWaveModel->appendTracks(batch);
  appendMyWaveTracksToQueue(batch);
  trimMyWaveMetadata();
  emit statusChanged(QStringLiteral("Моя волна: %1 треков").arg(m_myWaveModel->count()));

  if (!m_waitingForMoreMyWave) {
    return;
  }

  m_waitingForMoreMyWave = false;

  QueueService *queue = m_playbackController->queueService();
  queue->setSource("Моя волна", "myWave");

  if (!queue->hasNext()) {
    // The first fresh batch may repeat the saved queue. Try its continuation once.
    if (fromSavedQueue) {
      loadMoreMyWave();
      return;
    }
    emit statusChanged("Моя волна: в новой партии нет новых треков. Повторите переход далее.");
    return;
  }

  queue->next();
  const Track nextTrack = queue->currentTrack();

  if (nextTrack.id.isEmpty()) {
    return;
  }

  m_currentMyWaveTrackId = nextTrack.id;
  m_myWaveTrackStarted = false;
  markMyWaveTrackPlayed(nextTrack.id);
  m_playbackController->playTrack(nextTrack);
}

void PersonalController::selectMyWaveTrack(int index) {
  const Track track = m_myWaveModel->trackAt(index);

  if (track.id.isEmpty()) {
    emit statusChanged("Некорректный трек моей волны");
    return;
  }

  if (m_myWaveQueueActive && m_myWaveTrackStarted) {
    stopCurrentMyWaveTrack("skip");
  }

  if (m_loadingMoreMyWave) {
    m_yandexPersonal->cancelMyWave();
    m_loadingMoreMyWave = false;
    m_replaceMyWaveQueue = false;
    m_waitingForMoreMyWave = false;
    emit loadingMoreMyWaveChanged();
  }
  startMyWaveQueue(m_myWaveModel->sourceIndex(index));

  if (!m_myWaveQueueActive) {
    return;
  }

  markMyWaveTrackPlayed(track.id);
  emit myWaveTrackSelected(track);
  emit statusChanged(QStringLiteral("Выбран трек: %1").arg(track.title));
  m_playbackController->playTrack(track);
}

void PersonalController::startMyWaveQueue(int index) {
  QueueService *queue = m_playbackController->queueService();

  const QList<Track> tracks = m_myWaveModel->sourceTracks();

  if (tracks.isEmpty()) {
    emit statusChanged("Моя волна пока пуста");
    return;
  }

  if (index < 0 || index >= tracks.size()) {
    emit statusChanged("Некорректный индекс трека My Wave");
    return;
  }

  const int begin = qMax(0, index - 20);
  if (!queue->replaceTracks(tracks.mid(begin, kMaxQueueTracks), index - begin, "Моя волна", "myWave")) {
    emit statusChanged("Не удалось выбрать трек My Wave");
    return;
  }

  m_myWaveQueueActive = true;
  m_waitingForMoreMyWave = false;
  m_currentMyWaveTrackId = queue->currentTrack().id;
  m_myWaveTrackStarted = false;
}

void PersonalController::appendMyWaveTracksToQueue(const QList<Track> &tracks) {
  QueueService *queue = m_playbackController->queueService();
  QSet<QString> queuedIds;
  for (const Track &track : queue->tracks()) queuedIds.insert(track.id);
  for (const Track &track : tracks) {
    if (track.id.isEmpty()) continue;
    if (queuedIds.contains(track.id)) continue;
    // Keep current and future tracks intact. Reclaim only played history.
    if (queue->count() >= kMaxQueueTracks && queue->currentIndex() > 0) {
      queuedIds.remove(queue->trackAt(0).id);
      queue->removeTrack(0);
    }
    if (queue->count() >= kMaxQueueTracks) break;
    queuedIds.insert(track.id);
    queue->addTrack(track);
  }

  queue->setSource("Моя волна", "myWave");
}

void PersonalController::handleMyWavePlaybackFinished() {
  QueueService *queue = m_playbackController->queueService();
  if (queue->sourceType() != QStringLiteral("myWave") || m_loadingMoreMyWave) return;

  if (!m_myWaveQueueActive) {
    // Saved tracks have no live rotor batch. Start a fresh request only when needed.
    if (m_loadingMyWave) {
      m_yandexPersonal->cancelMyWave();
      m_loadingMyWave = false;
      emit loadingMyWaveChanged();
    }
    m_myWaveTrackBatches.clear();
    m_aiWaveSkipFeedback.clear();
    m_myWaveContinuationId.clear();
    m_recentMyWaveTrackIds.clear();
    m_recentMyWaveOrder.clear();
    m_myWaveModel->setTracks(queue->tracks());
    m_waitingForMoreMyWave = true;
    m_loadingMoreMyWave = true;
    emit loadingMoreMyWaveChanged();
    emit statusChanged("Моя волна: подключение после перезапуска…");
    m_yandexPersonal->loadMyWave();
    return;
  }

  if (queue->hasNext()) {
    queue->next();
    const Track nextTrack = queue->currentTrack();

    if (nextTrack.id.isEmpty()) {
      return;
    }

    m_currentMyWaveTrackId = nextTrack.id;
    m_myWaveTrackStarted = false;
    markMyWaveTrackPlayed(nextTrack.id);
    m_playbackController->playTrack(nextTrack);
    return;
  }

  const Track lastTrack = m_myWaveModel->lastTrack();

  if (lastTrack.id.isEmpty()) {
    m_myWaveQueueActive = false;
    return;
  }

  m_waitingForMoreMyWave = true;
  loadMoreMyWave();
}

QString PersonalController::batchIdForTrack(const QString &trackId) const {
  return m_myWaveTrackBatches.value(trackId);
}

void PersonalController::reportFilteredMyWaveSkip(const QString &trackId) {
  const QString batch = batchIdForTrack(trackId);
  const QString key = batch + QStringLiteral(":") + trackId;
  if (m_myWaveQueueActive && !batch.isEmpty() && !m_aiWaveSkipFeedback.contains(key)) {
    m_aiWaveSkipFeedback.insert(key);
    sendMyWaveFeedback("skip", trackId, 0);
    markMyWaveTrackPlayed(trackId);
  }
}

void PersonalController::reportFilteredMyWaveDislike(const QString &trackId) {
  if (m_myWaveQueueActive && !batchIdForTrack(trackId).isEmpty())
    sendMyWaveFeedback("dislike", trackId, 0);
}

void PersonalController::reportMyWaveDislike(const QString &trackId, bool disliked) {
  if (!m_myWaveQueueActive) {
    return;
  }

  const QString id = trackId.trimmed();

  if (id.isEmpty() || id != m_currentMyWaveTrackId) {
    return;
  }

  sendMyWaveFeedback(disliked ? "dislike" : "undislike", id, 0);

  // Дизлайк пересчитывает последовательность: оставшуюся очередь
  // заменяем свежей партией, как и на пропуске.
  if (disliked && !m_loadingMyWave && !m_loadingMoreMyWave) {
    replaceMyWaveQueue(id);
  }
}

void PersonalController::deactivateMyWave() {
  m_yandexPersonal->cancelMyWave();
  m_myWaveQueueActive = false;
  if (m_loadingMyWave) { m_loadingMyWave = false; emit loadingMyWaveChanged(); }
  if (m_loadingMoreMyWave) { m_loadingMoreMyWave = false; emit loadingMoreMyWaveChanged(); }
  m_waitingForMoreMyWave = false;
  m_replaceMyWaveQueue = false;
  m_currentMyWaveTrackId.clear();
  m_myWaveTrackStarted = false;
}

bool PersonalController::skipMyWaveTrack() {
  if (!m_myWaveQueueActive) {
    return false;
  }

  // «Далее» принадлежит волне только пока играет её очередь.
  QueueService *queue = m_playbackController->queueService();

  if (queue == nullptr || queue->sourceType() != QStringLiteral("myWave")) {
    return false;
  }

  // Запрос уже в пути: очередь сейчас пересобирается, лишний фидбек
  // исказил бы ответ ротора.
  if (m_loadingMyWave || m_loadingMoreMyWave) {
    return false;
  }

  // Только фидбек: очередь остаётся прежней, следующий трек берётся
  // из уже загруженной партии (обычный переход PlaybackController).
  stopCurrentMyWaveTrack("skip");
  return true;
}

void PersonalController::replaceMyWaveQueue(const QString &fromTrackId) {
  const QString id = fromTrackId.trimmed();

  if (id.isEmpty()) {
    return;
  }

  m_replaceMyWaveQueue = true;
  m_loadingMoreMyWave = true;
  emit loadingMoreMyWaveChanged();
  m_waitingForMoreMyWave = true;
  emit statusChanged("Моя волна: обновление очереди...");
  m_yandexPersonal->loadMoreMyWave(id);
}

void PersonalController::markMyWaveTrackPlayed(const QString &trackId) {
  const QString id = trackId.trimmed();

  if (id.isEmpty()) {
    return;
  }

  if (m_recentMyWaveTrackIds.contains(id)) {
    m_recentMyWaveOrder.removeAll(id);
  }

  m_recentMyWaveTrackIds.insert(id);
  m_recentMyWaveOrder.append(id);

  while (m_recentMyWaveOrder.size() > kRecentTrackLimit) {
    m_recentMyWaveTrackIds.remove(m_recentMyWaveOrder.takeFirst());
  }
}

void PersonalController::stopCurrentMyWaveTrack(const QString &event) {
  if (m_currentMyWaveTrackId.isEmpty()) {
    return;
  }

  if (!m_myWaveTrackStarted) {
    m_currentMyWaveTrackId.clear();
    return;
  }

  const qint64 playedSeconds = m_playerService->listenedMs() / 1000;
  sendMyWaveFeedback(event, m_currentMyWaveTrackId, playedSeconds);
  m_currentMyWaveTrackId.clear();
  m_myWaveTrackStarted = false;
}

void PersonalController::sendMyWaveFeedback(const QString &event, const QString &trackId,
                                            qint64 totalPlayedSeconds) {
  const QString batchId = batchIdForTrack(trackId);

  if (batchId.isEmpty()) {
    return;
  }

  m_yandexPersonal->sendMyWaveFeedback(event, trackId, batchId, totalPlayedSeconds);
}
void PersonalController::trimMyWaveMetadata() {
  QSet<QString> retained = m_recentMyWaveTrackIds;
  for (const Track &track : m_myWaveModel->sourceTracks()) retained.insert(track.id);
  if (m_myWaveQueueActive) {
    for (const Track &track : m_playbackController->queueService()->tracks()) retained.insert(track.id);
  }
  retained.insert(m_currentMyWaveTrackId);
  for (auto it = m_myWaveTrackBatches.begin(); it != m_myWaveTrackBatches.end();) {
    if (!retained.contains(it.key())) it = m_myWaveTrackBatches.erase(it);
    else ++it;
  }
}
