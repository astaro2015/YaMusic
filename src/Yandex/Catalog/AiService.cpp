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
  // Loading preferences must not rewrite them, especially on malformed input.
  const QSettings settings;
  const bool artistsOk = AiArtistList::parseManual(settings.value(QStringLiteral("content/manualAiArtists")).toString(), m_manualArtists);
  const bool tracksOk = AiArtistList::parseManual(settings.value(QStringLiteral("content/manualAiTracks")).toString(), m_manualTracks);
  if (!artistsOk || !tracksOk || settings.status() != QSettings::NoError)
    m_manualError = QStringLiteral("Не удалось прочитать ручной список AI; проверьте настройки");
  m_refreshTimer.setInterval(60 * 60 * 1000);
  connect(&m_refreshTimer, &QTimer::timeout, this, &AiService::refresh);
  m_refreshTimer.start();
}

QString AiService::status() const {
  QString value = m_loaded
      ? QStringLiteral("Slopless: %1 исполнителей; %2").arg(count()).arg(
          QDateTime::fromMSecsSinceEpoch(m_loadedAt).toString(QStringLiteral("dd.MM.yyyy HH:mm")))
      : QStringLiteral("Slopless: базы нет");
  if (m_loaded) value += m_hasTrackList
      ? QStringLiteral("; треков в JSON: %1").arg(m_aiTracks.size())
      : QStringLiteral("; отдельный список треков источником не передан");
  if (m_loaded && QDateTime::currentMSecsSinceEpoch() - m_loadedAt >= kCacheTtlMs) value += QStringLiteral("; база старше суток");
  if (m_loading) value += QStringLiteral("; обновление...");
  if (!m_error.isEmpty()) value += QStringLiteral("; ") + m_error;
  if (!m_manualError.isEmpty()) value += QStringLiteral("; ") + m_manualError;
  return value;
}

QString AiService::manualArtists() const {
  QStringList ids = m_manualArtists.values();
  ids.sort();
  return ids.join(QStringLiteral(", "));
}

void AiService::setManualArtists(const QString &ids) {
  QSet<QString> parsed;
  if (!AiArtistList::parseManual(ids, parsed)) {
    m_manualError = QStringLiteral("Некорректный список исполнителей AI (ID или лимит)");
    emit statusChanged();
    return;
  }
  saveManualList(std::move(parsed), true);
}

QString AiService::manualTracks() const {
  QStringList ids = m_manualTracks.values();
  ids.sort();
  return ids.join(QStringLiteral(", "));
}

void AiService::setManualTracks(const QString &ids) {
  QSet<QString> parsed;
  if (!AiArtistList::parseManual(ids, parsed)) {
    m_manualError = QStringLiteral("Некорректный список треков AI (ID или лимит)");
    emit statusChanged();
    return;
  }
  saveManualList(std::move(parsed), false);
}

bool AiService::saveManualList(QSet<QString> parsed, bool artist) {
  auto &entries = artist ? m_manualArtists : m_manualTracks;
  if (parsed.size() > AiArtistList::maxManualIds) {
    m_manualError = QStringLiteral("Лимит ручного списка AI: 20000 ID");
    emit statusChanged();
    return false;
  }
  if (parsed == entries && m_manualError.isEmpty()) return false;
  QStringList ids = parsed.values();
  ids.sort();
  QSettings settings;
  settings.setValue(artist ? QStringLiteral("content/manualAiArtists") : QStringLiteral("content/manualAiTracks"),
                    ids.join(QStringLiteral(", ")));
  settings.sync();
  if (settings.status() != QSettings::NoError) {
    m_manualError = QStringLiteral("Ошибка сохранения ручного списка AI; изменения не применены");
    emit statusChanged();
    return false;
  }
  const bool changed = parsed != entries;
  entries.swap(parsed);
  m_manualError.clear();
  if (changed) emit listChanged();
  emit statusChanged();
  return changed;
}

int AiService::trackMatch(const QString &id) const {
  return (m_aiTracks.contains(id.trimmed()) ? 1 : 0) |
         (m_manualTracks.contains(id.trimmed()) ? 2 : 0);
}

bool AiService::setManualEntry(const QString &id, bool artist, bool blocked) {
  if (!AiArtistList::validId(id)) return false;
  QSet<QString> entries = artist ? m_manualArtists : m_manualTracks;
  if (entries.contains(id) == blocked) return false;
  if (blocked) entries.insert(id); else entries.remove(id);
  return saveManualList(std::move(entries), artist);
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

    bool changed = false;
    if (!data || data->isEmpty() || !applyJson(*data, &changed)) {
      m_error = QStringLiteral("ошибка обновления; ") + (m_loaded ? QStringLiteral("используется сохранённая база") : QStringLiteral("фильтр ожидает базу"));
      emit statusChanged();
      return;
    }

    if (!saveToDisk(*data)) m_error = QStringLiteral("Новая база в памяти; ошибка записи на диск");
    const bool wasLoaded = m_loaded;
    m_loaded = true;
    m_loadedAt = QDateTime::currentMSecsSinceEpoch();
    if (!wasLoaded || changed) emit listChanged();
    emit statusChanged();
  };
  connect(reply, &QNetworkReply::finished, this, finish);
  if (reply->isFinished()) finish();
}

bool AiService::applyJson(const QByteArray &data, bool *changed) {
  QSet<QString> artists, tracks;
  bool hasTracks = false;
  if (!AiArtistList::parse(data, artists, &tracks, &hasTracks)) return false;
  if (changed) *changed = artists != m_aiArtists || tracks != m_aiTracks;
  m_aiArtists.swap(artists);
  m_aiTracks.swap(tracks);
  m_hasTrackList = hasTracks;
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