#pragma once

#include "../../Models/Station.h"
#include "../../Models/Track.h"
#include <QList>
#include <QHash>
#include <QPointer>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QStringList>

class YandexAuth;
class YandexClient;

class StationService : public QObject {
  Q_OBJECT

public:
  explicit StationService(YandexAuth *auth, QObject *parent = nullptr);

  void loadStations();

  void loadStationTracks(const QString &stationType, const QString &stationId,
                         const QString &queueTrackId = {});

  void loadMoreStationTracks(const QString &stationType, const QString &stationId,
                             const QString &queueTrackId);

  // Сессионный ротор: POST /rotor/session/new и /rotor/session/<id>/tracks.
  void startStationSession(const QString &stationType, const QString &stationTag);

  // «Волна по треку»: та же сессия ротора, но с сидом track:<trackId>
  // и без настроек персональной волны (settings2).
  void startTrackWaveSession(const QString &trackId);
  void cancelSession();
  void cancelContinuation();

  // queueTokens — накопленная очередь вида "<trackId>:<albumId>" всех сыгранных
  // треков. Ротор не возвращает их повторно, если передать очередь целиком.
  void loadMoreStationSession(const QStringList &queueTokens);

  // Событие ротора для активной сессии: trackStarted / trackFinished / skip /
  // like / unlike (POST /rotor/session/<id>/feedback).
  void sendStationFeedback(const QString &type, const QString &trackId,
                           qint64 totalPlayedSeconds = 0);

  void sendFeedback(const QString &stationType, const QString &stationId, const QString &event,
                    const QString &trackId, const QString &batchId, qint64 totalPlayedSeconds = 0);

signals:
  void stationListFailed(const QString &message);
  void stationsReceived(const QList<Station> &stations);
  void stationTracksReceived(const QList<Track> &tracks, const QString &batchId);
  void sessionStarted(const QString &sessionId, const QString &batchId,
                      const QList<Track> &tracks);
  void moreSessionTracksReceived(const QString &batchId, const QList<Track> &tracks);
  void feedbackSent(const QString &event);
  void feedbackFailed(const QString &message);
  void errorOccurred(const QString &message);

private:
  void startSession(const QString &seed, bool withSettings);
  void rememberBatch(const QString &batchId, const QList<Track> &tracks);
  QPointer<QNetworkReply> m_sessionReply;
  QPointer<QNetworkReply> m_moreReply;
  QPointer<QNetworkReply> m_listReply;
  QHash<QString, QString> m_trackBatches;
  QStringList m_batchOrder;

  Track parseTrack(const QJsonObject &object) const;

  static QList<Track> parseSessionSequence(const QJsonArray &sequence,
                                           const StationService *self);

  YandexAuth *m_auth = nullptr;
protected:
  YandexClient *m_yandexClient = nullptr;
private:
  bool m_loading = false;
  QString m_sessionId;

};