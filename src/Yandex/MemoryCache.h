#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QString>
#include <QtGlobal>
#include <algorithm>

// Main-thread metadata cache. TTL is monotonic; capacity limits entry count,
// not exact bytes. Expired entries are removed on lookup or insertion.
template <typename T> class MemoryCache {
public:
  explicit MemoryCache(qint64 ttlMs = 5 * 60 * 1000, qsizetype maxEntries = 128)
      : m_ttlMs(std::max<qint64>(0, ttlMs)), m_maxEntries(std::max<qsizetype>(0, maxEntries)) {
    m_clock.start();
  }
  bool get(const QString &key, T &value) const {
    const auto it = m_items.constFind(key);
    if (it == m_items.constEnd()) return false;
    if (m_clock.elapsed() - it->storedAt >= m_ttlMs) {
      m_items.erase(it); return false;
    }
    value = it->value;
    return true;
  }
  void put(const QString &key, const T &value) {
    if (!m_maxEntries || !m_ttlMs) return;
    const auto now = m_clock.elapsed();
    for (auto it = m_items.begin(); it != m_items.end();) {
      if (now - it->storedAt >= m_ttlMs) it = m_items.erase(it);
      else ++it;
    }
    if (!m_items.contains(key) && m_items.size() >= m_maxEntries) {
      auto oldest = m_items.begin();
      for (auto it = m_items.begin(); it != m_items.end(); ++it)
        if (it->sequence < oldest->sequence) oldest = it;
      m_items.erase(oldest);
    }
    m_items.insert(key, Entry{now, ++m_sequence, value});
  }
  void remove(const QString &key) { m_items.remove(key); }
  void clear() { m_items.clear(); }
  qsizetype size() const { return m_items.size(); }
private:
  struct Entry { qint64 storedAt; quint64 sequence; T value; };
  mutable QHash<QString, Entry> m_items;
  QElapsedTimer m_clock;
  qint64 m_ttlMs;
  qsizetype m_maxEntries;
  quint64 m_sequence = 0;
};
