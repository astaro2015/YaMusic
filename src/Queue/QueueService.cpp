#include "QueueService.h"
#include <QRandomGenerator>
#include "../Playback/SessionTrack.h"
#include <QSet>

QJsonObject QueueService::sessionState() const {
  QJsonArray tracks, order;
  QHash<quint64, int> indices;
  for (const auto &entry : m_originalTracks) {
    indices.insert(entry.serial, int(tracks.size()));
    tracks.append(SessionTrack::encode(entry.track));
  }
  for (const auto &entry : m_tracks) order.append(indices.value(entry.serial, -1));
  return {{"tracks", tracks}, {"order", order}, {"index", m_currentIndex},
          {"sourceTitle", m_sourceTitle}, {"sourceType", m_sourceType},
          {"repeat", int(m_repeatMode)}, {"shuffle", m_shuffleEnabled}};
}

bool QueueService::restoreSessionState(const QJsonObject &state) {
  if (!state.value("tracks").isArray() || !state.value("order").isArray()) return false;
  const auto tracks = state.value("tracks").toArray(), order = state.value("order").toArray();
  const int index = state.value("index").toInt(-2), repeat = state.value("repeat").toInt(-1);
  if (tracks.size() > 20000 || order.size() != tracks.size() || repeat < 0 || repeat > 2 ||
      (tracks.isEmpty() ? index != -1 : index < 0 || index >= tracks.size())) return false;
  QList<Entry> original, ordered;
  for (const auto &value : tracks) {
    Track track;
    if (!SessionTrack::decode(value, track)) return false;
    original.append({track, quint64(original.size() + 1)});
  }
  QSet<int> seen;
  for (const auto &value : order) {
    const int i = value.toInt(-1);
    if (i < 0 || i >= original.size() || seen.contains(i)) return false;
    seen.insert(i);
    ordered.append(original.at(i));
  }
  m_originalTracks = std::move(original);
  m_tracks = std::move(ordered);
  m_nextSerial = quint64(tracks.size());
  m_currentIndex = index;
  m_repeatMode = RepeatMode(repeat);
  m_shuffleEnabled = state.value("shuffle").toBool();
  m_sourceTitle = state.value("sourceTitle").toString().left(8192);
  m_sourceType = state.value("sourceType").toString().left(256);
  // Older YaMusic versions saved a restored wave as a plain queue with this fixed title.
  if (m_sourceType == "restored" && m_sourceTitle == QStringLiteral("Моя волна"))
    m_sourceType = QStringLiteral("myWave");
  if (m_sourceType == "station" || m_sourceType == "artistRadio")
    m_sourceType = QStringLiteral("restored");
  emit currentChanged();
  emit queueChanged();
  emit repeatModeChanged();
  emit shuffleChanged();
  return true;
}

QueueService::QueueService(QObject *parent) : QObject(parent) {}

int QueueService::count() const {
  return m_tracks.size();
}

int QueueService::currentIndex() const {
  return m_currentIndex;
}

Track QueueService::currentTrack() const {
  if (m_currentIndex < 0 || m_currentIndex >= m_tracks.size())
    return {};
  return m_tracks.at(m_currentIndex).track;
}

Track QueueService::trackAt(int index) const {
  if (index < 0 || index >= m_tracks.size())
    return {};
  return m_tracks.at(index).track;
}

QList<Track> QueueService::tracks() const {
  QList<Track> result;
  result.reserve(m_tracks.size());
  for (const auto &entry : m_tracks) result.append(entry.track);
  return result;
}

QString QueueService::sourceTitle() const {
  return m_sourceTitle;
}

QString QueueService::sourceType() const {
  return m_sourceType;
}

void QueueService::setSource(const QString &title, const QString &type) {
  const QString trimmedTitle = title.trimmed();
  const QString trimmedType = type.trimmed();

  if (m_sourceTitle == trimmedTitle && m_sourceType == trimmedType) return;

  m_sourceTitle = trimmedTitle;
  m_sourceType = trimmedType;
  emit queueChanged();
}

