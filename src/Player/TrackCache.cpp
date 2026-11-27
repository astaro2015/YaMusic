#include "TrackCache.h"
#include "CacheFileStamp.h"
#include "LosslessFormat.h"
#include "CacheFormat.h"
#include <QSaveFile>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QUuid>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>
#include <cstdio>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// Расширение файла кэша по кодеку стрима: оно нужно только для порядка
// на диске, содержимое определяется по байтам.
QString extensionFor(const QString &codec) {
  const QString normalized = codec.trimmed().toLower();

  if (normalized == QLatin1String("mp3")) return QStringLiteral("mp3");
  if (normalized == QLatin1String("flac-mp4")) return QStringLiteral("m4a");
  if (normalized == QLatin1String("flac")) return QStringLiteral("flac");
  if (normalized == QLatin1String("opus")) return QStringLiteral("opus");
  if (normalized == QLatin1String("aac") || normalized == QLatin1String("he-aac")
      || normalized == QLatin1String("m4a")) {
    return QStringLiteral("m4a");
  }

  return QStringLiteral("bin");
}

// Рядом с каждым файлом кэша лежит его описание: кодек и битрейт.
QString metaPathFor(const QString &directory, const QString &identity) {
  return directory + QLatin1Char('/') + identity + QStringLiteral(".meta");
}

constexpr qint64 kMaxAudioSize = 256LL * 1024 * 1024;

bool validIdentity(const QString &identity) {
  static thread_local const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_-]{1,200}$"));
  return allowed.match(identity).hasMatch();
}

bool audioSuffix(const QString &suffix) {
  return suffix == "mp3" || suffix == "flac" || suffix == "m4a" || suffix == "opus" || suffix == "aac";
}

QString digestPath(const QString &audioPath) { return audioPath + QStringLiteral(".sha256"); }
QString pendingPath(const QString &audioPath) { return audioPath + QStringLiteral(".pending"); }
bool pending(const QString &audioPath) { const QFileInfo p(pendingPath(audioPath)); return p.exists() || p.isSymLink(); }

bool cancelled(const std::atomic<bool> *flag) { return flag && flag->load(std::memory_order_acquire); }

// A cheap identity/change stamp, not a cryptographic proof. No read of audio.
// A fresh handle is used for each observation; an external writer can still
// race the subsequent path-based decoder open. Fail closed if unavailable.
QByteArray fileStamp(const QString &path) {
#ifdef Q_OS_WIN
  const auto native = QDir::toNativeSeparators(path);
  const auto stamp = CacheFileStamp::read(reinterpret_cast<const wchar_t *>(native.utf16()));
#else
  const auto native = QFile::encodeName(path);
  const auto stamp = CacheFileStamp::read(native.constData());
#endif
  if (!stamp) return {};
  return QByteArray::number(qulonglong(stamp->volume)) + ':' +
      QByteArray::number(qulonglong(stamp->identity)) + ':' +
      QByteArray::number(qulonglong(stamp->change)) + ':' +
      QByteArray::number(qulonglong(stamp->fraction));
}

QByteArray digestFor(const QString &path, const std::atomic<bool> *cancel = nullptr) {
  if (cancelled(cancel)) return {};
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > kMaxAudioSize) return {};
  const auto expectedSize = file.size();
  if (expectedSize <= 0 || expectedSize > kMaxAudioSize) return {};
  QCryptographicHash hash(QCryptographicHash::Sha256);
  qint64 remaining = expectedSize;
  while (remaining > 0) {
    if (cancelled(cancel)) return {};
    const auto bytes = file.read(qMin<qint64>(remaining, 1024 * 1024));
    if (bytes.isEmpty()) return {};
    hash.addData(bytes);
    remaining -= bytes.size();
  }
  if (!file.read(1).isEmpty() || file.error() != QFileDevice::NoError || file.size() != expectedSize) return {};
  return cancelled(cancel) ? QByteArray() : hash.result().toHex();
}

