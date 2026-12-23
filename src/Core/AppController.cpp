#include <QScreen>
#include "PortablePaths.h"
#include "AppController.h"
#include <QStringList>
#include "../Models/PersonalPlaylist.h"
#include "../Player/PlayerService.h"
#include "../Queue/QueueService.h"
#include "../Yandex/Account/AccountService.h"
#include "../Yandex/Auth/YandexAuth.h"
#include "../Yandex/Catalog/AlbumService.h"
#include "../Yandex/Catalog/AiService.h"
#include "../Yandex/Catalog/AiLabelProbe.h"
#include "../Yandex/Catalog/AiCredits.h"
#include "../Playback/AiSourcePolicy.h"
#include "../Playback/Preloader.h"
#include "../Yandex/Catalog/ArtistService.h"
#include "../Yandex/Catalog/CensorService.h"
#include "../Yandex/Catalog/GenreService.h"
#include "../Yandex/Catalog/SearchService.h"
#include "../Yandex/Catalog/StationService.h"
#include "../Yandex/Catalog/TrackListModelBase.h"
#include "../Yandex/Catalog/TrackService.h"
#include "../Download/DownloadService.h"
#include "../Yandex/Personal/LikesService.h"
#include "../Yandex/Personal/NewPlaylistsService.h"
#include "../Yandex/Personal/PersonalLanding.h"
#include "../Yandex/Personal/PlaylistService.h"
#include "../Yandex/Personal/RecentListeningService.h"
#include "../Yandex/Personal/YandexPersonal.h"
#include "../Ynison/YnisonClient.h"
#include "../Ynison/YnisonReporter.h"
#include "PlayerAccentService.h"
#include "../Playback/SessionTrack.h"
#include <QSaveFile>
#include <QStandardPaths>

#include <QClipboard>
#include <QPointer>
#include <QGuiApplication>
#include <QEvent>
#include <QPlatformSurfaceEvent>
#include <QSettings>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QJsonObject>

