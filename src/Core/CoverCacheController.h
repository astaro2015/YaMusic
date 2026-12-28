#pragma once

#include "CoverDiskCache.h"
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>

class CoverCacheController : public QObject {
  Q_OBJECT
  Q_PROPERTY(double usedMb READ usedMb NOTIFY usageChanged)
  Q_PROPERTY(int limitMb READ limitMb CONSTANT)
  Q_PROPERTY(bool busy READ busy NOTIFY usageChanged)
  Q_PROPERTY(bool removalFailed READ removalFailed NOTIFY usageChanged)

public:
  explicit CoverCacheController(QObject *parent = nullptr);
  double usedMb() const;
  int limitMb() const { return CoverDiskCache::limitMiB; }
  bool busy() const { return m_busy; }
  bool removalFailed() const { return m_usage.removalFailed; }
  Q_INVOKABLE void clear();
signals:
  void usageChanged();

private:
  void startMaintenance(bool clear);
  std::shared_ptr<CoverDiskCache> m_cache;
  QFutureWatcher<CoverDiskCache::Usage> m_watcher;
  QTimer m_timer;
  CoverDiskCache::Usage m_usage;
  quint64 m_revision = 0;
  bool m_busy = true;
};
