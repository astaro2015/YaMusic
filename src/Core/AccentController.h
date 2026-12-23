#pragma once

#include "PlayerAccentService.h"
#include <QColor>
#include <QObject>

class PlaybackController;

// Акцент из обложки трека — подписан на currentTrackChanged
class AccentController : public QObject {
  Q_OBJECT

  Q_PROPERTY(QColor playerAccent READ playerAccent NOTIFY playerAccentChanged)
  Q_PROPERTY(bool dynamicEnabled READ dynamicEnabled WRITE setDynamicEnabled NOTIFY settingsChanged)
  Q_PROPERTY(QColor customColor READ customColor WRITE setCustomColor NOTIFY settingsChanged)

public:
  explicit AccentController(PlayerAccentService *service, PlaybackController *playbackController,
                            QObject *parent = nullptr);

  QColor playerAccent() const;
  bool dynamicEnabled() const { return m_dynamicEnabled; }
  QColor customColor() const { return m_customColor; }
  void setDynamicEnabled(bool enabled);
  void setCustomColor(QColor color);

signals:
  void playerAccentChanged();
  void settingsChanged();

private:
  void updateCover();
  bool m_dynamicEnabled = true;
  QColor m_customColor = QColor("#7C4DFF");
  PlayerAccentService *m_service = nullptr;
  PlaybackController *m_playbackController = nullptr;
};
