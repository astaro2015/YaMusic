#pragma once

#include "../../Models/Track.h"
#include "../MemoryCache.h"
#include "../YandexServiceBase.h"
#include <QList>
#include <QObject>
#include <QNetworkReply>
#include <QPointer>
#include <QString>

struct AlbumDetails {
  Album album;
  QString description;
  int trackCount = 0;
  QList<Track> tracks;

  // Тип релиза из API: "album", "single", "audiobook", "podcast", ...
  QString type;

  // Кнопка перехода во внешний сервис (у книг — «Читать в Яндекс Книгах»).
  QString actionButtonText;
  QString actionButtonUrl;
};

class AlbumService : public YandexServiceBase {
  Q_OBJECT

public:
  explicit AlbumService(YandexAuth *auth, QObject *parent = nullptr);

  void loadAlbum(const QString &id);
  void cancelLoad();

signals:
  void albumReceived(const AlbumDetails &album);
  void errorOccurred(const QString &message);

private:
  MemoryCache<AlbumDetails> m_cache;
  QPointer<QNetworkReply> m_pendingReply;
};