void QueueService::clearSource() {
  if (m_sourceTitle.isEmpty() && m_sourceType.isEmpty()) return;

  m_sourceTitle.clear();
  m_sourceType.clear();
  emit queueChanged();
}

void QueueService::addTrack(const Track &track) {
  if (track.id.isEmpty()) return;

  const Entry entry{track, ++m_nextSerial};
  m_originalTracks.append(entry);
  m_tracks.append(entry);

  // Appending a radio batch must never reorder the already playing queue.

  if (m_currentIndex < 0) {
    m_currentIndex = 0;
    emit currentChanged();
  }

  emit queueChanged();
}

bool QueueService::replaceTracks(const QList<Track> &tracks, int selectedIndex,
                                 const QString &sourceTitle, const QString &sourceType) {
  // selectedIndex belongs to the source list, before filtering or shuffling.
  if (selectedIndex < 0 || selectedIndex >= tracks.size() || tracks.at(selectedIndex).id.isEmpty())
    return false;
  QList<Entry> valid;
  int actualIndex = -1;
  for (qsizetype i = 0; i < tracks.size(); ++i) {
    if (tracks.at(i).id.isEmpty()) continue;
    if (i == selectedIndex) actualIndex = static_cast<int>(valid.size());
    valid.append(Entry{tracks.at(i), ++m_nextSerial});
  }
  if (actualIndex < 0) return false;
  m_originalTracks = valid;
  m_tracks = valid;
  m_currentIndex = actualIndex;
  if (m_shuffleEnabled) {
    // Pin the exact selected occurrence, even if an ID appears more than once.
    m_tracks.swapItemsAt(0, actualIndex);
    for (int i = static_cast<int>(m_tracks.size()) - 1; i > 1; --i) {
      const int j = 1 + QRandomGenerator::global()->bounded(i);
      m_tracks.swapItemsAt(i, j);
    }
    m_currentIndex = 0;
  }
  m_sourceTitle = sourceTitle.trimmed();
  m_sourceType = sourceType.trimmed();
  // Observers always see a coherent track/index/source, not intermediate empty queues.
  emit currentChanged();
  emit queueChanged();
  return true;
}

void QueueService::removeTrack(int index) {
  if (index < 0 || index >= m_tracks.size()) return;

  const auto serial = m_tracks.at(index).serial;
  m_tracks.removeAt(index);

  for (int i = 0; i < m_originalTracks.size(); ++i) {
    if (m_originalTracks.at(i).serial == serial) {
      m_originalTracks.removeAt(i);
      break;
    }
  }

  if (m_tracks.isEmpty()) {
    m_currentIndex = -1;
    m_sourceTitle.clear();
    m_sourceType.clear();
    emit currentChanged();
    emit queueChanged();
    return;
  }

  if (index < m_currentIndex) {
    --m_currentIndex;
    emit currentChanged();

  } else if (index == m_currentIndex) {
    if (m_currentIndex >= m_tracks.size()) m_currentIndex = static_cast<int>(m_tracks.size()) - 1;
    emit currentChanged();
  }

  emit queueChanged();
}

void QueueService::moveTrack(int from, int to) {
  if (from < 0 || from >= m_tracks.size() || to < 0 || to >= m_tracks.size() || from == to)
    return;

  const Entry track = m_tracks.takeAt(from);
  m_tracks.insert(to, track);

  if (!m_shuffleEnabled)
    m_originalTracks = m_tracks;

  if (m_currentIndex == from) {
    m_currentIndex = to;
    emit currentChanged();

  } else if (from < m_currentIndex && to >= m_currentIndex) {
    --m_currentIndex;
    emit currentChanged();

  } else if (from > m_currentIndex && to <= m_currentIndex) {
    ++m_currentIndex;
    emit currentChanged();
  }

  emit queueChanged();
}

