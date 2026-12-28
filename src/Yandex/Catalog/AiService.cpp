#include "../BoundedReply.h"
#include "AiService.h"
#include "AiArtistList.h"
#include "AiTopPage.h"
#include "AiTopCache.h"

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
constexpr qint64 kTopMissTtlMs = 60000;
constexpr int kTopRequestSpacingMs = 5000;

bool transientTopFailure(QNetworkReply *reply, int http) {
  if (reply->property("topRedirectRejected").toBool()) return false;
  if (http == 408 || http == 429 || http == 500 || http == 502 || http == 503 || http == 504) return true;
  if (http && http != 200) return false;
  switch (reply->error()) {
  case QNetworkReply::ConnectionRefusedError:
  case QNetworkReply::RemoteHostClosedError:
  case QNetworkReply::HostNotFoundError:
  case QNetworkReply::TimeoutError:
  case QNetworkReply::OperationCanceledError:
  case QNetworkReply::TemporaryNetworkFailureError:
  case QNetworkReply::NetworkSessionFailedError:
    return true;
  default:
    return false;
  }
}
} // namespace

AiService::AiService(QObject *parent, QNetworkAccessManager *network)
    : QObject(parent), m_network(network ? network : new QNetworkAccessManager(this)) {
  // Loading preferences must not rewrite them, especially on malformed input.
  const QSettings settings;
  m_topAutoEnabled=settings.value("content/aiTopAuto",false).toBool();
  m_topPrefetchEnabled=settings.value("content/aiTopPrefetch",false).toBool();
  m_topExpiry.setSingleShot(true);
  connect(&m_topExpiry,&QTimer::timeout,this,[this]{scheduleTopExpiry();emit statusChanged();});
  loadTopCache();
  scheduleTopExpiry();
  const bool artistsOk = AiArtistList::parseManual(settings.value(QStringLiteral("content/manualAiArtists")).toString(), m_manualArtists);
  const bool tracksOk = AiArtistList::parseManual(settings.value(QStringLiteral("content/manualAiTracks")).toString(), m_manualTracks);
  if (!artistsOk || !tracksOk || settings.status() != QSettings::NoError)
    m_manualError = QStringLiteral("Не удалось прочитать ручной список AI; проверьте настройки");
  m_refreshTimer.setInterval(60 * 60 * 1000);
  connect(&m_refreshTimer, &QTimer::timeout, this, &AiService::refresh);
  m_refreshTimer.start();
}