AppController::AppController(YandexAuth *auth, AccountService *accountService, QObject *parent)
    : QObject(parent), m_auth(auth), m_accountService(accountService),
      m_searchService(new SearchService(m_auth, this)),
      m_trackService(new TrackService(m_auth, this)),
      m_yandexPersonal(new YandexPersonal(m_auth, this)),
      m_personalLanding(new PersonalLanding(m_auth, this)),
      m_recentListeningService(new RecentListeningService(m_auth, this)),
      m_playlistService(new PlaylistService(m_auth, this)),
      m_newPlaylistsService(new NewPlaylistsService(m_auth, new PlaylistService(m_auth, this), this)),
      m_likesService(new LikesService(m_auth, this)),
      m_albumService(new AlbumService(m_auth, this)),
      m_artistRadioAlbumService(new AlbumService(m_auth, this)),
      m_artistService(new ArtistService(m_auth, this)),
      m_genreService(new GenreService(m_auth, this)),
      m_stationService(new StationService(m_auth, this)), m_playerService(new PlayerService(this)),
      m_queueService(new QueueService(this)), m_playerAccentService(new PlayerAccentService(this)),
      m_audioQualityController(new AudioQualityController(this)),
      m_censorService(new CensorService(this)),
      m_aiService(new AiService(this)),
      m_playbackController(
          new PlaybackController(m_trackService, m_playerService, m_queueService,
                                 m_audioQualityController, m_censorService, this)),
      m_libraryController(new LibraryController(m_playlistService, m_artistService, m_likesService,
                                                m_playbackController, this)),
      m_personalController(new PersonalController(m_yandexPersonal, m_personalLanding,
                                                  m_newPlaylistsService, m_recentListeningService,
                                                  m_playbackController, m_playerService, this)),
      m_searchController(new SearchController(m_searchService, m_playbackController, this)),
      m_similarTracksModel(new SimilarTracksModel(this)),
      m_albumController(new AlbumController(m_albumService, m_artistService, m_playbackController,
                                            m_likesService, this)),
      m_artistController(new ArtistController(m_artistService, new ArtistService(m_auth, this), m_artistRadioAlbumService,
                                              m_playbackController, this)),
      m_genreController(new GenreController(m_genreService, new PlaylistService(m_auth, this), new StationService(m_auth, this),
                                            m_playbackController, this)),
      m_stationsController(new StationsController(m_stationService, m_playbackController,
                                                  m_playerService, this)),
      m_lyricsController(
          new LyricsController(m_trackService, m_playbackController, m_playerService, this)),
      m_themeController(new ThemeController(this)),
      m_accentController(new AccentController(m_playerAccentService, m_playbackController, this)),
      m_downloadService(new DownloadService(m_trackService, this)),
      m_updateController(new UpdateController(this)),
      m_crashReporter(new CrashReporter(this)),
      m_preloadController(new PreloadController(m_playbackController->trackCache(),
                                                m_playbackController->preloader(), this)),
      m_playbackSettingsController(new PlaybackSettingsController(m_playerService, this)),
      m_ynisonClient(new YnisonClient(this)),
      m_ynisonReporter(new YnisonReporter(m_ynisonClient, m_playerService, m_queueService, this)) {
  Q_ASSERT(m_auth != nullptr);
  Q_ASSERT(m_accountService != nullptr);
  m_playerService->setMeterMode(m_themeController->miniMeterMode());
  connect(m_themeController,&ThemeController::miniMeterModeChanged,this,[this]{
    m_playerService->setMeterMode(m_themeController->miniMeterMode());
  });
  m_aiTopTimer.setSingleShot(true);
  m_aiTopTimer.setInterval(5000);
  connect(&m_aiTopTimer,&QTimer::timeout,this,[this](){
    const auto track=m_playbackController->currentTrack();
    if((!m_aiTopManual && !m_aiService->topAutoEnabled()) || track.id.isEmpty() || track.isLocal() || isLocalTrackId(track.id)) {
      m_aiTopManual=false; emit aiStatusChanged(); return;
    }
    const auto count=qMin<qsizetype>(track.artists.size(),16);
    const auto generation=m_aiTopGeneration;
    // One bounded queue for the current track. On rate limit or in-flight
    // request, retry the same index, not an obsolete track's history.
    while(m_aiTopIndex<count) {
      const auto &artist=track.artists.at(m_aiTopIndex);
      const bool accepted=m_aiService->checkTopArtist(artist.id,artist.name,m_aiTopManual);
      if(generation!=m_aiTopGeneration)return;
      if(!accepted) {
        m_aiTopTimer.start(m_aiService->topRetryDelayMs());emit aiStatusChanged();return;
      }
      ++m_aiTopIndex;
    }
    m_aiTopManual=false;
    // Current track always has priority; refresh the candidate on each retry.
    // This is a separate opt-in and only the nearest actual preload candidate.
    if(m_aiService->topAutoEnabled()&&m_aiService->topPrefetchEnabled()){
      const auto next=m_playbackController->preloader()->firstUpcomingForAi();
      if(!next.id.isEmpty()&&!next.isLocal()&&!isLocalTrackId(next.id)&&next.id!=track.id){
        const auto limit=qMin<qsizetype>(next.artists.size(),4);
        QStringList key{next.id};
        for(qsizetype i=0;i<limit;++i){key<<next.artists.at(i).id<<next.artists.at(i).name;}
        if(key!=m_aiTopPrefetchKey){m_aiTopPrefetchKey=key;m_aiTopPrefetchIndex=0;}
        while(m_aiTopPrefetchIndex<limit){
          const auto &artist=next.artists.at(m_aiTopPrefetchIndex);
          const bool accepted=m_aiService->checkTopArtist(artist.id,artist.name,false);
          if(generation!=m_aiTopGeneration)return;
          if(!accepted){m_aiTopTimer.start(m_aiService->topRetryDelayMs());emit aiStatusChanged();return;}
          ++m_aiTopPrefetchIndex;
        }
      } else {m_aiTopPrefetchKey.clear();m_aiTopPrefetchIndex=0;}
    }
    emit aiStatusChanged();
  });

  // Скрытие AI-треков: настройка хранится между запусками, а общий
  // фильтр моделей пересобирает все списки сразу.
  QSettings settings;
  m_hideAiTracks = settings.value(QStringLiteral("content/hideAiTracks"), false).toBool();
  m_autoDislikeAiTracks =
      settings.value(QStringLiteral("content/autoDislikeAi"), false).toBool();
  m_skipAiTracks = settings.value(QStringLiteral("content/skipAi"), false).toBool();
  m_aiYandexEnabled = settings.value(QStringLiteral("content/aiYandexEnabled"), true).toBool();
  m_aiSloplessEnabled = settings.value(QStringLiteral("content/aiSloplessEnabled"), true).toBool();
  m_aiManualEnabled = settings.value(QStringLiteral("content/aiManualEnabled"), true).toBool();
  m_aiYandexBlockMask = settings.value(QStringLiteral("content/aiYandexBlockMask"), 0).toInt() & 7;

  TrackListModelBase::setTrackFilter([self = QPointer<AppController>(this)](const Track &track) {
    return !self || !self->m_hideAiTracks || !self->isAiBlocked(track);
  });

  m_playbackController->setTrackPolicy(
      [this](const Track &track) { auditAiTrack(track); return !m_skipAiTracks || !isAiBlocked(track); },
      [this]() { return !m_skipAiTracks || !m_aiSloplessEnabled || m_aiService->ready(); });
  connect(m_playbackController, &PlaybackController::trackRejected, this, [this](const Track &track) {
    ++m_aiSkipped;
    auditAiTrack(track);
    recordAiEvent(QStringLiteral("Пропуск"), track, aiReason(track));
    if (m_queueService->sourceType() == "myWave")
      m_personalController->reportFilteredMyWaveSkip(track.id);
    autoDislikeTrack(track);
    emit aiStatusChanged();
  });
  connect(m_aiService, &AiService::statusChanged, this, &AppController::aiStatusChanged);
  connect(m_trackService, &TrackService::aiLabelProbeFinished, this,
      [this](const QString &id, bool valid, const QString &summary) {
    const auto track = m_playbackController->currentTrack();
    if (!m_aiYandexProbeBusy || track.isLocal() || track.id != id) return;
    m_aiYandexProbeBusy = false;
    m_aiYandexProbeDetails = summary;
    m_aiYandexProbeStatus = valid
        ? QStringLiteral("Карточка получена; структура записана в журнал AI. Метка ещё не подтверждена.")
        : QStringLiteral("Не удалось подтвердить карточку. См. журнал AI.");
    recordAiEvent(QStringLiteral("Яндекс: диагностика full-info"), track, summary);
    emit aiStatusChanged();
  });
  connect(m_trackService, &TrackService::aiCreditsFinished, this, [this](const QString &id, int mark) {
    const Track current = m_playbackController->currentTrack();
    if (!m_aiCreditsBusy || !m_aiYandexEnabled || current.isLocal() || current.id != id || !m_auth->isAuthenticated()) return;
    m_aiCreditsBusy = false;
    const int previous = officialAiMark(id);
    m_aiCreditsStatus = AiCredits::description(mark);
    bool evictedBlocked = false;
    bool evictedBadge = false;
    if (mark != AiCredits::Failed) {
      if (m_aiCreditsMarks.size() >= 2048 && !m_aiCreditsMarks.contains(id)) {
        auto it = m_aiCreditsMarks.begin();
        evictedBlocked = Playback::AiSourcePolicy::officialBlocked(it.value(), m_aiYandexBlockMask);
        evictedBadge = it.value() > 0;
        m_aiCreditsMarks.erase(it);
      }
      m_aiCreditsMarks.insert(id, mark);
    } else m_aiCreditsMarks.remove(id);
    recordAiEvent(QStringLiteral("Яндекс: credits"), current, m_aiCreditsStatus);
    const bool policyChanged = evictedBlocked ||
        Playback::AiSourcePolicy::officialBlocked(previous, m_aiYandexBlockMask) !=
        Playback::AiSourcePolicy::officialBlocked(mark, m_aiYandexBlockMask);
    if (previous != mark || evictedBadge) {
      ++m_aiRevision;
      emit aiChanged();
      auditAiTrack(current);
    }
    if (policyChanged && m_hideAiTracks) {
      TrackListModelBase::refreshTrackFilters();
      emit queueChanged();
    }
    emit aiStatusChanged();
    if (policyChanged && m_skipAiTracks) refreshAiPolicy();
  });
  connect(m_auth, &YandexAuth::authenticationChanged, this, [this]() {
    ++m_aiCreditsEpoch;
    m_aiCreditsBusy = false;
    m_trackService->cancelAiCredits();
    m_aiCreditsMarks.clear();
    m_aiCreditsStatus.clear();
    ++m_aiRevision;
    TrackListModelBase::refreshTrackFilters();
    emit aiChanged();
    m_accountUid.clear();
    m_aiDislikesPending.clear();
    m_aiDislikesConfirmed.clear();
    m_aiYandexProbeBusy = false;
    m_trackService->cancelAiLabelProbe();
    m_aiYandexProbeStatus = QStringLiteral("Карточка ещё не проверена");
    m_aiYandexProbeDetails.clear();
    emit aiStatusChanged();
    scheduleAiCredits();
  });
  connect(m_likesService, &LikesService::dislikeRequestFinished, this,
      [this](const QString &uid, const QString &id, bool disliked, bool success) {
    if (uid != m_accountUid || !disliked || !m_aiDislikesPending.contains(id)) return;
    const Track track = m_aiDislikesPending.take(id);
    recordAiEvent(success ? QStringLiteral("Дизлайк подтверждён") : QStringLiteral("Ошибка дизлайка"), track, QStringLiteral("Ответ сервера"));
    if (success) {
      if (m_aiDislikesConfirmed.size() >= 20000) m_aiDislikesConfirmed.clear();
      m_aiDislikesConfirmed.insert(id);
      ++m_aiDislikeOk;
    } else {
      ++m_aiDislikeErrors;
    }
    emit aiStatusChanged();
  });
  m_statsController = new StatsController(this);

  connectAccount();
  connectSearch();
  connectLibrary();
  connectAlbum();
  connectPersonal();
  connectArtist();
  connectGenre();
  connectStations();
  connectPlayback();
  connectPlayer();

  // Тихая проверка обновлений: результат только подсвечивается в окне,
  // ничего не открывая само.
  m_updateController->checkOnStartup();

  connect(m_queueService, &QueueService::queueChanged, this, [this]() {
    emit queueChanged();
    emit playbackSourceChanged();
    scheduleAiTopPrefetch();
  });
  connect(m_preloadController,&PreloadController::enabledChanged,this,&AppController::scheduleAiTopPrefetch);
  connect(m_preloadController,&PreloadController::aheadCountChanged,this,&AppController::scheduleAiTopPrefetch);

  connect(m_queueService, &QueueService::currentChanged, this,
          &AppController::queueChanged);

  // Ревизии бейджей: QML пересчитывает привязки после загрузки списков.
  connect(m_aiService, &AiService::listChanged, this, [this]() {
    ++m_aiRevision;
    // Список ИИ-артистов пришёл — пересобираем отфильтрованные списки.
    TrackListModelBase::refreshTrackFilters();
    emit aiChanged();
    emit queueChanged();
    emit aiStatusChanged();
    refreshAiPolicy();
  });

  // База ИИ-артистов: поднимаем дисковый кэш и обновляем из сети при запуске.
  m_aiService->refresh();
  connect(m_censorService, &CensorService::listChanged, this, [this]() {
    ++m_censorRevision;
    emit censorChanged();
  });

  connect(
      m_downloadService,
      &DownloadService::statusChanged,
      this,
      &AppController::statusChanged);

  // Статус отчётов уходит в общую строку состояния: у контроллера он без
  // текста, поэтому строку берём у него самого.
  connect(m_crashReporter, &CrashReporter::statusChanged, this,
          [this]() { emit statusChanged(m_crashReporter->status()); });

  connect(m_likesService, &LikesService::likeChanged, this,
          [this](const QString &trackId, bool) {
            ++m_likesRevision;
            emit likesChanged();
            if (trackId == currentTrackId()) {
              emit currentTrackLikedChanged();
            }
          });

  connect(m_likesService, &LikesService::likesLoaded, this, [this]() {
    ++m_likesRevision;
    emit likesChanged();
    emit currentTrackLikedChanged();
  });

  connect(m_likesService, &LikesService::albumLikeChanged, this,
          [this](const QString &, bool) {
            emit currentAlbumChanged();
          });

  connect(m_likesService, &LikesService::artistLikeChanged, this,
          [this](const QString &, bool) {
            emit currentArtistChanged();
          });

  connect(m_trackService, &TrackService::similarTracksReceived, this,
          [this](const QString &trackId, const QList<Track> &tracks) {
            if (!currentTrackLocal() && currentTrackId() == trackId) m_similarTracksModel->setSimilarTracks(tracks);
          });

  restorePlaybackSession();
  m_sessionSaveTimer.setSingleShot(true);
  m_sessionSaveTimer.setInterval(700);
  connect(&m_sessionSaveTimer, &QTimer::timeout, this, &AppController::savePlaybackSession);
  const auto changed = [this] { m_sessionSaveTimer.start(); };
  connect(m_queueService, &QueueService::queueChanged, this, changed);
  connect(m_queueService, &QueueService::currentChanged, this, changed);
  connect(m_queueService, &QueueService::repeatModeChanged, this, changed);
  connect(m_queueService, &QueueService::shuffleChanged, this, changed);
  connect(m_playbackController, &PlaybackController::currentTrackChanged, this, changed);
  connect(m_playbackController, &PlaybackController::stateChanged, this, changed);
  m_sessionCheckpoint.setInterval(10000);
  connect(&m_sessionCheckpoint, &QTimer::timeout, this, &AppController::savePlaybackSession);
  m_sessionCheckpoint.start();
  connect(qApp, &QCoreApplication::aboutToQuit, this, &AppController::savePlaybackSession);
  // Startup account request is owned by AuthController, after UI initialization.
}

void AppController::savePlaybackSession() {
  if (m_queueService->count() > 20000) return;
  const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (directory.isEmpty() || !QDir().mkpath(directory)) return;
  QJsonObject state{{"schema", 1}, {"queue", m_queueService->sessionState()},
                    {"position", qMax(qint64(0), position())}};
  const auto track = m_playbackController->currentTrack();
  if (!track.id.isEmpty()) state.insert("currentTrack", SessionTrack::encode(track));
  const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
  if (bytes.size() > 16 * 1024 * 1024) return;
  QSaveFile file(directory + QStringLiteral("/playback-session.json"));
  if (!file.open(QIODevice::WriteOnly)) return;
  if (file.write(bytes) != bytes.size()) { file.cancelWriting(); return; }
  if (!file.commit()) qWarning("Cannot save playback session");
}

