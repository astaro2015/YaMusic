#pragma once

#include "../../Models/Track.h"
#include "StreamQuality.h"
#include "../YandexServiceBase.h"
#include <QList>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QString>
#include <functional>

class YandexClient;

struct TrackStreamInfo {
  QString codec;
  QString downloadInfoUrl;
  bool gain = false;
  bool preview = false;
  bool direct = false;
  int bitrateInKbps = 0;
};

class TrackService : public YandexServiceBase {
  Q_OBJECT

public:
  explicit TrackService(YandexAuth *auth, QObject *parent = nullptr);

  // Every consumer supplies its own request ID; late replies cannot replace a newer stream.
  void loadStreamInfo(const QString &trackId, const QString &quality,
                      const QString &requestId, bool allowMp3Fallback = false);

  // Metadata for a queued download; request IDs isolate concurrent consumers.
  void loadDownloadMetadata(const QString &trackId, const QString &requestId);

  // Загружает текст трека. Порядок источников:
  //  1) подписанный запрос /tracks/{id}/lyrics?format=LRC (Яндекс);
  //  2) точный запрос LRCLIB /api/get, при промахе — /api/search со скорингом;
  //  3) Genius (только plain text, без таймингов).
  // Результат отдаётся сигналом supplementReceived (с таймингами в lines).
  void loadSyncLyrics(const QString &trackId, const QString &title,
                      const QString &artist, qint64 durationMs = 0);

  void loadSimilarTracks(const QString &trackId);
  void cancelSimilarTracks();
  // Diagnostic metadata only; independent from playback and download requests.
  void loadAiLabelProbe(const QString &trackId);
  void cancelAiLabelProbe();
  void loadAiCredits(const QString &trackId);
  void cancelAiCredits();

  // Отправляет факт прослушивания трека на сервер
  // (POST /play-audio), чтобы трек попал в «Недавно
  // прослушаны» и рекомендации.
  void reportPlayback(const QString &trackId, const QString &albumId, const QString &uid,
                      int trackLengthSeconds, int playedSeconds, int endPositionSeconds);

signals:
  void downloadMetadataReceived(const QString &requestId, const Track &track);
  void streamInfoReceived(const QList<TrackStreamInfo> &streams);

  void streamResolved(const QString &requestId, const QString &trackId,
                      const QString &url, const QString &codec, int bitrateKbps);
  void streamFailed(const QString &requestId, const QString &message);

  void supplementReceived(const TrackSupplementary &supplement);

  void similarTracksReceived(const QString &trackId, const QList<Track> &tracks);
  void aiCreditsFinished(const QString &trackId, int mark);
  void aiLabelProbeFinished(const QString &trackId, bool valid, const QString &summary);

  void errorOccurred(const QString &message);

  // true — сервер принял факт прослушивания.
  void playbackReported(bool ok);

private:
  void requestRawStream(const QString &id, const QString &q, const QString &requestId,
      bool compatibleCodecs,
      const std::function<void(const QString &, const QString &, int)> &done,
      const std::function<void(const QString &)> &fail,
      const std::function<void()> &fallback, bool allowMp3Fallback,
      StreamQuality::Result priorMp3 = {}, bool explicitMp3 = false);

  void resolveStream(
      const QString &trackId,
      const TrackStreamInfo &stream,
      const std::function<void(const QString &url)> &onResolved,
      const std::function<void(const QString &)> &onError);

  // Общая логика запроса /download-info: выбирает лучший
  // стрим по выбранному кодеку/битрейту и резолвит подписанный
  // URL. onResolved(url, codec, bitrateKbps); preferredCodec —
  // если непустой, берётся именно он.
  void requestDownloadInfo(
      const QString &trackId,
      const QString &preferredCodec,
      const std::function<void(const QString &url, const QString &codec, int bitrateKbps)>
          &onResolved,
      const std::function<void(const QString &)> &onError,
      const QString &quality = QStringLiteral("high"));

  void parseLrc(const QString &lrcText, TrackSupplementary &out) const;

  // Подписанный запрос /tracks/{id}/lyrics?format=LRC (Яндекс).
  void requestYandexLrc(const QString &trackId,
                        const std::function<void(const QString &lrcText)> &onOk,
                        const std::function<void()> &onFail);

  // Поиск и получение LRC из LRCLIB (публичная база) по названию/исполнителю.
  void requestLrcLib(const QString &title, const QString &artist, int durationSec,
                     const std::function<void(const QString &lrcText)> &onOk,
                     const std::function<void()> &onFail);

  // Запасной поиск LRCLIB /api/search со скорингом кандидатов.
  void requestLrcLibSearch(const QString &title, const QString &artist, int durationSec,
                           const std::function<void(const QString &lrcText)> &onOk,
                           const std::function<void()> &onFail);

  // Текст без таймингов со страницы Genius: поиск без токена
  // (genius.com/api/search/multi), затем разбор HTML.
  void requestGenius(const QString &title, const QString &artist,
                     const std::function<void(const QString &plainText)> &onOk,
                     const std::function<void()> &onFail);

  void requestGeniusPage(const QString &pageUrl,
                         const std::function<void(const QString &plainText)> &onOk,
                         const std::function<void()> &onFail);

  static QString lyricsSign(qint64 ts, const QString &trackId, const QString &format);

  void emitSupplement(const TrackSupplementary &supplement);

  // Для публичных запросов (LRCLIB) — отдельный HTTP-клиент без авторизации.
  QNetworkAccessManager *m_publicNetwork = nullptr;
  QPointer<QNetworkReply> m_similarReply;
  QPointer<QNetworkReply> m_aiLabelReply;
  QPointer<QNetworkReply> m_aiCreditsReply;
};