// Save only small metadata. Never read or copy the previous audio on the GUI thread.
struct MetadataSnapshot {
  QString path;
  QByteArray bytes;
  bool existed = false;
};
bool snapshotMetadata(const QString &path, MetadataSnapshot &snapshot) {
  snapshot.path = path;
  const QFileInfo info(path);
  if (info.isSymLink()) return false;
  if (!info.exists()) return true;
  if (!info.isFile() || info.size() > 1024) return false;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return false;
  snapshot.bytes = file.read(1025);
  if (snapshot.bytes.size() > 1024 || !file.atEnd() || file.error() != QFileDevice::NoError) return false;
  snapshot.existed = true;
  return true;
}
bool saveMetadata(const QString &path, const QByteArray &bytes) {
  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
bool restoreMetadata(const MetadataSnapshot &snapshot) {
  if (snapshot.existed) return saveMetadata(snapshot.path, snapshot.bytes);
  const QFileInfo info(snapshot.path);
  return (!info.exists() && !info.isSymLink()) || QFile::remove(snapshot.path);
}

// Same-directory atomic replacement. No copy fallback on the owner thread.
bool replaceFromStage(const QString &source, const QString &target) {
#ifdef Q_OS_WIN
  const auto from = QDir::toNativeSeparators(source), to = QDir::toNativeSeparators(target);
  return MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),
                     reinterpret_cast<LPCWSTR>(to.utf16()), MOVEFILE_REPLACE_EXISTING) != 0;
#else
  const auto from = QFile::encodeName(source), to = QFile::encodeName(target);
  return std::rename(from.constData(), to.constData()) == 0;
#endif
}
} // namespace

struct TrackCache::ReplacementStage {
  QString path;
  qint64 size = -1;
  QDateTime modified;
  QByteArray digest, stamp;
  ~ReplacementStage() { if (!path.isEmpty()) QFile::remove(path); }
};

TrackCache::TrackCache()
    : m_directory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                  + QStringLiteral("/streams")) {}

bool TrackCache::isolateForConcurrentUse() {
  if (m_directoryLease || m_privateDirectory) return m_enabled;
  if (QDir().mkpath(m_directory)) {
    auto lease=std::make_unique<QLockFile>(QDir(m_directory).filePath(".yamusic-owner.lock"));
    lease->setStaleLockTime(0); // a live owner never expires merely due to age
    if(lease->tryLock(0)){m_directoryLease=std::move(lease);return true;}
  }
  auto dir=std::make_unique<QTemporaryDir>(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath("YaMusic-streams-XXXXXX"));
  if(!dir->isValid()){m_enabled=false;return false;}
  m_directory=dir->path();m_privateDirectory=std::move(dir);return true;
}

void TrackCache::setDirectory(const QString &path) {
  if(m_directoryLease || m_privateDirectory) return; // directory lease is lifetime-bound
  m_directory = path;
  m_enabled = !path.isEmpty();
  m_verified.clear();
  m_accessed.clear();
  m_protected.clear();
}

QString TrackCache::directory() const {
  return m_directory;
}

void TrackCache::setLimitBytes(qint64 bytes) {
  m_limitBytes = qMax<qint64>(0, bytes);
}

qint64 TrackCache::limitBytes() const {
  return m_limitBytes;
}

QString TrackCache::identityFor(const QString &trackId, const QString &quality) {
  if (quality.isEmpty()) return trackId.trimmed();
  return QStringLiteral("q2_") + QString::fromLatin1(trackId.trimmed().toUtf8().toHex())
      + QLatin1Char('_') + quality;
}

QString TrackCache::pathFor(const QString &identity, bool forceIntegrity) const {
  return findPath(identity, forceIntegrity, true);
}

TrackCache::Lookup TrackCache::verifyLookup(const QString &directory, const QString &identity,
    const std::atomic<bool> *cancel) {
  if (cancelled(cancel)) return {};
  TrackCache reader;
  reader.setDirectory(directory);
  const auto path = reader.findPath(identity, true, true, cancel);
  if (cancelled(cancel) || path.isEmpty()) return {};
  const auto verified = reader.m_verified.constFind(path);
  if (verified == reader.m_verified.cend()) return {};
  return {directory, identity, path, verified->codec, verified->size, verified->modified, verified->digest, verified->stamp};
}

QString TrackCache::acceptLookup(const Lookup &lookup) {
  if (!m_protected.contains(lookup.identity) || !rememberLookup(lookup)) return {};
  return lookup.path;
}

QString TrackCache::verifiedPath(const QString &identity) const {
  return findPath(identity, false, false);
}

