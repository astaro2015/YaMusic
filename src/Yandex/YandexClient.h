#pragma once

#include "../Models/Account.h"
#include "../Models/Track.h"
#include "Catalog/SearchResult.h"

#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrlQuery>

class YandexClient : public QObject {
  Q_OBJECT

public:
  explicit YandexClient(QObject *parent = nullptr);

  void setToken(const QString &token);
  bool hasToken() const;

  virtual QNetworkReply *get(const QString &path);
  // Read-only metadata request. No redirect or arbitrary destination.
  virtual QNetworkReply *getAiLabelProbe(const QString &trackId);
  virtual QNetworkReply *getAiCredits(const QString &trackId);
  virtual QNetworkReply *post(const QString &path, const QJsonObject &body);
  virtual QNetworkReply *postForm(const QString &path, const QUrlQuery &body);
  QNetworkReply *rawPost(const QNetworkRequest &request,
                         const QByteArray &data);

  QNetworkRequest createRequest(const QString &path) const;

  void getAccountStatus();
  void cancelAccountStatus();
  void search(const QString &query, int page = 0);
  void searchSuggest(const QString &part);
  void cancelSearch();
  void cancelSuggestions();
  void getTracks(const QStringList &trackIds);

  // Отправляет факт прослушивания трека на сервер
  // (POST /play-audio). Сервер сам добавляет трек
  // в «Недавно прослушаны» и учитывает в рекомендациях.
  //
  // Параметры:
  // track-id, album-id, uid, from, from-cache,
  // play-id, timestamp, client-now,
  // track-length-seconds, total-played-seconds,
  // end-position-seconds.
  void reportPlayback(const QString &trackId,
                      const QString &albumId,
                      const QString &uid,
                      int trackLengthSeconds,
                      int playedSeconds,
                      int endPositionSeconds);

signals:
  void requestError(const QString &message);
  void accountReceived(const Account &account);
  void accountRequestFailed(const QString &message, bool unauthorized);
  void searchReceived(const SearchResults &results);
  void searchSuggestionsReceived(const QStringList &suggestions, const QString &best);
  void tracksReceived(const QList<Track> &tracks);

  // true — сервер принял факт прослушивания.
  void playbackReported(bool ok);

private:
  QNetworkAccessManager m_networkManager;
  QString m_token;
  QPointer<QNetworkReply> m_accountReply;
  QPointer<QNetworkReply> m_searchReply;
  QPointer<QNetworkReply> m_suggestReply;
  QPointer<QNetworkReply> m_tracksReply;
};