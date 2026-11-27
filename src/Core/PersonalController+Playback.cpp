#include "../Playback/PlaybackController.h"
#include "../Player/PlayerService.h"
#include "../Queue/QueueService.h"
#include "PersonalController.h"

void PersonalController::connectPlayback() {
  /*
   * PlaybackController является единственным владельцем
   * перехода по очереди.
   *
   * Здесь PersonalController только отслеживает начало
   * воспроизведения и отправляет feedback My Wave.
   */
  connect(m_playerService, &PlayerService::playbackStarted, this, [this]() {
    if (!m_myWaveQueueActive)
      return;

    if (m_currentMyWaveTrackId.isEmpty() ||
        m_playbackController->queueService()->sourceType() != QStringLiteral("myWave") ||
        m_playbackController->currentTrack().id != m_currentMyWaveTrackId)
      return;

    if (m_myWaveTrackStarted)
      return;

    const QString batchId =
        batchIdForTrack(m_currentMyWaveTrackId);

    if (batchId.isEmpty())
      return;

    m_myWaveTrackStarted = true;
    markMyWaveTrackPlayed(m_currentMyWaveTrackId);

    sendMyWaveFeedback(
        "trackStarted",
        m_currentMyWaveTrackId);
  });

  // PlaybackController alone advances the queue. The pre-finish signal
  // below provides the old track and its listened duration before that advance.
  connect(m_playbackController,
          &PlaybackController::currentTrackChanged,
          this,
          [this]() {
            QueueService *queue =
                m_playbackController->queueService();

            if (queue == nullptr)
              return;

            /*
             * Заиграл другой источник (плейлист, альбом, станция):
             * сессия «Моей волны» закрывается, иначе она перехватит
             * «далее» и фидбек ротора чужого трека.
             */
            if (queue->sourceType() != QStringLiteral("myWave")) {
              if (m_myWaveQueueActive)
                deactivateMyWave();

              return;
            }

            if (!m_myWaveQueueActive)
              return;

            const Track currentTrack =
                queue->currentTrack();

            if (currentTrack.id.isEmpty())
              return;

            if (m_currentMyWaveTrackId == currentTrack.id)
              return;

            /*
             * PlaybackController уже переключил очередь.
             * Просто синхронизируем состояние My Wave.
             */
            m_currentMyWaveTrackId = currentTrack.id;
            m_myWaveTrackStarted = false;
          });

  connect(m_playerService,
          &PlayerService::playbackAboutToFinish,
          this,
          [this]() {
            if (!m_myWaveQueueActive)
              return;

            if (m_currentMyWaveTrackId.isEmpty())
              return;

            const QString finishedTrackId =
                m_currentMyWaveTrackId;

            const bool wasStarted =
                m_myWaveTrackStarted;

            const qint64 playedSeconds =
                m_playerService->listenedMs() / 1000;

            if (wasStarted) {
              sendMyWaveFeedback(
                  "trackFinished",
                  finishedTrackId,
                  playedSeconds);
            }

            m_myWaveTrackStarted = false;
          });
}