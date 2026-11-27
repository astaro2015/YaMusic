#pragma once

#include <QByteArray>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

// Возвращает, относится ли артист к ИИ-сгенерированному контенту.
// Список (id артистов) качается из открытой базы Slopless и кэшируется
// в памяти на сутки.
class AiService : public QObject {
  Q_OBJECT

public:
  explicit AiService(QObject *parent = nullptr);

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

  QNetworkAccessManager *m_network = nullptr;
  QSet<QString> m_aiArtists;
  QSet<QString> m_manualArtists;
  QSet<QString> m_aiTracks;
  QSet<QString> m_manualTracks;
  QTimer m_refreshTimer;
  QString m_error;
  QString m_manualError;
  QString m_fingerprint;
  bool m_hasTrackList = false;
  bool m_loaded = false;
  bool m_loading = false;
  qint64 m_loadedAt = 0;
};