void AppController::restorePlaybackSession() {
  const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (directory.isEmpty()) return;
  QFile file(directory + QStringLiteral("/playback-session.json"));
  if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) return;
  const auto document = QJsonDocument::fromJson(file.read(16 * 1024 * 1024 + 1));
  if (!document.isObject()) return;
  const auto state = document.object();
  const auto savedPosition = state.value("position").toInteger(-1);
  if (state.value("schema").toInt() != 1 || !state.value("queue").isObject() ||
      savedPosition < 0 || savedPosition > 86400000) return;
  Track track;
  if (state.contains("currentTrack") && !SessionTrack::decode(state.value("currentTrack"), track)) return;
  if (!m_queueService->restoreSessionState(state.value("queue").toObject())) return;
  if (!track.id.isEmpty()) m_playbackController->restoreTrack(track, savedPosition);
  emit positionChanged();
  emit durationChanged();
}

AppController::~AppController() {
  m_sessionSaveTimer.stop();
  m_sessionCheckpoint.stop();
  savePlaybackSession();
  setMiniMeterWindow(nullptr, false);
  // Cancel catalogue callbacks before audio shutdown can emit track changes.
  ++m_aiCreditsEpoch;
  m_aiYandexEnabled = false;
  m_aiCreditsBusy = false;
  m_trackService->cancelAiCredits();
  // QMediaPlayer must release QIODevice sources while both objects are alive.
  m_playbackController->shutdown();
}

void AppController::connectAccount() {
  connect(m_accountService, &AccountService::accountReceived, this,
          [this](const Account &account) {
            const QString uid = QString::number(account.uid);
            if (uid != m_accountUid) {
              m_aiDislikesPending.clear();
              m_aiDislikesConfirmed.clear();
              m_accountUid = uid;
            }

            const QString displayName = account.displayName.trimmed();
            const QString firstName = account.firstName.trimmed();
            const QString name = !displayName.isEmpty()
                                     ? displayName
                                     : (!firstName.isEmpty() ? firstName
                                                             : account.login.trimmed());

            if (m_accountName != name) {
              m_accountName = name;
              emit accountChanged();
            }

            m_recentListeningService->setUserId(m_accountUid);
            m_recentListeningService->load(50, 10);
            m_libraryController->setUserId(m_accountUid);

            // Списки дизлайков и лайков грузим сразу при входе: они нужны не
            // страницей, а состоянием кнопок на треках.
            m_likesService->loadDislikedTracks(m_accountUid);
            m_likesService->loadLikedTracks(m_accountUid);

            m_playbackController->setUidProvider(
                [this]() -> QString {
                  return m_accountUid;
                });

            // Подключаемся к Ynison: только активное устройство-плеер
            // в долгоживущей WebSocket-сессии заставляет сервер писать
            // в «Историю прослушивания».
            if (m_auth->isAuthenticated() && m_ynisonClient) {
              m_ynisonClient->setToken(m_auth->token());
              m_ynisonClient->connectToYnison();

              if (m_ynisonReporter)
                m_ynisonReporter->start();
            }

            // Список личных плейлистов нужен в пикере «Добавить в плейлист»
            // на всех страницах — грузим сразу при входе, а не только
            // при открытии Медиатеки.
            m_libraryController->loadUserPlaylists(m_accountUid);
            m_personalController->loadMyWave();
            m_personalController->loadRecommendations();

            emit statusChanged(
                QStringLiteral("Выполнен вход: %1 (uid: %2)")
                    .arg(account.displayName)
                    .arg(account.uid));
          });

  connect(m_accountService, &AccountService::errorOccurred, this,
          &AppController::statusChanged);
}

void AppController::connectSearch() {
  connect(m_searchController, &SearchController::statusChanged, this,
          &AppController::statusChanged);

  connect(m_searchController, &SearchController::searchingChanged, this,
          &AppController::searchingChanged);

  connect(m_searchController, &SearchController::artistClicked, this,
          [this](const QString &artistId) {
            loadArtist(artistId);
          });

  connect(m_searchController, &SearchController::albumClicked, this,
          [this](const QString &albumId) {
            loadAlbum(albumId);
          });

  connect(m_searchController, &SearchController::playlistClicked, this,
          [this](const QString &uid, int kind) {
            selectPersonalPlaylist(uid, kind);
          });
}

void AppController::connectLibrarySignals() {
  connect(m_libraryController,
          &LibraryController::loadingLibraryPlaylistsChanged,
          this,
          &AppController::loadingLibraryPlaylistsChanged);

  connect(m_libraryController,
          &LibraryController::loadingLikedTracksChanged,
          this,
          &AppController::loadingLikedTracksChanged);

  connect(m_libraryController,
          &LibraryController::loadingLikedAlbumsChanged,
          this,
          &AppController::loadingLikedAlbumsChanged);

  connect(m_libraryController,
          &LibraryController::loadingLikedArtistsChanged,
          this,
          &AppController::loadingLikedArtistsChanged);

  connect(m_libraryController,
          &LibraryController::loadingPlaylistChanged,
          this,
          &AppController::loadingPlaylistChanged);

  connect(m_libraryController,
          &LibraryController::loadingArtistChanged,
          this,
          &AppController::loadingArtistChanged);
}

void AppController::connectLibrary() {
  connect(m_libraryController, &LibraryController::statusChanged, this,
          &AppController::statusChanged);

  connectLibrarySignals();

  // Дизлайки живут только в LikesService, поэтому об изменении состояния
  // сообщаем QML счётчиком, по которому пересчитываются привязки.
  connect(m_likesService, &LikesService::dislikeChanged, this, [this](const QString &id, bool disliked) {
    if (!disliked) m_aiDislikesConfirmed.remove(id);
    ++m_dislikesRevision;
    emit dislikesChanged();
  });

  connect(m_likesService, &LikesService::dislikesLoaded, this, [this]() {
    for (auto it = m_aiDislikesConfirmed.begin(); it != m_aiDislikesConfirmed.end();) {
      if (!m_likesService->isDisliked(*it)) it = m_aiDislikesConfirmed.erase(it);
      else ++it;
    }
    ++m_dislikesRevision;
    emit dislikesChanged();
  });

  connect(m_libraryController, &LibraryController::currentPlaylistChanged, this,
          &AppController::currentPlaylistChanged);

  connect(m_libraryController, &LibraryController::similarPlaylistsChanged, this,
          &AppController::similarPlaylistsChanged);

  connect(m_libraryController, &LibraryController::currentArtistChanged, this,
          &AppController::currentArtistChanged);
}

void AppController::connectAlbum() {
  connect(m_albumController, &AlbumController::statusChanged, this,
          &AppController::statusChanged);

  connect(m_albumController, &AlbumController::loadingChanged, this,
          &AppController::loadingAlbumChanged);

  connect(m_albumController, &AlbumController::albumChanged, this, [this]() {
    emit currentAlbumChanged();

    // loadAlbum() emits albumChanged while clearing the old model.
    // Do not consume the play intent until the loaded model is ready.
    if (!m_playAlbumAfterLoad || m_albumController->isLoading()) {
      return;
    }

    m_playAlbumAfterLoad = false;

    if (m_albumController->albumModel()->count() <= 0) {
      emit statusChanged("В альбоме нет треков");
      return;
    }

    m_albumController->playAlbum();
  });
}

void AppController::connectPersonal() {
  connect(m_personalController, &PersonalController::statusChanged, this,
          &AppController::statusChanged);

  connect(m_personalController, &PersonalController::loadingMyWaveChanged, this,
          &AppController::loadingMyWaveChanged);

  connect(m_personalController, &PersonalController::loadingMoreMyWaveChanged, this,
          &AppController::loadingMoreMyWaveChanged);

  connect(m_personalController, &PersonalController::loadingRecommendationsChanged, this,
          &AppController::loadingRecommendationsChanged);

  connect(m_personalController, &PersonalController::recommendationsLoaded, this,
          &AppController::recommendationsLoaded);

  connect(m_personalController, &PersonalController::podcastsChanged, this,
          &AppController::podcastsChanged);

  connect(m_personalController, &PersonalController::personalPlaylistSelected, this,
          [this](const PersonalPlaylist &playlist) {
            m_libraryController->loadPlaylist(playlist.uid, playlist.kind);

            // Для персональных подборок («Собираем для вас»)
            // сервер не отдаёт similar-entities, поэтому
            // подставляем остальные плейлисты из того же раздела.

            m_libraryController->setSimilarPlaylistsFallback(
                m_personalController->recommendationPlaylistsData(
                    playlist.uid,
                    playlist.kind));
          });
}

void AppController::connectArtist() {
  connect(m_artistController, &ArtistController::statusChanged, this,
          &AppController::statusChanged);

  connect(m_artistController, &ArtistController::artistChanged, this,
          &AppController::currentArtistChanged);

  connect(m_artistController, &ArtistController::similarArtistSelected, this,
          [this](const QString &artistId) {
            loadArtist(artistId);
          });
}

