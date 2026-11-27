#pragma once
#include "../Parsers.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QHash>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace PodcastCatalogParser {
inline QString canonicalId(const QJsonValue &value) {
  const QString raw = value.isString() ? value.toString() :
                      value.isDouble() ? QString::number(value.toInteger()) : QString();
  bool ok = false;
  const qint64 number = raw.toLongLong(&ok);
  return ok && number > 0 && raw == QString::number(number) ? raw : QString();
}
inline QStringList ids(const QJsonArray &values) {
  QStringList out; QSet<QString> seen;
  for (const auto &v : values) {
    const auto id = canonicalId(v);
    if (!id.isEmpty() && !seen.contains(id)) { seen.insert(id); out.append(id); }
  }
  return out;
}
inline QVariantMap card(const QJsonObject &obj) {
  const auto id = canonicalId(obj.value("id"));
  const auto title = obj.value("title").toString().trimmed();
  if (id.isEmpty() || title.isEmpty() || obj.value("type").toString() == "audiobook" ||
      obj.value("metaType").toString() == "audiobook") return {};
  return {{"id", id}, {"title", title}, {"description", obj.value("description").toString()},
          {"coverUri", parseCoverUri(obj)}, {"trackCount", qMax(0, obj.value("trackCount").toInt())}};
}
inline QVariantList cards(const QJsonArray &values, const QStringList &requested = {}) {
  QVariantList out; QHash<QString, QVariantMap> byId;
  for (const auto &v : values) {
    const auto item = card(v.toObject());
    const auto id = item.value("id").toString();
    if (id.isEmpty() || byId.contains(id)) continue;
    if (!requested.isEmpty() && !requested.contains(id)) continue;
    byId.insert(id, item);
    if (requested.isEmpty()) out.append(item);
  }
  for (const auto &id : requested) if (byId.contains(id)) out.append(byId.value(id));
  return out;
}
inline bool hasNext(int page, int perPage, int total, int received, int added) {
  // Stop on empty or duplicate-only pages, even if server totals are stale.
  return page >= 0 && page < 999 && received > 0 && added > 0 &&
      (perPage > 0 && total >= 0 ? (qint64(page) + 1) * perPage < total : received > 0);
}
}
