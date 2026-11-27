#pragma once

#include <QList>
#include <QHash>
#include <QSet>
#include <QDateTime>
#include <QByteArray>
#include <QString>
#include <QLockFile>
#include <QTemporaryDir>
#include <memory>
#include <atomic>

class QFileInfo;

// Дисковый кэш скачанных стримов: один каталог, лимит размера и
// вытеснение по давности использования.
//
// Имени файла достаточно, чтобы обойтись без индекса: в нём закодированы
// трек и качество, а размер и время последнего использования берутся у
// самого файла. Каталог сканируется при каждом обращении — файлов там
// десятки, это дешевле, чем держать состояние в памяти и расходиться с
// диском.
//
// Незавершённая докачка пишется в файл ".part" и переименовывается только
// после успеха, поэтому оборванный стрим в кэш не попадает.
class TrackCache {
public:
  TrackCache();
  // Called before any production cache access. Other instances get a private cache.
  [[nodiscard]] bool isolateForConcurrentUse();

  void setDirectory(const QString &path);
  QString directory() const;

  void setLimitBytes(qint64 bytes);
  qint64 limitBytes() const;

  // Versioned cache identity: track and requested quality. Empty quality is legacy.
  static QString identityFor(const QString &trackId, const QString &quality = {});

  // Существующий файл кэша для файла трека или пустая строка.
  QString pathFor(const QString &identity, bool forceIntegrity = false) const;
  struct Lookup {
    QString directory, identity, path, codec;
    qint64 size = -1;
    QDateTime modified;
    QByteArray digest;
    QByteArray stamp;
  };
  [[nodiscard]] bool enabled() const { return m_enabled; }
  [[nodiscard]] static Lookup verifyLookup(const QString &directory, const QString &identity,
      const std::atomic<bool> *cancel = nullptr);
  [[nodiscard]] QString acceptLookup(const Lookup &lookup);
  // Metadata-only owner-side checks; never hash. Warming does not grant a playback lease.
  [[nodiscard]] QString verifiedPath(const QString &identity) const;
  [[nodiscard]] bool rememberLookup(const Lookup &lookup);

  static bool validAudioFile(const QString &path, const QString &codec);
  static bool validLosslessFile(const QString &path, const QString &codec);
  bool contains(const QString &identity) const;

  // Отмечает файл как использованный: вытеснение смотрит на это время.
  void touch(const QString &identity) const;

  // Путь, в который качать: временный, рядом с будущим готовым файлом.
  QString writePath(const QString &identity, const QString &codec) const;

  // Проверяет размер скачанного и переименовывает временный файл в
  // готовый. false — файл удалён, в error причина.
  // Caller must have successfully decoded the closed, private partial file.
  bool finishValidatedWrite(const QString &writePath, const QString &identity, const QString &codec,
                            int bitrateKbps, QString *error);

  // Private partial preparation is read-only and can run on a worker.
  // Publication and identity protection remain on the cache owner thread.
  struct ReplacementStage;
  struct PreparedWrite {
    QString directory, path, identity, codec;
    qint64 size = -1;
    QDateTime modified;
    QByteArray digest;
    std::shared_ptr<const ReplacementStage> replacement;
    QByteArray stamp;
  };
  [[nodiscard]] static PreparedWrite prepareValidatedWrite(const QString &directory,
      const QString &path, const QString &identity, const QString &codec,
      const std::atomic<bool> *cancel = nullptr);
  bool finishPreparedWrite(const PreparedWrite &prepared, int bitrateKbps, QString *error);

  // Кодек и битрейт опубликованного файла читаются из единого манифеста.
  void loadMeta(const QString &identity, QString *codec, int *bitrateKbps) const;

  void remove(const QString &identity);

  void clear();

  qint64 totalBytes() const;

  // Удаляет давно не использованные файлы, пока кэш не войдёт в лимит.
  // Файл с этим опознаванием не трогается: он играет прямо сейчас.
  void evictIfNeeded(const QString &keepIdentity = {});
  void setProtectedIdentities(const QSet<QString> &identities);

private:
  bool writeManifest(const QString &identity, const QString &codec, int bitrateKbps, const QByteArray &digest) const;
  QList<QFileInfo> files() const;
  QString findPath(const QString &identity, bool forceIntegrity, bool allowHash,
      const std::atomic<bool> *cancel = nullptr) const;
  bool verifyIntegrity(const QFileInfo &info, const QString &codec, bool force, bool allowHash,
      const std::atomic<bool> *cancel = nullptr) const;
  struct Verified {
    qint64 size = -1;
    QDateTime modified;
    QByteArray digest;
    QString codec;
    QByteArray stamp;
  };
  mutable QHash<QString, QDateTime> m_accessed;
  mutable QHash<QString, Verified> m_verified;
  QSet<QString> m_protected;

  QString m_directory;
  std::unique_ptr<QLockFile> m_directoryLease;
  std::unique_ptr<QTemporaryDir> m_privateDirectory;
  bool m_enabled = true;
  qint64 m_limitBytes = 500LL * 1024 * 1024;
};
