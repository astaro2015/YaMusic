#pragma once
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace DislikeConfirmation {
// This is an acknowledgement, not a readback of the server-side library.
// Unknown or contradictory results must not count as success.
inline bool accepted(const QByteArray &body) {
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(body, &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) return false;
  const auto root = document.object();
  if (root.contains(QStringLiteral("error"))) return false;
  const auto result = root.value(QStringLiteral("result"));
  if (result.isBool()) return result.toBool();
  if (result.isString()) return result.toString() == QStringLiteral("ok");
  if (!result.isObject()) return false;
  const auto obj = result.toObject();
  if (obj.contains(QStringLiteral("error"))) return false;
  if (obj.contains(QStringLiteral("success")) && obj.value(QStringLiteral("success")) != QJsonValue(true)) return false;
  const auto revision = obj.value(QStringLiteral("revision"));
  return revision.isDouble() && revision.toInteger(-1) >= 0;
}
}