void AppController::connectGenre() {
  connect(m_genreController, &GenreController::statusChanged, this,
          &AppController::statusChanged);
}

void AppController::connectStations() {
  connect(m_stationsController, &StationsController::statusChanged, this,
          &AppController::statusChanged);
}

void AppController::connectPlayback() {
  connect(m_playbackController, &PlaybackController::currentTrackChanged, this,
          [this]() {
            ++m_aiCreditsEpoch;
            m_aiCreditsBusy = false;
            m_trackService->cancelAiCredits();
            m_aiCreditsStatus.clear();
            scheduleAiCredits();
            scheduleAiTop();
            m_trackService->cancelSimilarTracks();
            m_aiYandexProbeBusy = false;
            m_trackService->cancelAiLabelProbe();
            m_aiYandexProbeStatus = QStringLiteral("Карточка ещё не проверена");
            m_aiYandexProbeDetails.clear();
            emit aiStatusChanged();
            m_similarTracksModel->setSimilarTracks({});
            m_statsPosition = 0;
            m_statsCounted = false;
            emit currentTrackChanged();
            emit currentTrackLikedChanged();

            const Track track = m_playbackController->currentTrack();
            if (track.isLocal()) {
              emit statusChanged(tr("Локальный файл: %1").arg(track.title));
              return;
            }
            // Автодизлайк/пропуск ИИ-треков (если включены в настройках).
            handleAiTrackPolicy();

            if (track.id.isEmpty()) {
              return;
            }

            m_trackService->loadSimilarTracks(track.id);

            QString artistName;
            if (!track.artists.isEmpty()) {
              artistName = track.artists.first().name;
            }

            const QString message =
                artistName.isEmpty()
                    ? QStringLiteral("Выбран трек: %1").arg(track.title)
                    : QStringLiteral("Выбран трек: %1 — %2")
                          .arg(track.title)
                          .arg(artistName);

            emit statusChanged(message);
          });

  connect(m_playbackController, &PlaybackController::stateChanged, this,
          &AppController::playbackStateChanged);

  connect(m_playbackController, &PlaybackController::repeatModeChanged, this,
          &AppController::repeatModeChanged);

  connect(m_playbackController, &PlaybackController::shuffleChanged, this,
          &AppController::shuffleChanged);

  connect(m_playbackController, &PlaybackController::streamQualityInfoChanged, this,
          &AppController::streamQualityInfoChanged);

  connect(m_playbackController, &PlaybackController::playbackError, this,
          &AppController::statusChanged);

  connect(m_playbackController, &PlaybackController::playlistExhausted, this,
          [this](const QString &sourceType, const QString &) {
            /*
             * My Wave:
             *
             * PlaybackController самостоятельно проходит очередь.
             * Когда текущая очередь закончилась, он сообщает
             * playlistExhausted. Только здесь My Wave должна
             * запросить следующую партию.
             */ 
            if (sourceType == "myWave") {
              m_personalController->handleMyWavePlaybackFinished();
              return;
            }

            if (sourceType == "artistRadio") {
              m_artistController->handleArtistRadioExhausted();
              return;
            }

            if (sourceType == "station") {
              m_stationsController->handleStationPlaylistExhausted();
              return;
            }

            if (sourceType == "playlist") {
              const QVariantList similar =
                  m_libraryController->similarPlaylists();

              for (const QVariant &item : similar) {
                const QVariantMap map = item.toMap();
                const QString uid = map.value("uid").toString();
                const int kind = map.value("kind").toInt();

                if (uid.isEmpty() || kind <= 0) {
                  continue;
                }

                selectPersonalPlaylist(uid, kind);
                emit statusChanged("Похожий плейлист");
                return;
              }

            } else if (sourceType == "artist") {
              // A finite artist list is not radio. Never replace the open
              // catalog page because a playback queue finished.
              emit statusChanged(QStringLiteral("Список треков исполнителя завершён"));
              return;

            } else if (sourceType == "album") {
              const QString artistId = m_albumController->currentArtistId();

              if (artistId.isEmpty()) {
                return;
              }

              const QString artistName = m_albumController->currentArtistName();
              const QStringList playedTrackIds = m_albumController->currentAlbumTrackIds();
              m_artistController->continueFromAlbumRadio(artistId, artistName, playedTrackIds);
              emit statusChanged("Продолжение по альбомам исполнителя");
            }
          });
}

void AppController::connectPlayer() {
  connect(m_playerService, &PlayerService::playingChanged, this, [this]() {
    m_statsPosition = m_playerService->listenedMs();
    emit playingChanged();

    if (m_playerService->isPlaying()) {
      emit statusChanged("Воспроизведение");
    }
  });

  connect(m_playerService, &PlayerService::positionChanged, this,
          [this](qint64 pos) {
            Q_UNUSED(pos);
            const auto listened = m_playerService->listenedMs();
            const auto credit = qMax(qint64(0), listened - m_statsPosition);
            m_statsPosition = listened;
            if (credit > 0 && m_statsController) {
              const auto track = m_playbackController->currentTrack();
              if (!track.id.isEmpty() && !track.isLocal()) {
                if (!m_statsCounted) {
                  m_statsCounted = true;
                  const auto artist = track.artists.isEmpty() ? QString() : track.artists.first().name;
                  const auto artistId = track.artists.isEmpty() ? QString() : track.artists.first().id;
                  m_statsController->recordPlay(track.id, track.title, artist, artistId, track.coverUri, track.durationMs);
                }
                m_statsController->addListeningTime(credit);
              }
            }
            emit positionChanged();

            m_playbackController
                ->systemMediaControls()
                ->setPosition(
                    m_playerService->position());
          });

  connect(m_playerService, &PlayerService::durationChanged, this,
          [this](qint64) {
            emit durationChanged();
            if (currentTrackLocal()) {
              m_playbackController->systemMediaControls()->setDuration(m_playerService->duration());
              emit streamQualityInfoChanged();
            }
          });

  connect(m_playerService, &PlayerService::volumeChanged, this,
          &AppController::volumeChanged);

  connect(m_playerService, &PlayerService::playbackPaused, this,
          [this]() {
            emit statusChanged("Пауза");
          });

  connect(m_playerService, &PlayerService::playbackStopped, this,
          [this]() {
            emit statusChanged("Остановлено");
          });

  connect(m_playerService, &PlayerService::errorOccurred, this,
          [this](const QString &message) {
            emit statusChanged(
                QStringLiteral("Ошибка воспроизведения: %1")
                    .arg(message));
          });
}

void AppController::toggleLike(const QString &trackId, bool liked) {
  if (isLocalTrackId(trackId)) return;
  if (m_accountUid.isEmpty()) {
    emit statusChanged("Пользователь не авторизован");
    return;
  }

  const QString id = trackId.trimmed();

  if (id.isEmpty()) {
    emit statusChanged("ID трека не указан");
    return;
  }

  if (m_likesService->ratingPending(id)) {
    emit statusChanged(tr("Оценка трека уже отправляется"));
    return;
  }
  Q_UNUSED(liked);
  const bool wasLiked = m_likesService->isLiked(id);

  if (wasLiked) {
    m_likesService->removeLike(m_accountUid, id);
  } else {
    m_likesService->addLike(m_accountUid, id);
  }

  // Фидбек ротора: станция запоминает, что трек понравился/не понравился.
  if (m_playbackController->queueService()->sourceType() == "station") {
    m_stationsController->reportStationLikeChanged(id, !wasLiked);
  }
}

void AppController::toggleDislike(const QString &trackId, bool disliked) {
  if (isLocalTrackId(trackId)) return;
  if (m_accountUid.isEmpty()) {
    emit statusChanged("Пользователь не авторизован");
    return;
  }

  const QString id = trackId.trimmed();

  if (id.isEmpty()) {
    emit statusChanged("ID трека не указан");
    return;
  }

  if (m_likesService->ratingPending(id)) {
    emit statusChanged(tr("Оценка трека уже отправляется"));
    return;
  }
  Q_UNUSED(disliked);
  const bool wasDisliked = m_likesService->isDisliked(id);
  if (wasDisliked) m_aiDislikesConfirmed.remove(id);

  if (wasDisliked) {
    m_likesService->removeDislike(m_accountUid, id);
  } else {
    m_likesService->addDislike(m_accountUid, id);
  }

  // Фидбек ротора: станция и Моя волна запоминают дизлайк.
  if (m_playbackController->queueService()->sourceType() == "station") {
    m_stationsController->reportStationDislike(id, !wasDisliked);
  }

  m_personalController->reportMyWaveDislike(id, !wasDisliked);
}

bool AppController::isTrackLiked(const QString &trackId) const {
  return !isLocalTrackId(trackId) && m_likesService->isLiked(trackId);
}

bool AppController::isTrackDisliked(const QString &trackId) const {
  return m_likesService->isDisliked(trackId);
}

int AppController::dislikesRevision() const {
  return m_dislikesRevision;
}

bool AppController::isAiArtist(const QString &artistId) const {
  return enabledAiMatch(m_aiService->artistMatch(artistId)) != 0;
}

bool AppController::hideAiTracks() const {
  return m_hideAiTracks;
}

