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

QUrl AppController::normalizedLocalMusicFolder(const QUrl &folder) const {
  return LocalMusic::normalizedFolder(folder);
}

void AppController::rememberLocalMusicFolder(const QUrl &folder) {
  if (LocalMusic::localUrl(folder) && QDir(folder.toLocalFile()).exists())
    QSettings().setValue(QStringLiteral("localMusic/folder"), folder);
}

void AppController::playLocalFiles(const QUrl &folder, const QStringList &paths, int index) {
  const auto selection = LocalMusic::makeSelection(folder, paths, index);
  if (selection.index < 0) { emit statusChanged(selection.error.isEmpty()?tr("Локальный файл недоступен или папка слишком большая"):selection.error); return; }
  if(selection.tracks.at(selection.index).cueStartFrame>=0 && !m_playerService->nativeOutput()) {
    emit statusChanged(tr("CUE: выберите WASAPI Exclusive или ASIO в настройках звука. Shared пока не поддерживает границы дорожек.")); return;
  }
  // Stop/report the old online track before replacing its queue.
  m_playbackController->stop();
  m_playbackController->playFromSource(selection.tracks, selection.index, tr("Локальная музыка"), QStringLiteral("local"));
}

QVariantMap AppController::localCueTracks(const QUrl &folder,const QString &path) const {
  const auto selection=LocalMusic::makeSelection(folder,QStringList{path},0);
  QVariantList rows;
  if(selection.index<0 || selection.tracks.at(0).cueStartFrame<0)
    return {{"error",selection.error.isEmpty()?tr("CUE недоступен"):selection.error},{"tracks",rows}};
  for(const auto &track:selection.tracks)
    rows.append(QVariantMap{{"key",track.id},{"title",track.title},{"artist",track.artists.isEmpty()?QString():track.artists.first().name},{"durationMs",track.durationMs}});
  return {{"error",QString()},{"tracks",rows}};
}
void AppController::playLocalCueTrack(const QUrl &folder,const QString &path,int index,const QString &expectedKey) {
  const auto selection=LocalMusic::makeSelection(folder,QStringList{path},0);
  if(selection.index<0||index<0||index>=selection.tracks.size()||selection.tracks.at(index).cueStartFrame<0||selection.tracks.at(index).id!=expectedKey){
    emit statusChanged(tr("CUE изменился или недоступен. Откройте его заново."));return;
  }
  if(!m_playerService->nativeOutput()){emit statusChanged(tr("CUE: выберите WASAPI Exclusive или ASIO в настройках звука. Shared пока не поддерживает границы дорожек."));return;}
  m_playbackController->stop();
  m_playbackController->playFromSource(selection.tracks,index,tr("Локальный CUE"),QStringLiteral("local"));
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
  m_sessionSaveTimer.start();
  if (m_playbackController->seekRestored(position)) {
    emit positionChanged();
    return;
  }
  m_playerService->seek(position);
}
