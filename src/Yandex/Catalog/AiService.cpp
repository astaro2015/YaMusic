#include "../BoundedReply.h"
#include "AiService.h"
#include "AiArtistList.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QRegularExpression>
#include <QStringList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <memory>
#include <utility>

namespace {
const char *kAiListUrl =
    "https://raw.githubusercontent.com/alexeyfv/slopless/main/data/yandex_music.json";
constexpr qint64 kCacheTtlMs = 24 * 60 * 60 * 1000;  // сутки
} // namespace

AiService::AiService(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)) {
  setManualArtists(QSettings().value(QStringLiteral("content/manualAiArtists")).toString());
  m_refreshTimer.setInterval(60 * 60 * 1000);
  connect(&m_refreshTimer, &QTimer::timeout, this, &AiService::refresh);
  m_refreshTimer.start();
}

QString AiService::status() const {
  QString value = m_loaded
      ? QStringLiteral("Slopless: %1 исполнителей; %2").arg(count()).arg(
          QDateTime::fromMSecsSinceEpoch(m_loadedAt).toString(QStringLiteral("dd.MM.yyyy HH:mm")))
      : QStringLiteral("Slopless: базы нет");
  if (m_loaded && QDateTime::currentMSecsSinceEpoch() - m_loadedAt >= kCacheTtlMs) value += QStringLiteral("; база старше суток");
  if (m_loading) value += QStringLiteral("; обновление...");
  if (!m_error.isEmpty()) value += QStringLiteral("; ") + m_error;
  return value;
}

QString AiService::manualArtists() const {
  QStringList ids = m_manualArtists.values();
  ids.sort();
  return ids.join(QStringLiteral(", "));
}

void AiService::setManualArtists(const QString &ids) {
  QSet<QString> parsed;
  for (const QString &id : ids.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
    if (!QRegularExpression(QStringLiteral("^[1-9][0-9]*$")).match(id).hasMatch()) {
      m_error = QStringLiteral("Неверный ID исполнителя: ") + id;
      emit statusChanged();
      return;
    }
    parsed.insert(id);
  }
  if (parsed == m_manualArtists) return;
  m_manualArtists = parsed;
  m_error.clear();
  QSettings().setValue(QStringLiteral("content/manualAiArtists"), manualArtists());
  emit listChanged();
}

bool AiService::isAiArtist(const QString &artistId) {
  const QString id = artistId.trimmed();
  if (id.isEmpty()) {
    return false;
  }

  return artistMatch(id) != 0;
}

int AiService::artistMatch(const QString &id) const {
  return (m_aiArtists.contains(id.trimmed()) ? 1 : 0) |
         (m_manualArtists.contains(id.trimmed()) ? 2 : 0);
}

QString AiService::selfTest() const {
  QSet<QString> sample;
  const bool valid = AiArtistList::parse(R"({"artists":["123",456]})", sample);
  const bool preserved = !AiArtistList::parse(R"({"artists":[]})", sample);
  return valid && preserved && sample.size() == 2 && sample.contains("123") && sample.contains("456") && !sample.contains("789")
      ? QStringLiteral("PASS: разбор, совпадение ID, отсутствие ID, сохранение базы при ошибке. Без сети и дизлайков.")
      : QStringLiteral("FAIL: проверка обработки списка ID");
}

void AiService::refresh() {
  // Поднимаем то, что есть на диске, даже просроченное: бейджи должны
  // работать сразу и без сети.
  if (!m_loaded && loadFromDisk(/*allowStale=*/true)) {
    emit listChanged();
  }

  // И всегда тянем свежий список при запуске.
  fetchFromNetwork();
}

void AiService::fetchFromNetwork() {
  if (m_loading) {
    return;
  }

  m_loading = true;
  m_error.clear();
  emit statusChanged();
  QNetworkRequest request{QUrl(QString::fromLatin1(kAiListUrl))};
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
  request.setTransferTimeout(15000);
  // One whole response, with a reservation retained until reply destruction.
  QNetworkReply *reply = boundedReply(m_network->get(request), AiArtistList::maxBytes, 60000);
  const auto finish = [this, reply]() {
    const auto data = boundedSuccessfulBody(reply);
    reply->deleteLater();
    m_loading = false;

    if (!data || data->isEmpty() || !applyJson(*data)) {
      m_error = QStringLiteral("ошибка обновления; ") + (m_loaded ? QStringLiteral("используется сохранённая база") : QStringLiteral("фильтр ожидает базу"));
      emit statusChanged();
      return;
    }

    if (!saveToDisk(*data)) m_error = QStringLiteral("Новая база в памяти; ошибка записи на диск");
    m_loaded = true;
    m_loadedAt = QDateTime::currentMSecsSinceEpoch();
    emit listChanged();
    emit statusChanged();
  };
  connect(reply, &QNetworkReply::finished, this, finish);
  if (reply->isFinished()) finish();
}

bool AiService::applyJson(const QByteArray &data) {
  if (!AiArtistList::parse(data, m_aiArtists)) return false;
  m_fingerprint = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
  return true;
}

QString AiService::cacheFilePath() const {
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  return dir + QStringLiteral("/ai_artists.json");
}

bool AiService::loadFromDisk(bool allowStale) {
  const QString path = cacheFilePath();
  QFileInfo info(path);
  if (!info.exists()) {
    return false;
  }

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!allowStale &&
      (now - info.lastModified().toMSecsSinceEpoch()) >= kCacheTtlMs) {
    return false;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return false;
  }
  if (file.size() > AiArtistList::maxBytes) return false;
  const QByteArray data = file.read(AiArtistList::maxBytes + 1);
  file.close();

  if (!applyJson(data)) {
    return false;
  }

  m_loaded = true;
  m_loadedAt = info.lastModified().toMSecsSinceEpoch();
  return true;
}

bool AiService::saveToDisk(const QByteArray &data) const {
  const QString path = cacheFilePath();
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return false;
  if (file.write(data) == data.size()) return file.commit();
  file.cancelWriting();
  return false;
}