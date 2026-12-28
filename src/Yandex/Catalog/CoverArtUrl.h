#pragma once

#include <QString>
#include <QUrl>

namespace CoverArtUrl {
inline QUrl resolve(QString uri, const QString &size) {
  uri = uri.trimmed();
  if (uri.isEmpty()) return {};

  // Keep other percent escapes intact, including delimiters in query values.
  uri.replace(QStringLiteral("%25%25"), size);
  uri.replace(QStringLiteral("%%"), size);

  if (uri.startsWith(QStringLiteral("//"))) {
    uri.prepend(QStringLiteral("https:"));
  } else if (uri.startsWith(u'/')) {
    uri.prepend(QStringLiteral("https://avatars.mds.yandex.net"));
  } else if (!uri.contains(QStringLiteral("://"))) {
    const auto authority = uri.section(u'/', 0, 0);
    if (authority.contains(u'.') || authority.contains(u':') || authority == u"localhost") {
      uri.prepend(QStringLiteral("https://"));
    } else {
      uri.prepend(QStringLiteral("https://avatars.mds.yandex.net/"));
    }
  }

  const QUrl url(uri);
  if (!url.isValid() || url.host().isEmpty() ||
      (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http"))) return {};
  return url;
}
}
