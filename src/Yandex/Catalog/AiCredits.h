#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

// Schema evidence: entropious/vscode_music src/api.ts and aiMarks.ts;
// MarshalX credits endpoint. Not an authenticated capture of this client.
namespace AiCredits {
enum Mark { Failed = -1, Unlabelled = 0, Full = 1, Partial = 2, Possible = 4, Unknown = 8 };
inline constexpr qsizetype maxBytes = 256 * 1024;
inline Mark classify(const QString &value) {
  const auto v = value.simplified().toCaseFolded();
  if (v == QStringLiteral("трек полностью создан с использованием ии")) return Full;
  if (v == QStringLiteral("трек частично создан с использованием ии")) return Partial;
  if (v == QStringLiteral("возможно, трек создан с использованием ии")) return Possible;
  return Unknown;
}
inline Mark parse(const QByteArray &body) {
  if (body.isEmpty() || body.size() > maxBytes) return Failed;
  QJsonParseError error;
  const auto doc = QJsonDocument::fromJson(body, &error);
  if (error.error != QJsonParseError::NoError || !doc.isObject()) return Failed;
  const auto root = doc.object();
  if (root.contains(QStringLiteral("error"))) return Failed;
  const auto result = root.value(QStringLiteral("result"));
  if (!result.isObject()) return Failed;
  const auto credits = result.toObject().value(QStringLiteral("credits"));
  if (!credits.isArray() || credits.toArray().size() > 1024) return Failed;
  Mark mark = Unlabelled;
  for (const auto &row : credits.toArray()) {
    if (!row.isObject()) return Failed;
    const auto item = row.toObject();
    const auto title = item.value(QStringLiteral("title"));
    if (!title.isString()) return Failed;
    const auto name = title.toString().simplified().toCaseFolded();
    if (name != QStringLiteral("использование ии") && name != QStringLiteral("ai use")) continue;
    const auto value = item.value(QStringLiteral("value"));
    const auto candidate = value.isString() ? classify(value.toString()) : Unknown;
    if (mark != Unlabelled && mark != candidate) return Unknown;
    mark = candidate;
  }
  return mark;
}
inline QString description(int mark) {
  switch (mark) {
    case Full: return QStringLiteral("Яндекс: полностью создан с ИИ");
    case Partial: return QStringLiteral("Яндекс: частично создан с ИИ");
    case Possible: return QStringLiteral("Яндекс: возможно создан с ИИ");
    case Unknown: return QStringLiteral("Яндекс: неизвестная формулировка AI (без блокировки)");
    case Unlabelled: return QStringLiteral("Яндекс: метка отсутствует (не доказательство отсутствия ИИ)");
    default: return QStringLiteral("Яндекс: не удалось проверить маркировку");
  }
}
}
