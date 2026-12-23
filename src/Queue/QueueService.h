#pragma once

#include "../Models/Track.h"
#include <QList>
#include <QObject>
#include <QString>
#include <QJsonObject>

class QueueService : public QObject {
  Q_OBJECT

public:
  enum RepeatMode { RepeatOff = 0, RepeatOne, RepeatAll };

  Q_ENUM(RepeatMode)

  explicit QueueService(QObject *parent = nullptr);

  int count() const;
  int currentIndex() const;
  Track currentTrack() const;
  Track trackAt(int index) const;
  QList<Track> tracks() const;

  QString sourceTitle() const;
  QString sourceType() const;
  void setSource(const QString &title, const QString &type);
  void clearSource();

  void addTrack(const Track &track);
  bool replaceTracks(const QList<Track> &tracks, int selectedIndex,
                     const QString &sourceTitle, const QString &sourceType);
  void removeTrack(int index);
  void moveTrack(int from, int to);
  void clear();

  bool setCurrentIndex(int index);
  bool next();
  bool previous();
  bool hasNext() const;
  bool hasPrevious() const;

  RepeatMode repeatMode() const;
  void setRepeatMode(RepeatMode mode);
  void cycleRepeatMode();

  bool shuffleEnabled() const;
  void setShuffleEnabled(bool enabled);
  void toggleShuffle();
  QJsonObject sessionState() const;
  bool restoreSessionState(const QJsonObject &state);

signals:
  void queueChanged();
  void currentChanged();
  void repeatModeChanged();
  void shuffleChanged();

private:
  void rebuildShuffledQueue();

private:
  struct Entry { Track track; quint64 serial; };
  QList<Entry> m_tracks;
  QList<Entry> m_originalTracks;
  quint64 m_nextSerial = 0;
  int m_currentIndex = -1;
  QString m_sourceTitle;
  QString m_sourceType;
  RepeatMode m_repeatMode = RepeatOff;
  bool m_shuffleEnabled = false;
};