bool TrackCache::rememberLookup(const Lookup &lookup) {
  if (!m_enabled || lookup.directory != m_directory || !validIdentity(lookup.identity) ||
      lookup.path.isEmpty() || lookup.size <= 0 || lookup.digest.size() != 64 || lookup.stamp.isEmpty()) return false;
  const QFileInfo candidate(lookup.path);
  if (candidate.absolutePath() != QDir(m_directory).absolutePath() ||
      candidate.completeBaseName() != lookup.identity || !audioSuffix(candidate.suffix().toLower())) return false;
  if (m_verified.size() >= 512) m_verified.clear();
  m_verified.insert(lookup.path, Verified{lookup.size, lookup.modified, lookup.digest, lookup.codec, lookup.stamp});
  const auto path = findPath(lookup.identity, false, false);
  if (path == lookup.path) return true;
  m_verified.remove(lookup.path);
  return false;
}

QString TrackCache::findPath(const QString &identity, bool forceIntegrity, bool allowHash,
    const std::atomic<bool> *cancel) const {
  const QString wanted = identity.trimmed();

  if (!m_enabled || !validIdentity(wanted)) return {};

  // Direct lookup avoids rescanning the entire cache on every UI poll.
  for (const auto &extension : {"flac", "m4a", "mp3", "opus", "aac"}) {
    if (cancelled(cancel)) return {};
    const QFileInfo info(QDir(m_directory).filePath(wanted + QLatin1Char('.') + QString::fromLatin1(extension)));
    if (!info.isFile() || info.isSymLink()) continue;
    const auto suffix = info.suffix().toLower();
    const bool lossless = wanted.startsWith("q2_") && wanted.endsWith("_lossless");
    if (lossless && suffix != "flac" && suffix != "m4a") continue;
    QString codec = suffix == "m4a" ? (lossless ? "flac-mp4" : "m4a") : suffix;
    if (!lossless && suffix == "m4a") {
      QString stored; loadMeta(wanted, &stored, nullptr);
      if (stored == "flac-mp4") codec = stored;
    }
    if (!verifyIntegrity(info, codec, forceIntegrity, allowHash, cancel)) continue;
    return info.absoluteFilePath();
  }

  return {};
}

bool TrackCache::verifyIntegrity(const QFileInfo &info, const QString &codec, bool force, bool allowHash,
    const std::atomic<bool> *cancel) const {
  if (cancelled(cancel)) return false;
  const auto path = info.absoluteFilePath();
  if(pending(path))return false; // interrupted publication is never treated as legacy
  QByteArray expected;
  const QFileInfo sidecar(digestPath(path));
  if (sidecar.exists() || sidecar.isSymLink()) {
    QFile checksum(sidecar.absoluteFilePath());
    if (sidecar.isSymLink() || !checksum.open(QIODevice::ReadOnly) || checksum.size() != 64) return false;
    expected = checksum.read(64);
    if (expected.size() != 64 || QByteArray::fromHex(expected).size() != 32 ||
        QByteArray::fromHex(expected).toHex() != expected) return false;
  }
  // Legacy entries are intentionally treated as cache misses. A digest alone
  // does not prove that the bytes have ever been decoded successfully.
  if (expected.isEmpty()) return false;
  const QString metaName = metaPathFor(m_directory, info.completeBaseName());
  QFile meta(metaName);
  if (QFileInfo(metaName).isSymLink() || !meta.open(QIODevice::ReadOnly) || meta.size() > 1024) return false;
  const auto manifest = meta.read(1025);
  if (manifest.size() > 1024 || !meta.atEnd() || meta.error() != QFileDevice::NoError) return false;
  const auto lines = manifest.split('\n');
  if (lines.size() != 4 || lines[2] != "decoded-v2" || lines[3] != expected ||
      extensionFor(QString::fromUtf8(lines[0])) != info.suffix().toLower() ||
      (codec == "flac-mp4" && lines[0] != "flac-mp4")) return false;
  bool bitrateOk = false; const auto bitrate = lines[1].toInt(&bitrateOk);
  if (!bitrateOk || bitrate < 0) return false;
  const auto stamp = fileStamp(path);
  if (stamp.isEmpty()) return false;
  const auto it = m_verified.constFind(path);
  if (!force && it != m_verified.cend() && it->size == info.size() && it->modified == info.lastModified() &&
      it->digest == expected && it->codec == codec && it->stamp == stamp) return true;
  if (!allowHash) return false;
  const auto originalSize = info.size();
  const auto originalModified = info.lastModified();
  if (!validAudioFile(path, codec) || (!expected.isEmpty() && digestFor(path, cancel) != expected)) {
    m_verified.remove(path);
    return false;
  }
  if (cancelled(cancel)) return false;
  if (m_verified.size() >= 512) m_verified.clear();
  const QFileInfo after(path);
  if (!after.isFile() || after.isSymLink() || after.size() != originalSize ||
      after.lastModified() != originalModified || fileStamp(path) != stamp || pending(path)) return false;
  m_verified.insert(path, Verified{info.size(), info.lastModified(), expected, codec, stamp});
  return true;
}

