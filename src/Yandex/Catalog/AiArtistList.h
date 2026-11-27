#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

namespace AiArtistList {
// Invalid/empty updates never replace the last known good list.
inline constexpr qsizetype maxBytes = 16 * 1024 * 1024;
inline bool validId(const QString &id) {
  static const QRegularExpression pattern(QStringLiteral("\\A[1-9][0-9]{0,19}\\z"));
  return pattern.match(id).hasMatch();
}
// The same ID contract applies to typed lists, menu actions and remote IDs.
inline constexpr qsizetype maxManualIds = 20000;
inline constexpr qsizetype maxManualChars = 512 * 1024;
inline bool parseManual(const QString &text, QSet<QString> &out) {
  if (text.size() > maxManualChars) return false;
  QSet<QString> parsed;
  for (const auto &id : text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
    if (!validId(id)) return false;
    parsed.insert(id);
    if (parsed.size() > maxManualIds) return false;
  }
  out.swap(parsed);
  return true;
}
inline bool parseIds(const QJsonValue &value, QSet<QString> &out) {
  if (!value.isArray()) return false;
  QSet<QString> parsed;
  for (const QJsonValue entry : value.toArray()) {
    const QString id = entry.isString() ? entry.toString().trimmed()
        : (entry.isDouble() ? QString::number(entry.toInteger()) : QString());
    if (!validId(id)) return false;
    parsed.insert(id);
  }
  out.swap(parsed);
  return true;
}
inline bool parse(const QByteArray &data, QSet<QString> &artistsOut,
                  QSet<QString> *tracksOut = nullptr, bool *hasTracksOut = nullptr) {
  if (data.isEmpty() || data.size() > maxBytes) return false;
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(data, &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject()) return false;
  const auto obj = doc.object();
  QSet<QString> artists, tracks;
  if (!parseIds(obj.value(QStringLiteral("artists")), artists) || artists.isEmpty()) return false;
  const bool hasTracks = obj.contains(QStringLiteral("tracks"));
  if (hasTracks && !parseIds(obj.value(QStringLiteral("tracks")), tracks)) return false;
  artistsOut.swap(artists);
  if (tracksOut) tracksOut->swap(tracks);
  if (hasTracksOut) *hasTracksOut = hasTracks;
  return true;
}
}