void AppController::setHideAiTracks(bool enabled) {
  if (m_hideAiTracks == enabled) return;

  m_hideAiTracks = enabled;

  QSettings settings;
  settings.setValue(QStringLiteral("content/hideAiTracks"), enabled);

  TrackListModelBase::refreshTrackFilters();

  emit hideAiTracksChanged();
  emit queueChanged();
}

bool AppController::autoDislikeAiTracks() const {
  return m_autoDislikeAiTracks;
}

void AppController::setAutoDislikeAiTracks(bool enabled) {
  if (m_autoDislikeAiTracks == enabled) return;

  m_autoDislikeAiTracks = enabled;

  QSettings settings;
  settings.setValue(QStringLiteral("content/autoDislikeAi"), enabled);

  emit autoDislikeAiTracksChanged();
  if (enabled) handleAiTrackPolicy();
}

bool AppController::skipAiTracks() const {
  return m_skipAiTracks;
}

void AppController::setSkipAiTracks(bool enabled) {
  if (m_skipAiTracks == enabled) return;

  m_skipAiTracks = enabled;

  QSettings settings;
  settings.setValue(QStringLiteral("content/skipAi"), enabled);

  emit skipAiTracksChanged();
  refreshAiPolicy();
}

int AppController::enabledAiMatch(int match) const {
  return Playback::AiSourcePolicy::enabledLegacy(match, m_aiSloplessEnabled, m_aiManualEnabled);
}
int AppController::officialAiMark(const QString &id) const {
  if (!m_aiYandexEnabled || !AiLabelProbe::validId(id)) return AiCredits::Failed;
  return m_aiCreditsMarks.value(id, AiCredits::Failed);
}
bool AppController::isLegacyAiTrack(const Track &track) const {
  if (track.isLocal() || isLocalTrackId(track.id)) return false;
  if (enabledAiMatch(m_aiService->trackMatch(track.id))) return true;
  for (const Artist &artist : track.artists)
    if (enabledAiMatch(m_aiService->artistMatch(artist.id))) return true;
  return false;
}
bool AppController::isAiTrack(const Track &track) const {
  if (track.isLocal() || isLocalTrackId(track.id)) return false;
  return isLegacyAiTrack(track) || Playback::AiSourcePolicy::officialKnown(officialAiMark(track.id));
}
bool AppController::isAiBlocked(const Track &track) const {
  if (track.isLocal() || isLocalTrackId(track.id)) return false;
  const int mark = officialAiMark(track.id);
  return isLegacyAiTrack(track) || Playback::AiSourcePolicy::officialBlocked(mark, m_aiYandexBlockMask);
}
void AppController::notifyAiSourcesChanged() {
  ++m_aiRevision;
  TrackListModelBase::refreshTrackFilters();
  emit aiChanged();
  emit queueChanged();
  emit aiStatusChanged();
  refreshAiPolicy();
}
void AppController::setAiYandexEnabled(bool enabled) {
  if (m_aiYandexEnabled == enabled) return;
  m_aiYandexEnabled = enabled;
  QSettings().setValue(QStringLiteral("content/aiYandexEnabled"), enabled);
  ++m_aiCreditsEpoch;
  m_aiCreditsBusy = false;
  m_trackService->cancelAiCredits();
  m_aiCreditsMarks.clear();
  m_aiCreditsStatus.clear();
  notifyAiSourcesChanged();
  if (enabled) scheduleAiCredits();
}
void AppController::setAiSloplessEnabled(bool enabled) {
  if (m_aiSloplessEnabled == enabled) return;
  m_aiSloplessEnabled = enabled;
  QSettings().setValue(QStringLiteral("content/aiSloplessEnabled"), enabled);
  notifyAiSourcesChanged();
}
void AppController::setAiManualEnabled(bool enabled) {
  if (m_aiManualEnabled == enabled) return;
  m_aiManualEnabled = enabled;
  QSettings().setValue(QStringLiteral("content/aiManualEnabled"), enabled);
  notifyAiSourcesChanged();
}
void AppController::setAiYandexBlockMask(int mask) {
  mask &= 7;
  if (m_aiYandexBlockMask == mask) return;
  m_aiYandexBlockMask = mask;
  QSettings().setValue(QStringLiteral("content/aiYandexBlockMask"), mask);
  notifyAiSourcesChanged();
}
void AppController::scheduleAiCredits() {
  const auto epoch = m_aiCreditsEpoch;
  QTimer::singleShot(0, this, [this, epoch]() {
    if (epoch != m_aiCreditsEpoch || !m_aiYandexEnabled || m_aiCreditsBusy) return;
    const Track track = m_playbackController->currentTrack();
    if (track.isLocal() || !AiLabelProbe::validId(track.id) || !m_auth->isAuthenticated()) return;
    if (m_aiCreditsMarks.contains(track.id)) {
      m_aiCreditsStatus = AiCredits::description(m_aiCreditsMarks.value(track.id));
      emit aiStatusChanged(); return;
    }
    checkCurrentAiCredits();
  });
}
void AppController::checkCurrentAiCredits() {
  if (!m_aiYandexEnabled || m_aiCreditsBusy) return;
  const Track track = m_playbackController->currentTrack();
  if (track.isLocal() || !AiLabelProbe::validId(track.id) || !m_auth->isAuthenticated()) return;
  m_aiCreditsBusy = true;
  m_aiCreditsStatus = QStringLiteral("Яндекс: проверка credits...");
  emit aiStatusChanged();
  m_trackService->loadAiCredits(track.id);
}

bool AppController::currentTrackIsAi() const {
  return isAiTrack(m_playbackController->currentTrack());
}

void AppController::clearAiProbeResult() {
  if (m_aiYandexProbeBusy) {
    m_aiYandexProbeBusy = false;
    m_trackService->cancelAiLabelProbe();
  }
  m_aiYandexProbeStatus = QStringLiteral("Карточка ещё не проверена");
  m_aiYandexProbeDetails.clear();
  emit aiStatusChanged();
}

void AppController::clearAiEvents() {
  m_aiEvents.clear();
  const QString basePath = PortablePaths::root() + QStringLiteral("/YaMusic-ai.jsonl");
  const auto remove = [](const QString &path) {
    return !QFile::exists(path) || QFile::remove(path);
  };
  const bool first = remove(basePath);
  const bool second = remove(basePath + QStringLiteral(".1"));
  m_aiLogStatus = first && second ? QStringLiteral("Журнал очищен")
      : QStringLiteral("Список событий очищен, не удалось удалить один или оба файла журнала");
  emit aiStatusChanged();
}

void AppController::probeCurrentYandexAiLabel() {
  if (m_aiYandexProbeBusy) return;
  const auto track = m_playbackController->currentTrack();
  if (track.isLocal() || isLocalTrackId(track.id) || !AiLabelProbe::validId(track.id) || !m_auth->isAuthenticated()) {
    m_aiYandexProbeStatus = QStringLiteral("Выберите онлайн-трек и войдите в аккаунт");
    emit aiStatusChanged();
    return;
  }
  m_aiYandexProbeBusy = true;
  m_aiYandexProbeStatus = QStringLiteral("Проверка карточки Яндекса...");
  m_aiYandexProbeDetails.clear();
  emit aiStatusChanged();
  m_trackService->loadAiLabelProbe(track.id);
}

QString AppController::currentAiReason() const {
  return aiReason(m_playbackController->currentTrack());
}

QString AppController::aiContextReason(const QString &trackId, const QString &artistId) const {
  const QString trimmedTrackId = trackId.trimmed();
  if (trimmedTrackId.isEmpty() || isLocalTrackId(trimmedTrackId))
    return QStringLiteral("Локальный файл: AI-фильтр не применяется");
  const int official = officialAiMark(trimmedTrackId);
  const int trackMatch = enabledAiMatch(m_aiService->trackMatch(trimmedTrackId));
  const QString suffix = official > 0 ? QStringLiteral("; ") + AiCredits::description(official) : QString();
  if (trackMatch == 3) return QStringLiteral("Сейчас: Slopless (трек) + ручная отметка трека") + suffix;
  if (trackMatch == 2) return QStringLiteral("Сейчас: ручная отметка трека") + suffix;
  if (trackMatch == 1) return QStringLiteral("Сейчас: совпадение ID трека в Slopless") + suffix;
  const QString trimmedArtistId = artistId.trimmed();
  const int artistMatch = trimmedArtistId.isEmpty() ? 0 : enabledAiMatch(m_aiService->artistMatch(trimmedArtistId));
  if (artistMatch == 3) return QStringLiteral("Сейчас: Slopless + ручная отметка основного исполнителя") + suffix;
  if (artistMatch == 2) return QStringLiteral("Сейчас: ручная отметка основного исполнителя") + suffix;
  if (artistMatch == 1) return QStringLiteral("Сейчас: совпадение ID основного исполнителя в Slopless") + suffix;
  if (official > 0) return QStringLiteral("Сейчас: ") + AiCredits::description(official);
  if (m_aiSloplessEnabled && !m_aiService->ready()) return QStringLiteral("Сейчас: база AI недоступна");
  if (trimmedArtistId.isEmpty()) return QStringLiteral("Сейчас: отсутствует ID основного исполнителя");
  return QStringLiteral("Сейчас: совпадений нет (не доказательство отсутствия ИИ)");
}

