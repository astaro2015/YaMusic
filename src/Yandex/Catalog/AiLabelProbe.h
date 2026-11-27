#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

// Diagnostic only. No unverified key or text may feed the playback policy.
namespace AiLabelProbe {
inline constexpr qsizetype maxBytes = 2 * 1024 * 1024;
inline bool validId(const QString &id) {
  static const QRegularExpression re(QStringLiteral("\\A[1-9][0-9]{0,19}\\z"));
  return re.match(id).hasMatch();
}
inline QString kind(const QJsonValue &v) {
  if (v.isObject()) return QStringLiteral("object");
  if (v.isArray()) return QStringLiteral("array");
  if (v.isString()) return QStringLiteral("string");
  if (v.isDouble()) return QStringLiteral("number");
  if (v.isBool()) return QStringLiteral("bool");
  return QStringLiteral("null");
}
inline bool safeKey(const QString &key) {
  static const QRegularExpression re(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_]{0,47}\\z"));
  if (!re.match(key).hasMatch()) return false;
  const auto lower = key.toLower();
  for (const auto *part : {"token", "cookie", "auth", "secret", "password", "signature", "session", "credential", "email", "phone", "login", "account", "user", "url", "uri"})
    if (lower.contains(QLatin1String(part))) return false;
  return true;
}
inline bool interesting(const QString &key) {
  const auto lower = key.toLower();
  return lower == "ai" || lower.startsWith("ai_") || (key.startsWith("ai") && key.size() > 2 && key.at(2).isUpper()) ||
    lower.contains("artificial") || lower.contains("generat") || lower.contains("synthetic") ||
    lower.contains("disclaim") || lower.contains("label") || lower.contains("mark") ||
    lower.contains("warning") || lower.contains("badge") || lower.contains("meta") || lower.contains("content");
}
inline QString publicLabel(const QString &text) {
  const auto t = text.simplified();
  if (t == QStringLiteral("Трек полностью создан с использованием ИИ")) return QStringLiteral("full");
  if (t == QStringLiteral("Трек частично создан с использованием ИИ")) return QStringLiteral("partial");
  if (t == QStringLiteral("Возможно, трек создан с использованием ИИ")) return QStringLiteral("possible");
  return {};
}
// Do not log arbitrary values, even if a field looks interesting. A known public
// phrase or a short enum made exclusively from these words is sufficient evidence
// for the next schema review. Neither is used as a decision by this release.
inline QString safeMarker(const QJsonValue &v) {
  if (v.isBool()) return v.toBool() ? QStringLiteral("bool:true") : QStringLiteral("bool:false");
  if (v.isDouble()) {
    const auto number = v.toInteger(1000);
    if (number >= -1 && number <= 32) return QStringLiteral("number:") + QString::number(number);
    return {};
  }
  if (!v.isString()) return {};
  const auto s = v.toString();
  if (const auto label = publicLabel(s); !label.isEmpty()) return QStringLiteral("public-label:") + label;
  if (s.size() > 64) return {};
  static const QRegularExpression re(QStringLiteral("\\A(?:AI|GENERATED|GENERATION|FULL|FULLY|PART|PARTLY|PARTIAL|PARTIALLY|POSSIBLE|POSSIBLY|SUSPECTED|DETECTED|CONFIRMED|UNKNOWN|NONE|CONTENT|TRACK|MUSIC|VOCAL|LYRICS|HUMAN|SYNTHETIC|ARTIFICIAL|INTELLIGENCE)(?:[_-](?:AI|GENERATED|GENERATION|FULL|FULLY|PART|PARTLY|PARTIAL|PARTIALLY|POSSIBLE|POSSIBLY|SUSPECTED|DETECTED|CONFIRMED|UNKNOWN|NONE|CONTENT|TRACK|MUSIC|VOCAL|LYRICS|HUMAN|SYNTHETIC|ARTIFICIAL|INTELLIGENCE))*\\z"), QRegularExpression::CaseInsensitiveOption);
  return re.match(s).hasMatch() ? QStringLiteral("enum:") + s : QString();
}
struct Summary {
  bool valid = false;
  QString text;
};
inline bool excludedContainer(const QString &key) {
  const auto lower = key.toLower();
  return lower == "artists" || lower == "artist" || lower == "albums" || lower == "album" ||
      lower == "tracks" || lower == "similartracks" || lower == "alsoinalbums" ||
      lower == "recommendations" || lower == "playlist" || lower == "playlists" ||
      lower == "title" || lower == "lyrics";
}
inline void collect(const QJsonValue &v, const QString &path, int depth, bool candidate,
                    QStringList &out, int &nodes, bool &truncated) {
  if (depth > 6 || nodes >= 512 || out.size() >= 80) { truncated = true; return; }
  ++nodes;
  if (v.isObject()) {
    const auto object = v.toObject();
    // Visit candidate fields first, so ordinary metadata cannot consume the
    // complete diagnostic budget before the likely AI fields are inspected.
    for (int pass = 0; pass < 2; ++pass) {
      for (auto it = object.begin(); it != object.end(); ++it) {
        if (nodes >= 512 || out.size() >= 80) { truncated = true; return; }
        const auto key = it.key();
        if (!safeKey(key) || excludedContainer(key)) continue;
        const bool relevant = candidate || interesting(key);
        if (relevant != (pass == 0)) continue;
        const auto next = path + QLatin1Char('.') + key;
        if (depth <= 1 || relevant) out.append(next + QLatin1Char(':') + kind(it.value()));
        // Descend into generic wrappers of the validated track. For unknown
        // fields never export values; only candidate fields get safeMarker().
        if (relevant || it.value().isObject() || it.value().isArray())
          collect(it.value(), next, depth + 1, relevant, out, nodes, truncated);
      }
    }
  } else if (v.isArray()) {
    const auto array = v.toArray();
    if (array.size() > 8) truncated = true;
    for (qsizetype i = 0; i < qMin<qsizetype>(array.size(), 8); ++i) {
      if (nodes >= 512 || out.size() >= 80) { truncated = true; return; }
      const auto entry = array.at(i);
      if (candidate || entry.isObject() || entry.isArray())
        collect(entry, path + QStringLiteral("[]"), depth + 1, candidate, out, nodes, truncated);
    }
  } else if (candidate) {
    const auto marker = safeMarker(v);
    if (!marker.isEmpty()) out.append(path + QLatin1Char('=') + marker);
  }
}
inline Summary summarize(const QByteArray &body, const QString &expectedId) {
  if (!validId(expectedId) || body.isEmpty() || body.size() > maxBytes) return {false, QStringLiteral("invalid-size-or-id")};
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(body, &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject()) return {false, QStringLiteral("invalid-json")};
  const auto result = doc.object().value(QStringLiteral("result"));
  if (!result.isObject()) return {false, QStringLiteral("missing-result")};
  const auto track = result.toObject().value(QStringLiteral("track"));
  if (!track.isObject()) return {false, QStringLiteral("missing-track")};
  const auto id = track.toObject().value(QStringLiteral("id"));
  const auto actualId = id.isString() ? id.toString() : (id.isDouble() ? QString::number(id.toInteger()) : QString());
  if (actualId != expectedId) return {false, QStringLiteral("track-id-mismatch")};
  QStringList fields;
  int nodes = 0;
  bool truncated = false;
  collect(track, QStringLiteral("result.track"), 0, false, fields, nodes, truncated);
  // Some APIs attach labels next to the track rather than inside it. Only
  // inspect explicitly interesting sibling keys, never other track collections.
  const auto rootResult = result.toObject();
  for (auto it = rootResult.begin(); it != rootResult.end(); ++it) {
    if (!safeKey(it.key()) || excludedContainer(it.key()) || !interesting(it.key())) continue;
    if (nodes >= 512 || fields.size() >= 80) { truncated = true; break; }
    const auto path = QStringLiteral("result.") + it.key();
    fields.append(path + QLatin1Char(':') + kind(it.value()));
    collect(it.value(), path, 1, true, fields, nodes, truncated);
  }
  auto text = fields.join(QStringLiteral("; "));
  if (text.size() > 5900) { text = text.left(5900); truncated = true; }
  if (truncated) text += QStringLiteral("; diagnostic-truncated");
  return {true, text};
}
}
