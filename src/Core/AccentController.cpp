#include "AccentController.h"
#include "../Playback/PlaybackController.h"
#include <QSettings>

AccentController::AccentController(PlayerAccentService *service,
                                   PlaybackController *playbackController, QObject *parent)
    : QObject(parent), m_service(service), m_playbackController(playbackController) {
  Q_ASSERT(m_service != nullptr);
  Q_ASSERT(m_playbackController != nullptr);
  const QSettings settings;
  m_dynamicEnabled = settings.value("appearance/dynamicPlayerColor", true).toBool();
  const QColor saved(settings.value("appearance/playerColor", "#7C4DFF").toString());
  if (saved.isValid()) { m_customColor = saved; m_customColor.setAlpha(255); }

  connect(m_service, &PlayerAccentService::accentColorChanged, this,
          &AccentController::playerAccentChanged);

  connect(m_playbackController, &PlaybackController::currentTrackChanged, this, &AccentController::updateCover);
}

void AccentController::updateCover() {
    const Track track = m_playbackController->currentTrack();
    m_service->updateForCover(!m_dynamicEnabled || track.id.isEmpty() || track.isLocal() ? QString() : track.coverUri);
}

void AccentController::setDynamicEnabled(bool enabled) {
  if (m_dynamicEnabled == enabled) return;
  m_dynamicEnabled = enabled;
  QSettings().setValue("appearance/dynamicPlayerColor", enabled);
  updateCover();
  emit settingsChanged();
  emit playerAccentChanged();
}

void AccentController::setCustomColor(QColor color) {
  if (!color.isValid()) return;
  color.setAlpha(255);
  if (color == m_customColor) return;
  m_customColor = color;
  QSettings().setValue("appearance/playerColor", color.name());
  emit settingsChanged();
  if (!m_dynamicEnabled) emit playerAccentChanged();
}

QColor AccentController::playerAccent() const {
  return m_dynamicEnabled ? m_service->accentColor() : m_customColor;
}