bool AppController::isAiTrackId(const QString &id) const {
  return enabledAiMatch(m_aiService->trackMatch(id)) != 0 || Playback::AiSourcePolicy::officialKnown(officialAiMark(id));
}

bool AppController::isManualAiEntry(const QString &id, bool artist) const {
  return ((artist ? m_aiService->artistMatch(id) : m_aiService->trackMatch(id)) & 2) != 0;
}

QString AppController::manualAiTracks() const { return m_aiService->manualTracks(); }
void AppController::setManualAiTracks(const QString &ids) { m_aiService->setManualTracks(ids); }

void AppController::setManualAiEntry(const QString &id, bool artist, bool blocked) {
  // Snapshot before listChanged synchronously refreshes the playback policy.
  const Track current = m_playbackController->currentTrack();
  bool affectsCurrent = !current.isLocal() && !current.id.isEmpty() && !artist && current.id == id;
  if (artist && !current.isLocal()) {
    for (const auto &entry : current.artists)
      if (entry.id == id) { affectsCurrent = true; break; }
  }
  if (!m_aiService->setManualEntry(id, artist, blocked)) {
    emit statusChanged(m_aiService->status());
    return;
  }
  if (!blocked || !m_aiManualEnabled || !affectsCurrent || m_skipAiTracks ||
      m_playbackController->currentTrack().id != current.id) return;
  // The explicit menu command skips the current matching track once, even
  // if automatic skipping is off. Do not start playback from paused/stopped.
  const auto state = m_playbackController->state();
  if (state == PlaybackController::Playing || state == PlaybackController::Loading) {
    autoDislikeTrack(current);
    next();
    if (m_playbackController->currentTrack().id == current.id) stop();
  } else if (state == PlaybackController::Paused) {
    autoDislikeTrack(current);
    stop();
  }
}

void AppController::autoDislikeTrack(const Track &track) {
  if (!m_autoDislikeAiTracks || !isLegacyAiTrack(track) || !m_auth->isAuthenticated() || m_accountUid.isEmpty() ||
      track.id.isEmpty() || m_likesService->isDisliked(track.id) ||
      m_aiDislikesConfirmed.contains(track.id) || m_aiDislikesPending.contains(track.id)) return;
  if (m_aiDislikesPending.size() >= 256) {
    ++m_aiDislikeErrors;
    recordAiEvent(QStringLiteral("Ошибка дизлайка"), track, QStringLiteral("Лимит ожидающих запросов"));
    emit aiStatusChanged();
    return;
  }
  m_aiDislikesPending.insert(track.id, track);
  recordAiEvent(QStringLiteral("Запрос дизлайка"), track, aiReason(track));
  // Explicit add, never toggle. Do not trigger a competing queue replacement.
  m_likesService->addDislike(m_accountUid, track.id);
  const QString source = m_queueService->sourceType();
  if (source == "myWave") m_personalController->reportFilteredMyWaveDislike(track.id);
  else if (source == "station") m_stationsController->reportStationDislike(track.id, true);
  emit aiStatusChanged();
}

void AppController::handleAiTrackPolicy() {
  auditAiTrack(m_playbackController->currentTrack());
  autoDislikeTrack(m_playbackController->currentTrack());
}

void AppController::refreshAiPolicy() {
  m_playbackController->refreshTrackPolicy();
  if (m_playbackController->state() == PlaybackController::Playing ||
      m_playbackController->state() == PlaybackController::Loading ||
      m_playbackController->state() == PlaybackController::Paused)
    handleAiTrackPolicy();
}

QString AppController::aiReason(const Track &track) const {
  if (track.isLocal() || isLocalTrackId(track.id)) return QStringLiteral("Локальный файл: AI-фильтр не применяется");
  if (track.id.isEmpty()) return QStringLiteral("Трек не выбран");
  const int official = officialAiMark(track.id);
  const QString suffix = official > 0 ? QStringLiteral("; ") + AiCredits::description(official) : QString();
  const int trackMatch = enabledAiMatch(m_aiService->trackMatch(track.id));
  if (trackMatch == 3) return QStringLiteral("Slopless (трек) + ручная отметка трека") + suffix;
  if (trackMatch == 2) return QStringLiteral("Ручная отметка трека") + suffix;
  if (trackMatch == 1) return QStringLiteral("Совпадение ID трека в Slopless") + suffix;
  int match = 0;
  bool missing = track.artists.isEmpty();
  for (const Artist &artist : track.artists) {
    match |= enabledAiMatch(m_aiService->artistMatch(artist.id));
    if (artist.id.trimmed().isEmpty()) missing = true;
  }
  if (match == 3) return QStringLiteral("Slopless + ручная блокировка") + suffix;
  if (match == 2) return QStringLiteral("Ручная блокировка") + suffix;
  if (match == 1) return QStringLiteral("Совпадение ID в Slopless") + suffix;
  if (official > 0) return AiCredits::description(official);
  if (m_aiSloplessEnabled && !m_aiService->ready()) return QStringLiteral("Неизвестно: база недоступна");
  if (missing) return QStringLiteral("Неизвестно: отсутствуют ID исполнителей");
  return QStringLiteral("Совпадений нет (не доказательство отсутствия ИИ)");
}
void AppController::auditAiTrack(const Track &track) {
  if (track.id.isEmpty() || track.isLocal() || isLocalTrackId(track.id)) return;
  const QString reason = aiReason(track);
  // The same decision can arrive later with richer artist metadata.
  // Keep the diagnostic evidence, not just the decision string.
  QJsonArray ids;
  for (const auto &artist : track.artists) ids.append(artist.id);
  const QString evidence = reason + QLatin1Char('\n') + QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(ids).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
  if (m_aiChecked.value(track.id) == evidence) return;
  if (!m_aiChecked.contains(track.id) && m_aiChecked.size() >= 20000) {
    m_aiChecked.clear(); m_aiDetected.clear();
    recordAiEvent(QStringLiteral("Сброс окна статистики"), track, QStringLiteral("Достигнут лимит 20000 ID"));
  }
  m_aiChecked.insert(track.id, evidence);
  if (isAiTrack(track)) m_aiDetected.insert(track.id);
  else m_aiDetected.remove(track.id);
  recordAiEvent(QStringLiteral("Проверка"), track, reason);
  if (!m_aiAuditNotifyPending) {
    m_aiAuditNotifyPending = true;
    QTimer::singleShot(0, this, [this]() { m_aiAuditNotifyPending = false; emit aiStatusChanged(); });
  }
}
void AppController::recordAiEvent(const QString &event, const Track &track, const QString &reason) {
  QStringList artists, artistIds;
  for (const Artist &artist : track.artists) { artists.append(artist.name); artistIds.append(artist.id); }
  const QVariantMap row{{"time", QDateTime::currentDateTime().toString(Qt::ISODateWithMs)},
      {"event", event}, {"id", track.id}, {"title", track.title},
      {"artist", artists.join(QStringLiteral(", "))}, {"artistIds", artistIds}, {"reason", reason}};
  m_aiEvents.prepend(row);
  if (m_aiEvents.size() > 150) m_aiEvents.removeLast();
  const QString path = PortablePaths::root() + QStringLiteral("/YaMusic-ai.jsonl");
  QFile file(path);
  if (file.size() > 2 * 1024 * 1024) {
    const QString previous = path + QStringLiteral(".1");
    if ((QFile::exists(previous) && !QFile::remove(previous)) || !QFile::rename(path, previous)) {
      m_aiLogStatus = QStringLiteral("Ошибка ротации: ") + path;
      return;
    }
  }
  const QByteArray line = QJsonDocument(QJsonObject::fromVariantMap(row)).toJson(QJsonDocument::Compact) + '\n';
  if (!file.open(QIODevice::WriteOnly | QIODevice::Append) || file.write(line) != line.size() || !file.flush())
    m_aiLogStatus = QStringLiteral("Ошибка записи: ") + path;
  else m_aiLogStatus = path;
}
QString AppController::aiFingerprint() const { return m_aiService->fingerprint(); }
QString AppController::aiSelfTest() const { return m_aiService->selfTest(); }