bool TrackCache::validLosslessFile(const QString &path, const QString &codec) {
  return (codec == "flac" || codec == "flac-mp4") && validAudioFile(path, codec);
}

bool TrackCache::validAudioFile(const QString &path, const QString &codec) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return false;
  const auto size=f.size();
  if(size<=0 || size>kMaxAudioSize)return false;
  auto *data = f.map(0, size);
  if (!data) return false;
  const auto name = codec.trimmed().toLower().toLatin1();
  const bool valid = CacheFormat::valid({reinterpret_cast<const char *>(data), static_cast<size_t>(size)}, {name.constData(), static_cast<size_t>(name.size())});
  f.unmap(data);
  return valid;
}

bool TrackCache::contains(const QString &identity) const {
  return !pathFor(identity).isEmpty();
}

void TrackCache::touch(const QString &identity) const {
  // Touch only an already verified entry; never trigger a second hash.
  const QString path = findPath(identity, false, false);

  if (path.isEmpty()) return;

  // Keep recency separate from the verified audio's metadata. A touch must
  // never legitimize an external write or change the verification stamp.
  if (m_accessed.size() >= 512 && !m_accessed.contains(path)) m_accessed.clear();
  m_accessed.insert(path, QDateTime::currentDateTimeUtc());
}

QString TrackCache::writePath(const QString &identity, const QString &codec) const {
  if (!m_enabled || !validIdentity(identity) || !QDir().mkpath(m_directory)) return {};
  const auto extension = extensionFor(codec);
  if (!audioSuffix(extension)) return {};
  QDir dir(m_directory);
  // Multiple instances may be using the same cache. Never remove another
  // active download. Clean only abandoned partials older than one day.
  const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-1);
  for (const auto &info : dir.entryInfoList({QStringLiteral("*.part")}, QDir::Files | QDir::NoSymLinks))
    if (info.lastModified() < cutoff) QFile::remove(info.absoluteFilePath());
  return dir.filePath(identity + QLatin1Char('.') + extension + QLatin1Char('.') +
      QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".part"));
}

TrackCache::PreparedWrite TrackCache::prepareValidatedWrite(const QString &directory,
    const QString &path, const QString &identity, const QString &codec,
    const std::atomic<bool> *cancel) {
  if (cancelled(cancel)) return {};
  const QFileInfo before(path);
  const auto stamp = fileStamp(path);
  if (stamp.isEmpty() || !validIdentity(identity) || !audioSuffix(extensionFor(codec)) ||
      before.absolutePath() != QDir(directory).absolutePath() || before.isSymLink() ||
      !before.fileName().startsWith(identity + QLatin1Char('.')) || before.suffix() != "part" ||
      !before.isFile() || before.size() <= 0 || before.size() > kMaxAudioSize ||
      !validAudioFile(path, codec)) return {};
  const auto size = before.size();
  const auto modified = before.lastModified();
  const auto digest = digestFor(path, cancel);
  const QFileInfo after(path);
  if (cancelled(cancel) || digest.size() != 64 || !after.isFile() || after.isSymLink() ||
      after.size() != size || after.lastModified() != modified || fileStamp(path) != stamp) return {};
  PreparedWrite prepared{directory, path, identity, codec, size, modified, digest, {}, stamp};
  const auto target = QDir(directory).absoluteFilePath(identity + QLatin1Char('.') + extensionFor(codec));
  if (!QFileInfo::exists(target)) return prepared;

  // Rehash the actual copied bytes, as in the former synchronous replacement.
  // Use a private, same-directory file; it is never discoverable as cache audio.
  QFile source(path);
  auto replacement = std::make_shared<ReplacementStage>();
  const auto stagedPath = QDir(directory).filePath(identity + QStringLiteral(".replace-") +
      QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".part"));
  if (QFileInfo::exists(stagedPath) || QFileInfo(stagedPath).isSymLink()) return {};
  QSaveFile stage(stagedPath);
  if (!source.open(QIODevice::ReadOnly) || !stage.open(QIODevice::WriteOnly)) return {};
  QCryptographicHash hash(QCryptographicHash::Sha256);
  qint64 copied = 0;
  while (copied < size) {
    if (cancelled(cancel)) return {};
    const auto data = source.read(qMin<qint64>(size - copied, 1024 * 1024));
    if (data.isEmpty() || stage.write(data) != data.size()) return {};
    copied += data.size(); hash.addData(data);
  }
  if (!source.read(1).isEmpty() || source.error() != QFileDevice::NoError ||
      source.size() != size || hash.result().toHex() != digest || cancelled(cancel) || !stage.commit()) return {};
  replacement->path = stagedPath;
  const QFileInfo staged(stagedPath);
  if (!staged.isFile() || staged.isSymLink() || staged.size() != size) return {};
  replacement->size = size;
  replacement->modified = staged.lastModified(); replacement->digest = digest;
  replacement->stamp = fileStamp(stagedPath);
  if (replacement->stamp.isEmpty() || fileStamp(path) != stamp) return {};
  prepared.replacement = std::move(replacement);
  return prepared;
}

