#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>

namespace AiArtistList {
// Invalid/empty updates never replace the last known good list.
inline constexpr qsizetype maxBytes = 16 * 1024 * 1024;
inline bool parse(const QByteArray &data, QSet<QString> &out) {
  if (data.isEmpty() || data.size() > maxBytes) return false;
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(data, &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject()) return false;
  const auto artists = doc.object().value(QStringLiteral("artists")).toArray();
  const QRegularExpression validId(QStringLiteral("^[1-9][0-9]*$"));
  QSet<QString> parsed;
  for (const QJsonValue value : artists) {
    const QString id = value.isString() ? value.toString().trimmed()
        : (value.isDouble() ? QString::number(value.toInteger()) : QString());
    if (!validId.match(id).hasMatch()) return false;
    parsed.insert(id);
  }
  if (parsed.isEmpty()) return false;
  out = parsed;
  return true;
}
}
