#include "CoverDiskCache.h"
#include "../Yandex/Catalog/CoverArtUrl.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <utility>

CoverDiskCache::CoverDiskCache(QString directory) : m_directory(std::move(directory)) {}

std::shared_ptr<CoverDiskCache> CoverDiskCache::applicationCache() {
  static const auto cache = [] {
    const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return std::make_shared<CoverDiskCache>(
        root.isEmpty() ? QString() : QDir(root).filePath(QStringLiteral("covers")));
  }();
  return cache;
}

QString CoverDiskCache::entryPath(const QByteArray &key, bool media) const {
  if (m_directory.isEmpty() || key.isEmpty()) return {};
  const auto algorithm = media ? QCryptographicHash::Sha256 : QCryptographicHash::Sha1;
  const auto name = QString::fromLatin1(QCryptographicHash::hash(key, algorithm).toHex());
  return QDir(m_directory).absoluteFilePath(name + (media ? QStringLiteral(".jpg") : QStringLiteral(".png")));
}

QString CoverDiskCache::artworkPath(const QString &url) const {
  return entryPath(url.toUtf8(), false);
}

QString CoverDiskCache::mediaPath(const QString &trackId, const QString &uri) const {
  if (trackId.isEmpty() || uri.isEmpty()) return {};
  return entryPath(trackId.toUtf8() + '\0' + uri.toUtf8(), true);
}

void CoverDiskCache::protectCurrent(const QString &trackId, const QString &uri) {
  const auto url = CoverArtUrl::resolve(uri, QStringLiteral("200x200")).toString(QUrl::FullyEncoded);
  QMutexLocker lock(&m_mutex);
  m_protected = {artworkPath(url), mediaPath(trackId, uri)};
}

bool CoverDiskCache::markUsed(const QString &path) {
  if (path.isEmpty()) return false;
  QMutexLocker lock(&m_mutex);
  const QFileInfo info(path);
  if (!info.isFile() || info.isSymLink()) return false;
  const auto now = QDateTime::currentDateTimeUtc();
  // Avoid a filesystem write on every render of a frequently reused cover.
  if (info.lastModified().secsTo(now) >= 300) {
    QFile file(path);
    if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))
      file.setFileTime(now, QFileDevice::FileModificationTime);
  }
  return true;
}

bool CoverDiskCache::commit(QSaveFile &file) {
  QMutexLocker lock(&m_mutex);
  if (!file.commit()) return false;
  m_writeRevision.fetch_add(1, std::memory_order_relaxed);
  return true;
}

quint64 CoverDiskCache::writeRevision() const {
  return m_writeRevision.load(std::memory_order_relaxed);
}

CoverDiskCache::Usage CoverDiskCache::maintain(bool clear) {
  Usage usage;
  if (m_directory.isEmpty()) return usage;
  const QFileInfo directory(m_directory);
  if (!directory.isDir() || directory.isSymLink() || directory.isJunction()) return usage;

  // Existing caches may also contain JPGs named by the numeric track ID.
  const QRegularExpression cacheName(
      QStringLiteral("^(?:[a-f0-9]{40}\\.png|(?:[a-f0-9]{64}|[0-9]{1,20})\\.jpg)$"));
  auto entries = QDir(m_directory).entryInfoList({QStringLiteral("*.png"), QStringLiteral("*.jpg")},
                                                QDir::Files | QDir::NoSymLinks, QDir::NoSort);
  entries.removeIf([&cacheName](const QFileInfo &entry) {
    return !cacheName.match(entry.fileName()).hasMatch();
  });
  for (const auto &entry : std::as_const(entries)) usage.bytes += entry.size();
  if (!clear && usage.bytes <= limitMiB * bytesPerMiB) return usage;

  if (!clear) {
    std::sort(entries.begin(), entries.end(), [](const QFileInfo &a, const QFileInfo &b) {
      return a.lastModified() < b.lastModified();
    });
  }
  const qint64 target = clear ? 0 : trimToMiB * bytesPerMiB;
  for (const auto &entry : std::as_const(entries)) {
    if (usage.bytes <= target) break;
    const auto path = entry.absoluteFilePath();
    QMutexLocker lock(&m_mutex);
    if (m_protected.contains(path)) continue;
    const QFileInfo current(path);
    if (!current.exists() || current.isSymLink()) {
      usage.bytes -= entry.size();
      continue;
    }
    // Keep an entry touched or replaced since the scan began.
    if (current.lastModified() != entry.lastModified() || current.size() != entry.size()) continue;
    if (QFile::remove(path)) usage.bytes -= entry.size();
    else usage.removalFailed = true;
  }
  return usage;
}