void QueueService::clear() {
  const bool hadQueue = !m_tracks.isEmpty() || !m_originalTracks.isEmpty() || m_currentIndex != -1 ||
                        !m_sourceTitle.isEmpty() || !m_sourceType.isEmpty();
  m_tracks.clear();
  m_originalTracks.clear();
  m_currentIndex = -1;
  m_sourceTitle.clear();
  m_sourceType.clear();

  if (hadQueue) {
    emit currentChanged();
    emit queueChanged();
  }
}

bool QueueService::setCurrentIndex(int index) {
  if (index < 0 || index >= m_tracks.size()) return false;

  if (m_currentIndex == index) return true;

  m_currentIndex = index;
  emit currentChanged();
  return true;
}

bool QueueService::next() {
  if (!hasNext()) return false;

  ++m_currentIndex;
  emit currentChanged();
  return true;
}

bool QueueService::previous() {
  if (!hasPrevious()) return false;

  --m_currentIndex;
  emit currentChanged();
  return true;
}

bool QueueService::hasNext() const {
  return m_currentIndex >= 0 && m_currentIndex + 1 < m_tracks.size();
}

bool QueueService::hasPrevious() const {
  return m_currentIndex > 0 && m_currentIndex < m_tracks.size();
}

QueueService::RepeatMode QueueService::repeatMode() const {
  return m_repeatMode;
}

void QueueService::setRepeatMode(RepeatMode mode) {
  if (m_repeatMode == mode) return;

  m_repeatMode = mode;
  emit repeatModeChanged();
}

void QueueService::cycleRepeatMode() {
  switch (m_repeatMode) {
  case RepeatOff:
    setRepeatMode(RepeatAll);
    break;
  case RepeatAll:
    setRepeatMode(RepeatOne);
    break;
  case RepeatOne:
    setRepeatMode(RepeatOff);
    break;
  }
}

bool QueueService::shuffleEnabled() const {
  return m_shuffleEnabled;
}

void QueueService::setShuffleEnabled(bool enabled) {
  if (m_shuffleEnabled == enabled) return;

  const quint64 currentSerial = m_currentIndex >= 0 && m_currentIndex < m_tracks.size() ? m_tracks.at(m_currentIndex).serial : 0;

  if (enabled) {
    m_originalTracks = m_tracks;
    m_shuffleEnabled = true;
    rebuildShuffledQueue();

  } else {
    m_shuffleEnabled = false;
    m_tracks = m_originalTracks;
  }

  m_currentIndex = -1;

  if (currentSerial != 0) {
    for (int i = 0; i < m_tracks.size(); ++i) {
      if (m_tracks.at(i).serial == currentSerial) {
        m_currentIndex = i;
        break;
      }
    }
  }

  if (m_currentIndex < 0 && !m_tracks.isEmpty())
    m_currentIndex = 0;

  emit shuffleChanged();
  emit currentChanged();
  emit queueChanged();
}

void QueueService::toggleShuffle() {
  setShuffleEnabled(!m_shuffleEnabled);
}

void QueueService::rebuildShuffledQueue() {
  if (m_tracks.size() < 2) return;

  const quint64 currentSerial = m_currentIndex >= 0 && m_currentIndex < m_tracks.size() ? m_tracks.at(m_currentIndex).serial : 0;
  QList<Entry> shuffled = m_originalTracks;

  for (int i = shuffled.size() - 1; i > 0; --i) {
    const int j = QRandomGenerator::global()->bounded(i + 1);
    shuffled.swapItemsAt(i, j);
  }

  m_tracks = shuffled;

  // При включении shuffle текущий трек остаётся первым.
  if (currentSerial != 0) {
    for (int i = 0; i < m_tracks.size(); ++i) {
      if (m_tracks.at(i).serial == currentSerial) {
        m_tracks.swapItemsAt(0, i);
        break;
      }
    }
  }
}
