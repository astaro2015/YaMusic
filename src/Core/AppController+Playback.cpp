#include "../Player/PlayerService.h"
#include "../Queue/QueueService.h"
#include "AppController.h"
#include "LocalMusic.h"
#include <QSettings>
#include <QStandardPaths>

QUrl AppController::localMusicFolder() const {
  const auto saved = QSettings().value(QStringLiteral("localMusic/folder")).toUrl();
  if (LocalMusic::localUrl(saved) && QDir(saved.toLocalFile()).exists()) return saved;
  const auto music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
  return QUrl::fromLocalFile(!music.isEmpty() && QDir(music).exists() ? music : QDir::homePath());
}

void AppController::rememberLocalMusicFolder(const QUrl &folder) {
  if (LocalMusic::localUrl(folder) && QDir(folder.toLocalFile()).exists())
    QSettings().setValue(QStringLiteral("localMusic/folder"), folder);
}

void AppController::playLocalFiles(const QUrl &folder, const QStringList &paths, int index) {
  const auto selection = LocalMusic::makeSelection(folder, paths, index);
  if (selection.index < 0) { emit statusChanged(tr("Локальный файл недоступен или папка слишком большая")); return; }
  // Stop/report the old online track before replacing its queue.
  m_playbackController->stop();
  m_playbackController->playFromSource(selection.tracks, selection.index, tr("Локальная музыка"), QStringLiteral("local"));
}


void AppController::play() {
  m_playbackController->resume();
}

void AppController::pause() {
  m_playbackController->pause();
}

void AppController::stop() {
  m_playbackController->stop();
}

void AppController::next() {
  // Пропуск текущего трека станции (если играет станция) — фидбек ротора.
  if (m_playbackController->queueService()->sourceType() == "station") {
    m_stationsController->reportStationSkip();
  }

  // В «Моей волне» пропуск только сообщает ротору о skip: играет
  // следующий трек уже загруженной партии, список не пересобирается.
  const bool myWaveActive = m_personalController->skipMyWaveTrack();

  if (!m_playbackController->next()) {
    // Очередь волны закончилась — добираем следующую партию.
    if (myWaveActive) {
      m_personalController->handleMyWavePlaybackFinished();
      return;
    }

    if (m_playbackController->queueService()->sourceType() == "station" && m_stationsController->isStationActive()) {
      m_stationsController->handleStationPlaylistExhausted();
      return;
    }
    emit statusChanged("Следующего трека нет");
  }
}

void AppController::previous() {
  if (!m_playbackController->previous()) {
    emit statusChanged("Предыдущего трека нет");
  }
}

void AppController::cycleRepeat() {
  m_playbackController->cycleRepeatMode();
}

void AppController::setRepeatMode(int mode) {
  if (mode < QueueService::RepeatOff || mode > QueueService::RepeatOne) {
    return;
  }

  m_playbackController->setRepeatMode(static_cast<QueueService::RepeatMode>(mode));
}

void AppController::toggleShuffle() {
  m_playbackController->toggleShuffle();
}

void AppController::setShuffle(bool enabled) {
  m_playbackController->setShuffleEnabled(enabled);
}

void AppController::seek(qint64 position) {
  m_playerService->seek(position);
}