bool TrackCache::finishValidatedWrite(const QString &writePath, const QString &identity, const QString &codec,
                                      int bitrateKbps, QString *error) {
  const QFileInfo info(writePath);
  if (!m_enabled || !validIdentity(identity) || !audioSuffix(extensionFor(codec)) ||
      info.absolutePath() != QDir(m_directory).absolutePath() || info.isSymLink() ||
      !info.fileName().startsWith(identity + QLatin1Char('.')) || info.suffix() != "part") {
    if (error) *error = QStringLiteral("Некорректный путь аудиокэша");
    return false;
  }
  if (bitrateKbps < 0 || m_protected.contains(identity)) {
    QFile::remove(writePath);
    if (error) *error = QStringLiteral("Некорректные метаданные или аудиокэш используется проигрывателем");
    return false;
  }
  const auto prepared = prepareValidatedWrite(m_directory, writePath, identity, codec);
  if (prepared.digest.isEmpty()) {
    QFile::remove(writePath);
    if (error) *error = QStringLiteral("Неверный формат или контрольная сумма аудиокэша");
    return false;
  }
  return finishPreparedWrite(prepared, bitrateKbps, error);
}

bool TrackCache::finishPreparedWrite(const PreparedWrite &prepared, int bitrateKbps, QString *error) {
  const auto &writePath = prepared.path;
  const auto &identity = prepared.identity;
  const auto &codec = prepared.codec;
  const auto &digest = prepared.digest;
  const QFileInfo info(writePath);
  if (!m_enabled || prepared.directory != m_directory || !validIdentity(identity) ||
      !audioSuffix(extensionFor(codec)) || info.absolutePath() != QDir(m_directory).absolutePath() ||
      info.isSymLink() || !info.fileName().startsWith(identity + QLatin1Char('.')) || info.suffix() != "part") {
    if (error) *error = QStringLiteral("Некорректный подготовленный путь аудиокэша");
    return false;
  }
  if (bitrateKbps < 0 || m_protected.contains(identity) || !info.isFile() ||
      prepared.size <= 0 || prepared.size > kMaxAudioSize || info.size() != prepared.size ||
      info.lastModified() != prepared.modified || prepared.stamp.isEmpty() ||
      fileStamp(writePath) != prepared.stamp || digest.size() != 64 ||
      QByteArray::fromHex(digest).toHex() != digest) {
    QFile::remove(writePath);
    if (error) *error = QStringLiteral("Аудиокэш изменился или используется проигрывателем");
    return false;
  }
  const QString target = QDir(m_directory).absoluteFilePath(identity + QLatin1Char('.') + extensionFor(codec));
  const auto &stage = prepared.replacement;
  if (stage || QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
    const QFileInfo staged(stage ? stage->path : QString());
    if (!stage || staged.absolutePath() != info.absolutePath() || staged.isSymLink() ||
        !staged.isFile() || staged.size() != stage->size || stage->size != prepared.size ||
        staged.lastModified() != stage->modified || stage->stamp.isEmpty() ||
        fileStamp(stage->path) != stage->stamp || stage->digest != digest ||
        QFileInfo(target).isSymLink()) {
      QFile::remove(writePath);
      if (error) *error = QStringLiteral("Замена аудиокэша не подготовлена или файл изменился");
      return false;
    }
  }
  // Keep the previous audio untouched until BOTH metadata commits succeed.
  // The pending marker rejects readers during publication. Restore the small
  // previous metadata on a normal I/O failure; if rollback fails, fail closed.
  MetadataSnapshot oldDigest, oldManifest;
  if (!snapshotMetadata(digestPath(target), oldDigest) ||
      !snapshotMetadata(metaPathFor(m_directory, identity), oldManifest)) {
    QFile::remove(writePath);
    if (error) *error = QStringLiteral("Невозможно безопасно сохранить прежние метаданные аудиокэша");
    return false;
  }
  const bool wasPending = pending(target);
  if (QFileInfo(pendingPath(target)).isSymLink() ||
      !saveMetadata(pendingPath(target), QByteArray("v1\n"))) {
    QFile::remove(writePath);
    if (error) *error = QStringLiteral("Не удалось начать транзакцию аудиокэша");
    return false;
  }
  m_verified.remove(target);
  bool digestCommitted = false, manifestCommitted = false;
  const auto rollback = [&]() {
    // Attempt both restores even if one fails. Never remove a pre-existing
    // marker (the previous transaction might already be incomplete).
    const bool manifestOk = !manifestCommitted || restoreMetadata(oldManifest);
    const bool digestOk = !digestCommitted || restoreMetadata(oldDigest);
    if (manifestOk && digestOk && !wasPending) QFile::remove(pendingPath(target));
    QFile::remove(writePath);
  };
  digestCommitted = saveMetadata(digestPath(target), digest);
  if (!digestCommitted) {
    rollback();
    if (error) *error = QStringLiteral("Не удалось сохранить контрольную сумму аудиокэша");
    return false;
  }
  manifestCommitted = writeManifest(identity, codec, bitrateKbps, digest);
  if (!manifestCommitted) {
    rollback();
    if (error) *error = QStringLiteral("Не удалось опубликовать метаданные аудиокэша");
    return false;
  }
  // Check again after metadata writes, before replacing the audio.
  if (fileStamp(writePath) != prepared.stamp || (stage && fileStamp(stage->path) != stage->stamp)) {
    rollback();
    if (error) *error = QStringLiteral("Аудиокэш изменился перед публикацией");
    return false;
  }
  bool published = false;
  if (stage) {
    published = replaceFromStage(stage->path, target);
  } else if (!QFileInfo::exists(target) && !QFileInfo(target).isSymLink()) {
#ifdef Q_OS_WIN
    const auto from = QDir::toNativeSeparators(writePath), to = QDir::toNativeSeparators(target);
    published = MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),
                            reinterpret_cast<LPCWSTR>(to.utf16()), 0) != 0;
