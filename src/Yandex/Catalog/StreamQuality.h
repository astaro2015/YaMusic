#pragma once
#include <QString>
#include <QList>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>
#include <QUrlQuery>
#include <QMessageAuthenticationCode>
#include <QCryptographicHash>

namespace StreamQuality {
inline QString normalize(const QString &q) {
  const auto v = q.trimmed().toLower();
  return v == "low" || v == "normal" || v == "lossless" ? v : QStringLiteral("high");
}
inline bool isLosslessCodec(const QString &codec) {
  const auto c = codec.trimmed().toLower();
  return c == "flac" || c == "flac-mp4";
}
inline QString apiQuality(const QString &q) {
  const auto v = normalize(q);
  if (v == "low") return QStringLiteral("lq");
  if (v == "normal") return QStringLiteral("nq");
  if (v == "lossless") return v;
  return QStringLiteral("hq");
}
inline QUrl fileInfoUrl(const QString &id, const QString &quality, qint64 ts,
                        const QByteArray &key, bool compatibleCodecs = false) {
  const auto q = apiQuality(quality);
  const QString codecs = q == "lossless"
      ? (compatibleCodecs ? QStringLiteral("flac,flac-mp4,aac,he-aac,mp3") : QStringLiteral("flac,flac-mp4"))
      : QStringLiteral("mp3");
  QString signCodecs = codecs; signCodecs.remove(',');
  const auto trackId = id.section(':', 0, 0).trimmed();
  const QByteArray message = QByteArray::number(ts) + trackId.toUtf8() + q.toUtf8()
      + signCodecs.toUtf8() + QByteArray("raw");
  const auto sign = QMessageAuthenticationCode::hash(message, key, QCryptographicHash::Sha256)
      .toBase64(QByteArray::OmitTrailingEquals);
  QUrl url(QStringLiteral("https://api.music.yandex.net/get-file-info"));
  // Encode the signed values once, including literal '+' and '/' in base64.
  const QByteArray query = "ts=" + QByteArray::number(ts)
      + "&trackId=" + QUrl::toPercentEncoding(trackId)
      + "&quality=" + QUrl::toPercentEncoding(q)
      + "&codecs=" + QUrl::toPercentEncoding(codecs)
      + "&transports=raw&sign=" + QUrl::toPercentEncoding(QString::fromLatin1(sign));
  url.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
  return url;
}
struct Result { QString url; QString codec; int bitrate = 0; };
inline QJsonObject downloadInfo(const QJsonObject &root) {
  const auto payload = root.value("result").isObject() ? root.value("result").toObject() : root;
  return payload.value("downloadInfo").toObject();
}
inline Result parseRaw(const QJsonObject &root, const QString &quality) {
  const auto info = downloadInfo(root);
  const auto codec = info.value("codec").toString().toLower();
  if (info.value("transport").toString() != "raw" || !info.value("key").toString().isEmpty()) return {};
  if (normalize(quality) == "lossless" ? !isLosslessCodec(codec) : codec != "mp3") return {};
  auto urls = info.value("urls").toArray();
  urls.prepend(info.value("url"));
  for (const auto &v : urls) {
    QUrl url(v.toString());
    if (url.isValid() && url.scheme() == "https" && !url.host().isEmpty() && url.userInfo().isEmpty())
      return {url.toString(QUrl::FullyEncoded), codec, qMax(0, info.value("bitrate").toInt())};
  }
  return {};
}
// A fallback is valid only for a normal, unencrypted, HTTPS MP3 response.
// A second lossless attempt must be completed before using it. Never downgrade
// on authorization, network, JSON or server errors.
inline Result mp3FallbackCandidate(const QJsonObject &root, bool allowed,
                                   int http, int networkError, bool validJson) {
  if (!allowed || http != 200 || networkError != 0 || !validJson) return {};
  return parseRaw(root, QStringLiteral("high"));
}
// Prefer FLAC only for Lossless. For lossy modes prefer MP3 nearest the requested target,
// keeping at/below target before selecting the smallest available overshoot.
template<typename T> T select(const QList<T> &streams, const QString &quality, const QString &preferred = {}) {
  const auto q = normalize(quality);
  const int target = q == "low" ? 64 : q == "normal" ? 192 : 320;
  T best;
  auto rank = [&](const T &s) {
    const auto codec = s.codec.toLower();
    if (!preferred.isEmpty() && codec == preferred) return 3;
    if (preferred.isEmpty() && q == "lossless" && isLosslessCodec(codec)) return 3;
    if (codec == "mp3") return 2;
    return isLosslessCodec(codec) ? 0 : 1;
  };
  auto score = [&](const T &s) { const int b = qMax(0, s.bitrateInKbps);
    if (isLosslessCodec(s.codec) && q == "lossless") return b;
    return b <= target ? b : -b;
  };
  for (const auto &s : streams) {
    if (s.preview || s.codec.isEmpty() || s.downloadInfoUrl.isEmpty()) continue;
    if (q == "lossless" && preferred.isEmpty() && !isLosslessCodec(s.codec)) continue;
    if (best.downloadInfoUrl.isEmpty() || rank(s) > rank(best) ||
        (rank(s) == rank(best) && (score(s) > score(best) ||
          (score(s) == score(best) && s.direct && !best.direct)))) best = s;
  }
  return best;
}
}
