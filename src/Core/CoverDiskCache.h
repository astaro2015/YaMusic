#pragma once

#include <QMutex>
#include <QSet>
#include <QString>
#include <atomic>
#include <memory>

class QSaveFile;

class CoverDiskCache {
public:
  static constexpr int limitMiB = 150;
  static constexpr int trimToMiB = 120;
  static constexpr qint64 bytesPerMiB = 1024 * 1024;
  struct Usage {
    qint64 bytes = 0;
    bool removalFailed = false;
  };

  explicit CoverDiskCache(QString directory);
  static std::shared_ptr<CoverDiskCache> applicationCache();

  QString artworkPath(const QString &url) const;
  QString mediaPath(const QString &trackId, const QString &uri) const;
  void protectCurrent(const QString &trackId, const QString &uri);
  bool markUsed(const QString &path);
  bool commit(QSaveFile &file);
  quint64 writeRevision() const;
  Usage maintain(bool clear);

private:
  QString entryPath(const QByteArray &key, bool media) const;
  const QString m_directory;
  QMutex m_mutex;
  QSet<QString> m_protected;
  std::atomic<quint64> m_writeRevision{0};
};