void AiService::setTopAutoEnabled(bool enabled) {
  if(m_topAutoEnabled==enabled)return;
  m_topAutoEnabled=enabled;QSettings().setValue("content/aiTopAuto",enabled);emit statusChanged();
}
void AiService::setTopPrefetchEnabled(bool enabled) {
  if(m_topPrefetchEnabled==enabled)return;
  m_topPrefetchEnabled=enabled;QSettings().setValue("content/aiTopPrefetch",enabled);emit statusChanged();
}
QString AiService::topCacheFilePath() const {
  const auto dir=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  return dir.isEmpty()?QString():dir+QStringLiteral("/ai_top_matches_v1.json");
}
void AiService::loadTopCache(){
  const auto path=topCacheFilePath();
  if(path.isEmpty()||!QFile::exists(path))return;
  AiTopCache::Entries entries;
  if(!AiTopCache::load(path,QDateTime::currentMSecsSinceEpoch(),entries)){
    m_topCacheError=QStringLiteral("ошибка чтения кэша; записи не применены");return;
  }
  for(auto it=entries.cbegin();it!=entries.cend();++it)
    m_topResults.insert(it.key(),TopResult{it->name,QStringLiteral("совпадение карточки из сохранённого кэша; не доказательство ИИ трека"),true,it->checkedAt});
}
void AiService::saveTopCache(){
  AiTopCache::Entries entries;
  const auto now=QDateTime::currentMSecsSinceEpoch();
  for(auto it=m_topResults.cbegin();it!=m_topResults.cend();++it)
    if(it->matched&&AiTopCache::fresh(it->checkedAt,now))entries.insert(it.key(),{it->name,it->checkedAt});
  m_topCacheError=AiTopCache::save(topCacheFilePath(),entries,now)?QString():QStringLiteral("не удалось записать кэш");
}
void AiService::scheduleTopExpiry(){
  m_topExpiry.stop();
  const auto now=QDateTime::currentMSecsSinceEpoch();
  qint64 delay=AiTopCache::ttlMs;
  bool found=false;
  for(auto it=m_topResults.cbegin();it!=m_topResults.cend();++it){
    const qint64 ttl = it->matched ? AiTopCache::ttlMs : qMax(kTopMissTtlMs, it->retryWindowMs);
    if(it->checkedAt>0&&now>=it->checkedAt&&now-it->checkedAt<ttl){
      found=true;delay=qMin(delay,ttl-(now-it->checkedAt));
    }
  }
  if(found)m_topExpiry.start(int(qMax<qint64>(1,delay)));
}
QString AiService::topCacheStatus() const {
  const auto now=QDateTime::currentMSecsSinceEpoch();
  int count=0;
  for(auto it=m_topResults.cbegin();it!=m_topResults.cend();++it)
    if(it->matched&&AiTopCache::fresh(it->checkedAt,now))++count;
  auto text=QStringLiteral("Кэш iimuzyka.top: %1 подтверждённых совпадений, срок 24 ч").arg(count);
  if(!m_topCacheError.isEmpty())text+=QStringLiteral("; ")+m_topCacheError;
  return text;
}
void AiService::clearTopCache(){
  ++m_topEpoch;
  // Invalidate before abort: finished may be delivered synchronously.
  const auto reply=m_topReply;m_topReply.clear();m_topPendingId.clear();m_topPendingName.clear();
  if(reply)reply->abort();
  m_topResults.clear();m_topExpiry.stop();
  const auto path=topCacheFilePath();
  m_topCacheError=(!path.isEmpty()&&(!QFile::exists(path)||QFile::remove(path)))?QString():QStringLiteral("не удалось удалить дисковый кэш");
  emit statusChanged();
}
bool AiService::topMatched(const QString &id,const QString &name) const {
  const auto it=m_topResults.constFind(id);
  return it!=m_topResults.cend() && it->name==name && it->matched &&
      AiTopCache::fresh(it->checkedAt,QDateTime::currentMSecsSinceEpoch());
}
bool AiService::topUnconfirmed(const QString &id,const QString &name) const {
  const auto it=m_topResults.constFind(id);
  return it!=m_topResults.cend() && it->name==name && !topMatched(id,name);
}
QString AiService::topStatus(const QString &id,const QString &name) const {
  if(!AiArtistList::validId(id)||name.trimmed().isEmpty())return QStringLiteral("iimuzyka.top: нет ID исполнителя онлайн-трека");
  if(id==m_topPendingId&&name==m_topPendingName)return QStringLiteral("iimuzyka.top: проверка карточки ID %1…").arg(id);
  const auto it=m_topResults.constFind(id);
  if(it==m_topResults.cend()||it->name!=name)return QStringLiteral("iimuzyka.top: исполнитель ещё не проверен");
  const auto age=QDateTime::currentMSecsSinceEpoch()-it->checkedAt;
  const qint64 ttl = it->matched ? AiTopCache::ttlMs : qMax(kTopMissTtlMs, it->retryWindowMs);
  if(age<0||age>=ttl)return QStringLiteral("iimuzyka.top: результат устарел — ")+it->message;
  return QStringLiteral("iimuzyka.top: ID %1 — %2").arg(id,it->message);
}
int AiService::topRetryDelayMs() const {
  const qint64 backoff=m_topBackoff.isValid()?m_topBackoffMs-m_topBackoff.elapsed():0;
  return int(qMax<qint64>(kTopRequestSpacingMs, backoff));
}
bool AiService::checkTopArtist(const QString &id, const QString &name, TopCheck check) {
  const bool manual = check == TopCheck::Manual;
  if(!AiArtistList::validId(id)||!AiTopCache::validName(name)||(!manual&&!m_topAutoEnabled))return true;
  const auto previous=m_topResults.constFind(id);
  bool retry = false;
  if(!manual&&previous!=m_topResults.cend()&&previous->name==name){
    const auto age=QDateTime::currentMSecsSinceEpoch()-previous->checkedAt;
    retry = check == TopCheck::Current && age >= 0 && age < previous->retryWindowMs;
    const qint64 ttl = previous->matched ? AiTopCache::ttlMs : qMax(kTopMissTtlMs, previous->retryWindowMs);
    if (!retry && age >= 0 && age < ttl) return true;
  }
  if(!m_topPendingId.isEmpty())return false; // one request, never queue an unbounded history
  if(m_topBackoff.isValid()&&m_topBackoff.elapsed()<m_topBackoffMs)return false;
  if(m_topLastRequest.isValid()&&m_topLastRequest.elapsed()<kTopRequestSpacingMs)return false;
  const QUrl url(QStringLiteral("https://iimuzyka.top/")+id);
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::UserVerifiedRedirectPolicy);
  request.setMaximumRedirectsAllowed(3);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
  request.setRawHeader("Accept","text/html, application/xhtml+xml");
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("YaMusic (artist directory lookup)"));
  request.setTransferTimeout(10000);
  m_topPendingId=id;m_topPendingName=name;m_topLastRequest.start();
  QNetworkReply *reply=boundedReply(m_network->get(request),AiTopPage::maxBytes,12000);
  m_topReply=reply; const auto epoch=m_topEpoch;
  connect(reply,&QNetworkReply::redirected,this,[reply,id](const QUrl &target){
    const auto destination=reply->url().resolved(target);
    const auto kind=AiTopPage::redirectTarget(destination,id);
    if(kind==AiTopPage::Redirect::Artist) reply->redirectAllowed();
    else {
      reply->setProperty("topRedirectHome",kind==AiTopPage::Redirect::Home);
      reply->setProperty("topRedirectRejected",true);
      reply->abort();
    }
  });
  const auto finish=[this, reply, id, name, epoch, retry](){
    if(epoch!=m_topEpoch||m_topReply.data()!=reply){reply->deleteLater();return;}
    const int http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto body=boundedSuccessfulBody(reply);
    // Both the retry and later artists must respect the site's Retry-After.
    if(http==429||http==503){
      const auto seconds=AiTopCache::retryAfterSeconds(reply->rawHeader("Retry-After"),QDateTime::currentDateTimeUtc());
      m_topBackoffMs=seconds*1000;m_topBackoff.start();
    }
    bool matched=false;
    QString message;
    if(reply->property("topRedirectHome").toBool())
      message=QStringLiteral("карточка по этому ID не получена: сайт отправил на главную; AI-статус неизвестен");
    else if(reply->property("topRedirectRejected").toBool() || (http>=300&&http<400))
      message=QStringLiteral("проверка недоступна: перенаправление не ведёт на карточку этого исполнителя (HTTP %1)").arg(http);
    else if(boundedReplyRejected(reply))message=QStringLiteral("проверка недоступна: превышен лимит ответа или времени");
    else if(http==404||http==410)message=QStringLiteral("карточка не найдена (HTTP %1); AI-статус неизвестен").arg(http);
    else if(http==403 && reply->rawHeader("cf-mitigated").toLower()=="challenge")
      message=QStringLiteral("проверка недоступна: сайт требует проверку Cloudflare (HTTP 403)");
    else if(http==429||http==503)message=QStringLiteral("проверка недоступна: HTTP %1; пауза запросов %2 с").arg(http).arg(m_topBackoffMs/1000);
    else if(http!=0&&http!=200)message=QStringLiteral("проверка недоступна: сервер вернул HTTP %1").arg(http);
    else if(reply->error()!=QNetworkReply::NoError)message=QStringLiteral("сетевая ошибка Qt %1 (HTTP %2)").arg(int(reply->error())).arg(http);
    else if(AiTopPage::redirectTarget(reply->url(),id)!=AiTopPage::Redirect::Artist)
      message=QStringLiteral("адрес ответа не совпал с запрошенным ID");
    else if(!body)message=QStringLiteral("нет полного успешного HTTP-ответа");
    else {
      const auto result=AiTopPage::inspect(*body,name);
      matched=result==AiTopPage::Result::Matched;
      message=AiTopPage::description(result)+QStringLiteral(" (HTTP 200, %1 байт)").arg(body->size());
    }
    if(!matched)message.prepend(QStringLiteral("совпадение не подтверждено: "));
    const auto retryWindow = !matched && !retry && !boundedReplyRejected(reply) &&
                             transientTopFailure(reply, http)
                                 ? kTopMissTtlMs + topRetryDelayMs() : 0;
    reply->deleteLater();m_topReply.clear();m_topPendingId.clear();m_topPendingName.clear();
    bool persist=matched||m_topResults.value(id).matched;
    if(m_topResults.size()>=1024&&!m_topResults.contains(id)){
      auto oldest=m_topResults.begin();
      for(auto it=m_topResults.begin();it!=m_topResults.end();++it)if(it->checkedAt<oldest->checkedAt)oldest=it;
      persist=persist||oldest->matched;
      m_topResults.erase(oldest);
    }
    m_topResults.insert(id, TopResult{name, message, matched, QDateTime::currentMSecsSinceEpoch(), retryWindow});
    if(persist)saveTopCache();
    scheduleTopExpiry();
    emit statusChanged();
  };
  connect(reply,&QNetworkReply::finished,this,finish);
  if(reply->isFinished())finish();else emit statusChanged();
  // A background preload or manual request is dispatched once. Automatic checks
  // wait for the outcome of the current artist before advancing to the next one.
  return check != TopCheck::Current;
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
      m_error = QStringLiteral("ошибка обновления; ") +
                (m_loaded ? QStringLiteral("используется сохранённая база")
                          : QStringLiteral("сверка по Slopless недоступна"));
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