bool AppController::aiTopAutoEnabled() const { return m_aiService->topAutoEnabled(); }
void AppController::scheduleAiTop() {
  m_aiTopTimer.stop();++m_aiTopGeneration;m_aiTopIndex=0;m_aiTopManual=false;
  m_aiTopPrefetchKey.clear();m_aiTopPrefetchIndex=0;
  const auto track=m_playbackController->currentTrack();
  if(m_aiService->topAutoEnabled()&&!track.isLocal()&&!isLocalTrackId(track.id)&&!track.artists.isEmpty())m_aiTopTimer.start(0);
  emit aiStatusChanged();
}
void AppController::setAiTopAutoEnabled(bool enabled) {
  m_aiService->setTopAutoEnabled(enabled);
  scheduleAiTop();
}
bool AppController::aiTopPrefetchEnabled() const { return m_aiService->topPrefetchEnabled(); }
void AppController::setAiTopPrefetchEnabled(bool enabled){
  m_aiService->setTopPrefetchEnabled(enabled);
  m_aiTopPrefetchKey.clear();m_aiTopPrefetchIndex=0;
  if(enabled)scheduleAiTopPrefetch();
}
void AppController::scheduleAiTopPrefetch(){
  if(m_aiTopTimer.isActive()||m_aiTopManual||!m_aiService->topAutoEnabled()||!m_aiService->topPrefetchEnabled())return;
  const auto track=m_playbackController->currentTrack();
  if(track.id.isEmpty()||track.isLocal()||isLocalTrackId(track.id))return;
  m_aiTopTimer.start(0);
}
QString AppController::aiTopCacheStatus() const {return m_aiService->topCacheStatus();}
void AppController::clearAiTopCache(){
  m_aiTopTimer.stop();++m_aiTopGeneration;m_aiTopManual=false;
  m_aiTopIndex=m_playbackController->currentTrack().artists.size();
  m_aiTopPrefetchKey.clear();m_aiTopPrefetchIndex=0;
  m_aiService->clearTopCache();
}
QString AppController::aiTopStatus() const {
  const auto track=m_playbackController->currentTrack();
  if(track.isLocal()||isLocalTrackId(track.id)||track.artists.isEmpty())return QStringLiteral("iimuzyka.top: нет онлайн-исполнителя");
  QStringList states;
  if(m_aiTopTimer.isActive())states << QStringLiteral("iimuzyka.top: проверка запланирована (%1/%2 текущих исполнителей)").arg(qMin(m_aiTopIndex,qMin<qsizetype>(track.artists.size(),16))).arg(qMin<qsizetype>(track.artists.size(),16));
  for(qsizetype i=0;i<qMin<qsizetype>(track.artists.size(),16);++i){
    const auto &artist=track.artists.at(i);
    states << artist.name.left(256)+QStringLiteral(": ")+m_aiService->topStatus(artist.id,artist.name);
  }
  if(track.artists.size()>16)states << QStringLiteral("Показаны первые 16 исполнителей (лимит запросов)");
  return states.join(QLatin1Char('\n'));
}
bool AppController::aiTopMatched() const {
  const auto track=m_playbackController->currentTrack();
  if(track.isLocal()||isLocalTrackId(track.id))return false;
  for(qsizetype i=0;i<qMin<qsizetype>(track.artists.size(),16);++i){
    const auto &artist=track.artists.at(i);
    if(m_aiService->topMatched(artist.id,artist.name))return true;
  }
  return false;
}
bool AppController::aiTopUnconfirmed() const {
  const auto track=m_playbackController->currentTrack();
  if(track.isLocal()||isLocalTrackId(track.id))return false;
  for(qsizetype i=0;i<qMin<qsizetype>(track.artists.size(),16);++i){
    const auto &artist=track.artists.at(i);
    if(m_aiService->topUnconfirmed(artist.id,artist.name))return true;
  }
  return false;
}
void AppController::checkAiTopArtist() {
  const auto track=m_playbackController->currentTrack();
  if(track.isLocal()||isLocalTrackId(track.id)||track.artists.isEmpty()||m_aiTopManual)return;
  ++m_aiTopGeneration;m_aiTopIndex=0;m_aiTopManual=true;m_aiTopTimer.start(0);emit aiStatusChanged();
}
QString AppController::aiDatabaseStatus() const { return m_aiService->status(); }
QString AppController::aiFilterStats() const {
  return QStringLiteral("Уникальных кандидатов в текущем окне (до 20000): %1; совпадений: %2\nПропусков: %3; подтверждённых дизлайков: %4; ошибок: %5; ожидают ответа: %6")
      .arg(m_aiChecked.size()).arg(m_aiDetected.size()).arg(m_aiSkipped).arg(m_aiDislikeOk).arg(m_aiDislikeErrors).arg(m_aiDislikesPending.size());
}
QString AppController::manualAiArtists() const { return m_aiService->manualArtists(); }
void AppController::setManualAiArtists(const QString &ids) { m_aiService->setManualArtists(ids); }
void AppController::refreshAiDatabase() { m_aiService->refresh(); }

bool AppController::isTrackUncensored(const QString &trackId) const {
  return !m_censorService->replacementUrl(trackId).isEmpty();
}

int AppController::aiRevision() const {
  return m_aiRevision;
}

int AppController::censorRevision() const {
  return m_censorRevision;
}

void AppController::toggleAlbumLike() {
  const QString albumId = m_albumController->albumId();

  // почему-то accountReceived иногда приходит дважды — завёл баг
  if (m_accountUid.isEmpty() || albumId.isEmpty()) {
    return;
  }

  if (m_likesService->isAlbumLiked(albumId)) {
    m_likesService->removeAlbumLike(m_accountUid, albumId);
  } else {
    m_likesService->addAlbumLike(m_accountUid, albumId);
  }
}

void AppController::toggleArtistLike() {
  const QString artistId = m_artistController->artistId();

  if (m_accountUid.isEmpty() || artistId.isEmpty()) {
    return;
  }

  if (m_likesService->isArtistLiked(artistId)) {
    m_likesService->removeArtistLike(m_accountUid, artistId);
  } else {
    m_likesService->addArtistLike(m_accountUid, artistId);
  }
}

QString AppController::playbackSourceTitle() const {
  return m_queueService->sourceTitle();
}

QString AppController::playbackSourceType() const {
  return m_queueService->sourceType();
}

QString AppController::currentCodec() const {
  return m_playbackController->currentCodec();
}

QString AppController::currentAudioDetails() const {
  return m_playbackController->currentAudioDetails();
}

int AppController::currentBitrate() const {
  return m_playbackController->currentBitrate();
}

int AppController::queueCount() const {
  return m_queueService->count();
}

int AppController::queueCurrentIndex() const {
  return m_queueService->currentIndex();
}

QVariantMap AppController::queueTrackData(int index) const {
  QVariantMap result;

  const Track track =
      m_queueService->trackAt(index);

  if (track.id.isEmpty() || (m_hideAiTracks && isAiBlocked(track))) {
    return result;
  }

  result.insert("id", track.id);
  result.insert("title", track.title);
  result.insert("coverUri", track.coverUri);
  result.insert(
      "durationMs",
      static_cast<qlonglong>(track.durationMs));

  if (!track.artists.isEmpty()) {
    result.insert(
        "artist",
        track.artists.first().name);

    result.insert(
        "artistId",
        track.artists.first().id);
  } else {
    result.insert("artist", "");
    result.insert("artistId", "");
  }

  return result;
}

void AppController::selectQueuedTrack(int index) {
  const Track track = m_queueService->trackAt(index);
  if (track.id.isEmpty()) return;
  if (m_queueService->sourceType() == "station") m_stationsController->reportStationSkip();
  if (m_queueService->sourceType() == "myWave") m_personalController->skipMyWaveTrack();
  m_playbackController->playQueueAt(index);
}

SearchModel *AppController::searchModel() const {
  return m_searchController->model();
}

SearchArtistsModel *AppController::searchArtistsModel() const {
  return m_searchController->artistsModel();
}

SearchAlbumsModel *AppController::searchAlbumsModel() const {
  return m_searchController->albumsModel();
}

SearchPlaylistsModel *AppController::searchPlaylistsModel() const {
  return m_searchController->playlistsModel();
}

SearchController *AppController::searchController() const {
  return m_searchController;
}

SimilarTracksModel *AppController::similarTracksModel() const {
  return m_similarTracksModel;
}

MyWaveModel *AppController::myWaveModel() const {
  return m_personalController->myWaveModel();
}

PersonalPlaylistsModel *AppController::personalPlaylistsModel() const {
  return m_personalController->personalPlaylistsModel();
}

PlaylistModel *AppController::playlistModel() const {
  return m_libraryController->playlistModel();
}

RecentListeningModel *AppController::recentListeningModel() const {
  return m_personalController->recentListeningModel();
}

AlbumController *AppController::albumController() const {
   return m_albumController;
 }

ArtistController *AppController::artistController() const {
   return m_artistController;
 }

PersonalController *AppController::personalController() const {
   return m_personalController;
 }

GenreController *AppController::genreController() const {
return m_genreController;
}

StationsController *AppController::stationsController() const {
  return m_stationsController;
}

LyricsController *AppController::lyricsController() const {
  return m_lyricsController;
}

ThemeController *AppController::themeController() const {
  return m_themeController;
}

UpdateController *AppController::updateController() const {
  return m_updateController;
}

CrashReporter *AppController::crashReporter() const {
  return m_crashReporter;
}

PreloadController *AppController::preloadController() const {
  return m_preloadController;
}

PlaybackSettingsController *AppController::playbackSettingsController() const {
  return m_playbackSettingsController;
}

AccentController *AppController::accentController() const {
  return m_accentController;
}

AudioQualityController *AppController::audioQualityController() const {
  return m_audioQualityController;
}

StatsController *AppController::statsController() const {
  return m_statsController;
}

bool AppController::isSearching() const {
  return m_searchController->isSearching();
}

bool AppController::mediaKeysAvailable() const {
#ifdef Q_OS_WIN
  return true;
#else
  return false;
#endif
}
bool AppController::mediaKeysEnabled() const {
  const auto *controls = m_playbackController->systemMediaControls();
  return mediaKeysAvailable() && controls && controls->isEnabled();
}
void AppController::setMediaKeysEnabled(bool enabled) {
  if (!mediaKeysAvailable() || enabled == mediaKeysEnabled()) return;
  auto *controls = m_playbackController->systemMediaControls();
  if (!controls) return;
  controls->setEnabled(enabled);
  QSettings().setValue("playback/mediaKeysEnabled", enabled);
  emit mediaKeysEnabledChanged();
}

