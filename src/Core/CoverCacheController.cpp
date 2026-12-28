#include "CoverCacheController.h"

#include <QPromise>
#include <QThreadPool>

CoverCacheController::CoverCacheController(QObject *parent)
    : QObject(parent), m_cache(CoverDiskCache::applicationCache()) {
  connect(&m_watcher, &QFutureWatcherBase::finished, this, [this] {
    m_usage = m_watcher.result();
    m_busy = false;
    emit usageChanged();
  });
  // Restore the playback selection before the initial pruning pass.
  QTimer::singleShot(0, this, [this] { startMaintenance(false); });
  connect(&m_timer, &QTimer::timeout, this, [this] {
    if (!m_busy && m_cache->writeRevision() != m_revision) startMaintenance(false);
  });
  m_timer.start(5000);
}

double CoverCacheController::usedMb() const {
  return static_cast<double>(m_usage.bytes) / CoverDiskCache::bytesPerMiB;
}

void CoverCacheController::clear() {
  if (!m_busy) startMaintenance(true);
}

void CoverCacheController::startMaintenance(bool clear) {
  m_busy = true;
  m_revision = m_cache->writeRevision();
  m_usage.removalFailed = false;
  emit usageChanged();
  QPromise<CoverDiskCache::Usage> promise;
  promise.start();
  m_watcher.setFuture(promise.future());
  QThreadPool::globalInstance()->start([cache = m_cache, promise = std::move(promise), clear]() mutable {
    promise.addResult(cache->maintain(clear));
    promise.finish();
  });
}