#else
    published = QFile::rename(writePath, target);
#endif
  }
  if (!published) {
    rollback();
    if (error) *error = QStringLiteral("Не удалось опубликовать аудиокэш");
    return false;
  }
  QFile::remove(writePath);
  if (!QFile::remove(pendingPath(target))) {
    if (error) *error = QStringLiteral("Не удалось завершить транзакцию аудиокэша");
    return false;
  }
  const QFileInfo done(target);
  if (m_verified.size() >= 512) m_verified.clear();
  const auto doneStamp = fileStamp(target);
  if (!doneStamp.isEmpty()) m_verified.insert(target, Verified{done.size(), done.lastModified(), digest, codec.trimmed().toLower(), doneStamp});
  m_accessed.remove(target);
  return true;
}

void TrackCache::remove(const QString &identity) {
  if (!m_enabled || !validIdentity(identity) || m_protected.contains(identity)) return;
  for (const auto &info : files()) {
    if (info.completeBaseName() != identity) continue;
    if (QFile::remove(info.absoluteFilePath())) { QFile::remove(digestPath(info.absoluteFilePath())); QFile::remove(pendingPath(info.absoluteFilePath())); }
    m_verified.remove(info.absoluteFilePath());
    m_accessed.remove(info.absoluteFilePath());
  }
  QFile::remove(metaPathFor(m_directory, identity));
}

bool TrackCache::writeManifest(const QString &identity, const QString &codec, int bitrateKbps, const QByteArray &digest) const {
  if (!m_enabled || !validIdentity(identity)) return false;

  if(!QDir().mkpath(m_directory))return false;

  QByteArray content = codec.trimmed().toLower().toUtf8() + "\n" + QByteArray::number(bitrateKbps);
  if (bitrateKbps < 0 || digest.size() != 64 || QByteArray::fromHex(digest).toHex() != digest) return false;
  content += "\ndecoded-v2\n" + digest;
  return saveMetadata(metaPathFor(m_directory, identity), content);
}

