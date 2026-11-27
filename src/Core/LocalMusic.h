#pragma once
#include "../Models/Track.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QUrl>
#include <utility>

namespace LocalMusic {
inline constexpr int maxTracks = 5000;
inline bool supported(const QString &suffix) {
  const auto ext = suffix.toLower();
  return ext == QStringLiteral("flac") || ext == QStringLiteral("mp3");
}
inline bool localUrl(const QUrl &url) {
  return url.isValid() && url.isLocalFile() && !url.hasQuery() && !url.hasFragment() &&
      QDir::isAbsolutePath(url.toLocalFile());
}
struct Selection { QList<Track> tracks; int index = -1; };
// A snapshot of the visible folder, no recursive scanning or server IDs.
inline Selection makeSelection(const QUrl &folder, const QStringList &paths, int selected) {
  Selection result;
  if (!localUrl(folder) || selected < 0 || selected >= paths.size() || paths.size() > maxTracks) return result;
  const QDir dir(folder.toLocalFile());
  if (!dir.exists()) return result;
  const auto parent = QDir::cleanPath(dir.absolutePath());
  for (int i = 0; i < paths.size(); ++i) {
    const auto &path = paths.at(i);
    if (!QDir::isAbsolutePath(path) || path.startsWith(QLatin1String(":/"))) continue;
    const QFileInfo file(path);
#ifdef Q_OS_WIN
    constexpr auto pathCase = Qt::CaseInsensitive;
#else
    constexpr auto pathCase = Qt::CaseSensitive;
#endif
    if (QDir::cleanPath(file.absolutePath()).compare(parent, pathCase) != 0 ||
        !supported(file.suffix()) || !file.isFile() || !file.isReadable()) continue;
    Track track;
    track.localPath = file.absoluteFilePath();
    track.id = QStringLiteral("local:") + QString::fromLatin1(QCryptographicHash::hash(
        track.localPath.toUtf8(), QCryptographicHash::Sha256).toHex());
    track.title = file.completeBaseName();
    if (track.title.isEmpty()) track.title = file.fileName();
    if (i == selected) result.index = int(result.tracks.size());
    result.tracks.append(std::move(track));
  }
  if (result.index < 0) return {};
  return result;
}
}