bool AppController::isPlaying() const {
  return m_playerService->isPlaying();
}

bool AppController::isLoadingMyWave() const {
  return m_personalController->isLoadingMyWave();
}

bool AppController::isLoadingMoreMyWave() const {
  return m_personalController->isLoadingMoreMyWave();
}

bool AppController::isLoadingRecommendations() const {
  return m_personalController->isLoadingRecommendations();
}

bool AppController::isLoadingPlaylist() const {
  return m_libraryController->isLoadingPlaylist();
}

bool AppController::isLoadingAlbum() const {
  return m_albumController->isLoading();
}

bool AppController::isLoadingArtist() const {
  return m_artistController->isLoading();
}

QString AppController::currentPlaylistTitle() const {
  return m_libraryController->currentPlaylistTitle();
}

QString AppController::currentPlaylistCoverUri() const {
  return m_libraryController->currentPlaylistCoverUri();
}

int AppController::currentPlaylistTrackCount() const {
  return m_libraryController->currentPlaylistTrackCount();
}

int AppController::currentPlaylistKind() const {
  return m_libraryController->currentPlaylistKind();
}

QVariantList AppController::similarPlaylists() const {
  return m_libraryController->similarPlaylists();
}

QVariantList AppController::podcasts() const {
  return m_personalController->podcasts();
}

QString AppController::currentAlbumTitle() const {
  return m_albumController->albumTitle();
}

int AppController::currentAlbumTrackCount() const {
  return m_albumController->albumTrackCount();
}

QString AppController::currentAlbumCoverUri() const {
  return m_albumController->albumCoverUri();
}

bool AppController::currentAlbumLiked() const {
  const QString albumId =
      m_albumController->albumId();

  if (albumId.isEmpty()) {
    return false;
  }

  return m_likesService->isAlbumLiked(albumId);
}

QString AppController::currentArtistName() const {
  return m_artistController->artistName();
}

QString AppController::accountName() const {
  return m_accountName;
}

QString AppController::currentArtistCoverUri() const {
  return m_artistController->artistCoverUri();
}

QString AppController::currentArtistGenres() const {
  return m_artistController->artistGenres();
}

int AppController::currentArtistTrackCount() const {
  return m_artistController->artistModel()->count();
}

bool AppController::currentArtistLiked() const {
  const QString artistId =
      m_artistController->artistId();

  if (artistId.isEmpty()) {
    return false;
  }

  return m_likesService->isArtistLiked(artistId);
}

QString AppController::currentLocalTrackPath() const {
  const auto track=m_playbackController->currentTrack();
  return track.localCuePath.isEmpty()?track.localPath:track.localCuePath;
}

QString AppController::currentLocalTrackKey() const {
  const auto track=m_playbackController->currentTrack();
  return track.isLocal()?track.id:QString();
}

bool AppController::currentTrackLocal() const {
  return m_playbackController->currentTrack().isLocal();
}

QString AppController::currentTrackId() const {
  const auto track = m_playbackController->currentTrack();
  return track.isLocal() ? QString() : track.id;
}

bool AppController::currentTrackLiked() const {
  const QString trackId =
      currentTrackId();

  if (trackId.isEmpty()) {
    return false;
  }

  return m_likesService->isLiked(trackId);
}

QString AppController::currentTrackTitle() const {
  return m_playbackController->currentTrack().title;
}

QString AppController::currentTrackArtist() const {
  const Track track =
      m_playbackController->currentTrack();

  return track.artists.isEmpty()
             ? QString()
             : track.artists.first().name;
}

QString AppController::currentTrackArtistId() const {
  const Track track =
      m_playbackController->currentTrack();

  return track.artists.isEmpty()
             ? QString()
             : track.artists.first().id;
}

QVariantList AppController::currentTrackArtists() const {
  return artistsToVariantList(m_playbackController->currentTrack().artists);
}

QString AppController::currentTrackAlbumTitle() const {
  const Track track =
      m_playbackController->currentTrack();

  return track.albums.isEmpty()
             ? QString()
             : track.albums.first().title;
}

QString AppController::currentTrackAlbumId() const {
  const Track track =
      m_playbackController->currentTrack();

  return track.albums.isEmpty()
             ? QString()
             : track.albums.first().id;
}

void AppController::copyTrack(const QString &title,
                              const QString &artist) {
  if (title.trimmed().isEmpty()) {
    return;
  }

  QString text;

  if (artist.trimmed().isEmpty()) {
    text = title.trimmed();
  } else {
    text = artist.trimmed() + " - " + title.trimmed();
  }

  QGuiApplication::clipboard()->setText(text);

  emit statusChanged(
      QStringLiteral("Скопировано: %1").arg(text));
}

QString AppController::currentTrackCoverUri() const {
  return m_playbackController->currentTrack().coverUri;
}

void AppController::downloadCurrentTrack() {
  const Track track =
      m_playbackController->currentTrack();

  if (track.isLocal()) { emit statusChanged(tr("Файл уже находится на диске")); return; }
  if (track.id.isEmpty()) {
    emit statusChanged("Нет трека для скачивания");
    return;
  }

  m_downloadService->downloadCurrentTrack(track);
}

void AppController::downloadTrack(const QString &trackId, const QString &title,
                                  const QString &artist, const QString &album,
                                  const QString &coverUri, int durationMs) {
  const QString id = trackId.trimmed();

  if (isLocalTrackId(id)) return;
  if (id.isEmpty()) {
    emit statusChanged("Нет трека для скачивания");
    return;
  }

  Track track;
  track.id = id;
  track.title = title;
  track.coverUri = coverUri;
  track.durationMs = durationMs;

  if (!artist.trimmed().isEmpty()) {
    Artist trackArtist;
    trackArtist.name = artist.trimmed();
    track.artists.append(trackArtist);
  }

  if (!album.trimmed().isEmpty()) {
    Album trackAlbum;
    trackAlbum.title = album.trimmed();
    track.albums.append(trackAlbum);
  }

  m_downloadService->downloadCurrentTrack(track);
}

DownloadService *AppController::downloadService() const {
  return m_downloadService;
}

qint64 AppController::position() const {
  if (m_playbackController->pendingPosition() >= 0) return m_playbackController->pendingPosition();
  return m_playerService->position();
}

qint64 AppController::duration() const {
  if (m_playbackController->pendingPosition() >= 0) return m_playbackController->currentTrack().durationMs;
  return m_playerService->duration();
}

PlaybackController::PlaybackState AppController::playbackState() const {
  return m_playbackController->state();
}

int AppController::repeatMode() const {
  return static_cast<int>(
      m_playbackController->repeatMode());
}

bool AppController::shuffleEnabled() const {
  return m_playbackController->shuffleEnabled();
}

float AppController::volume() const {
  return m_playerService->volume();
}

void AppController::toggleVolumeSilence() { m_playerService->toggleVolumeSilence(); }

void AppController::setVolume(float volume) {
  m_playerService->setVolume(volume);
}

void AppController::loadGenres() {
  m_genreController->loadGenres();
}
void AppController::setMiniMeterWindow(QWindow *window, bool enabled) {
  if (m_meterWindow.data() != window) {
    if (m_meterWindow) m_meterWindow->removeEventFilter(this);
    disconnect(m_meterWindowDestroyed);
    m_meterWindow=window;
    if (window) {
      window->installEventFilter(this);
      m_meterWindowDestroyed=connect(window,&QObject::destroyed,this,[this]{
        m_meterWindow=nullptr; m_miniMeterRequested=false; updateMiniMeterRendering();
      });
    }
  }
  m_miniMeterRequested=enabled && window;
  updateMiniMeterRendering();
}
void AppController::updateMiniMeterRendering() {
  const bool active=m_miniMeterRequested && m_meterWindow && m_meterWindow->isVisible()
      && m_meterWindow->visibility()!=QWindow::Minimized && m_meterWindow->isExposed();
  if (active==m_miniMeterRendering) return;
  m_miniMeterRendering=active;
  m_playerService->setMeterEnabled(active);
  emit miniMeterRenderingChanged();
}
bool AppController::eventFilter(QObject *watched,QEvent *event) {
  if (watched==m_meterWindow.data()) {
    if (event->type()==QEvent::Hide || event->type()==QEvent::PlatformSurface) {
      if (event->type()==QEvent::Hide || static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        if (m_miniMeterRendering) {
          m_miniMeterRendering=false; m_playerService->setMeterEnabled(false); emit miniMeterRenderingChanged();
        }
      }
    }
    if (event->type()==QEvent::Expose || event->type()==QEvent::Show || event->type()==QEvent::WindowStateChange)
      QMetaObject::invokeMethod(this,[this]{updateMiniMeterRendering();},Qt::QueuedConnection);
  }
  return QObject::eventFilter(watched,event);
}
QVariantList AppController::miniMeterLevels() const { return m_playerService->meterLevels(); }
bool AppController::miniMeterMixEstimated() const { return m_playerService->meterMixEstimated(); }

QRect AppController::miniWindowWorkArea(QWindow *window) const {
  auto *screen=window ? window->screen() : QGuiApplication::primaryScreen();
  return screen ? screen->availableGeometry() : QRect{};
}
