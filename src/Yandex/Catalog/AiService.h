#pragma once

#include <QByteArray>
#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;

// Возвращает, относится ли артист к ИИ-сгенерированному контенту.
// Список (id артистов) качается из открытой базы Slopless и кэшируется
// в памяти на сутки.
class AiService : public QObject {
  Q_OBJECT

public:
  explicit AiService(QObject *parent = nullptr, QNetworkAccessManager *network = nullptr);

  // true, если артист есть в базе или в ручном списке.
  bool isAiArtist(const QString &artistId);

  // Обновление при запуске: поднимает дисковый кэш (даже просроченный),
  // чтобы данные были сразу, и всегда тянет свежий список из сети.
  void refresh();
  bool ready() const { return m_loaded; }
  int count() const { return int(m_aiArtists.size()); }
  QString status() const;
  int artistMatch(const QString &id) const;
  QString fingerprint() const { return m_fingerprint; }
  QString selfTest() const;
  QString manualArtists() const;
  void setManualArtists(const QString &ids);
  QString manualTracks() const;
  void setManualTracks(const QString &ids);
  int trackMatch(const QString &id) const;
  bool setManualEntry(const QString &id, bool artist, bool blocked);
  // Separate read-only, opt-in diagnostic. Never participates in artistMatch/trackMatch.
  bool topAutoEnabled() const { return m_topAutoEnabled; }
  void setTopAutoEnabled(bool enabled);
  bool topPrefetchEnabled() const { return m_topPrefetchEnabled; }
  void setTopPrefetchEnabled(bool enabled);
  QString topCacheStatus() const;
  void clearTopCache();
  QString topStatus(const QString &id,const QString &name) const;
  bool topMatched(const QString &id,const QString &name) const;
  bool topUnconfirmed(const QString &id,const QString &name) const;
  enum class TopCheck { Current, Prefetch, Manual };
  int topRetryDelayMs() const;
  // False keeps the artist at the current queue position until the lookup can advance.
  bool checkTopArtist(const QString &id, const QString &name, TopCheck check);
  Q_SIGNAL void statusChanged();

  // Список изменился (загрузился или обновился).
  Q_SIGNAL void listChanged();

private:
  void fetchFromNetwork();
  bool saveManualList(QSet<QString> parsed, bool artist);

  // Разбор списка id из JSON. true, если список непустой и применился.
  bool applyJson(const QByteArray &data, bool *changed = nullptr);
  // Дисковый кэш переживает перезапуск; TTL тот же, что у сетевого.
  bool loadFromDisk(bool allowStale);
  bool saveToDisk(const QByteArray &data) const;
  QString cacheFilePath() const;
  QString topCacheFilePath() const;
  void loadTopCache();
  void saveTopCache();
  void scheduleTopExpiry();

  QNetworkAccessManager *m_network = nullptr;
  QSet<QString> m_aiArtists;
  QSet<QString> m_manualArtists;
  QSet<QString> m_aiTracks;
  QSet<QString> m_manualTracks;
  struct TopResult {
    QString name;
    QString message;
    bool matched = false;
    qint64 checkedAt = 0;
    qint64 retryWindowMs = 0;
  };
  QHash<QString,TopResult> m_topResults;
  QElapsedTimer m_topLastRequest;
  QElapsedTimer m_topBackoff;
  qint64 m_topBackoffMs=0;
  QString m_topPendingId, m_topPendingName;
  bool m_topAutoEnabled=false;
  bool m_topPrefetchEnabled=false;
  QPointer<QNetworkReply> m_topReply;
  quint64 m_topEpoch=0;
  QTimer m_topExpiry;
  QString m_topCacheError;
  QTimer m_refreshTimer;
  QString m_error;
  QString m_manualError;
  QString m_fingerprint;
  bool m_hasTrackList = false;
  bool m_loaded = false;
  bool m_loading = false;
  qint64 m_loadedAt = 0;
};