void TrackCache::loadMeta(const QString &identity, QString *codec, int *bitrateKbps) const {
  if (codec != nullptr) codec->clear();
  if (bitrateKbps != nullptr) *bitrateKbps = 0;

  if (!m_enabled || !validIdentity(identity)) return;
  QFile file(metaPathFor(m_directory, identity));

  if (QFileInfo(file.fileName()).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 1024) return;
  const auto manifest = file.read(1025);
  if (manifest.size() > 1024 || !file.atEnd() || file.error() != QFileDevice::NoError) return;
  const QList<QByteArray> lines = manifest.split('\n');
  file.close();

  if (codec != nullptr && !lines.isEmpty()) *codec = QString::fromUtf8(lines.at(0)).trimmed();

  if (bitrateKbps != nullptr && lines.size() > 1) *bitrateKbps = lines.at(1).trimmed().toInt();
}

void TrackCache::clear() {
  if(!m_enabled)return;
  QDir dir(m_directory);

  if (!dir.exists()) return;

  for (const QFileInfo &info : dir.entryInfoList(QDir::Files | QDir::NoSymLinks | QDir::NoDotAndDotDot)) {
    const auto suffix = info.suffix().toLower();
    if (m_protected.contains(info.completeBaseName())) continue;
    if (audioSuffix(suffix)) {
      if (QFile::remove(info.absoluteFilePath())) { QFile::remove(digestPath(info.absoluteFilePath())); QFile::remove(pendingPath(info.absoluteFilePath())); }
    } else if (suffix == "meta") {
      QFile::remove(info.absoluteFilePath());
    }
  }
  m_verified.clear();
  m_accessed.clear();
}

qint64 TrackCache::totalBytes() const {
  qint64 total = 0;

  for (const QFileInfo &info : files())
    total += info.size();

  return total;
}

void TrackCache::evictIfNeeded(const QString &keepIdentity) {
  QList<QFileInfo> cached = files();
  qint64 total = 0;

  for (const QFileInfo &info : cached)
    total += info.size();

  if (total <= m_limitBytes) return;

  const auto lastUsed = [this](const QFileInfo &info) {
    return qMax(info.lastModified(), m_accessed.value(info.absoluteFilePath()));
  };
  std::sort(cached.begin(), cached.end(), [&lastUsed](const QFileInfo &left, const QFileInfo &right) {
    return lastUsed(left) < lastUsed(right);
  });

  for (const QFileInfo &info : cached) {
    if (total <= m_limitBytes) break;
    if (m_protected.contains(info.completeBaseName()) ||
        (!keepIdentity.isEmpty() && info.completeBaseName() == keepIdentity)) continue;

    const qint64 size = info.size();

    if (QFile::remove(info.absoluteFilePath())) {
      total -= size;
      m_verified.remove(info.absoluteFilePath());
      m_accessed.remove(info.absoluteFilePath());
      QFile::remove(digestPath(info.absoluteFilePath()));
      QFile::remove(pendingPath(info.absoluteFilePath()));
      const auto metaName = metaPathFor(m_directory, info.completeBaseName());
      QFile meta(metaName);
      if (meta.open(QIODevice::ReadOnly) && meta.size() <= 1024) {
        const auto stored = QString::fromUtf8(meta.readLine(1025)).trimmed();
        meta.close();
        if (extensionFor(stored) == info.suffix().toLower()) QFile::remove(metaName);
      }
    }
  }
}

void TrackCache::setProtectedIdentities(const QSet<QString> &identities) {
  if (m_protected == identities) return;
  m_protected = identities;
  evictIfNeeded();
}

QList<QFileInfo> TrackCache::files() const {
  QList<QFileInfo> result;
  if(!m_enabled)return result;
  QDir dir(m_directory);

  if (!dir.exists()) return result;

  const QFileInfoList entries =
      dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);

  for (const QFileInfo &info : entries) {
    // .part — незавершённая докачка, .meta — описание рядом с файлом:
    // ни то, ни другое не аудио и в подсчёте кэша не участвует.
    if (info.isSymLink()) continue;
    if (!audioSuffix(info.suffix().toLower())) continue;
    result.append(info);
  }

  return result;
}
