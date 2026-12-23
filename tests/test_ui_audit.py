"""Source inventory and invariants, not a Qt runtime or rendering test."""
from pathlib import Path
import re
import unittest
from qml_source_scope import production_qml_files
from qml_binding_check import duplicate_bindings

ROOT = Path(__file__).resolve().parents[1]

def read(name):
    return (ROOT / name).read_text(encoding='utf-8')

class UiAudit(unittest.TestCase):
    def test_page_scroll_contract(self):
        nav = read('qml/Layout/NavigationController.qml')
        for page in set(re.findall(r'\.\./Pages/([^"\n]+\.qml)', nav)):
            self.assertRegex(read('qml/Pages/' + page), r'readonly property bool fillHeight: (true|false)', page)
        layout = read('qml/Layout/MainLayout.qml')
        self.assertIn('interactive: !pageOwnsScroll', layout)
        self.assertIn('contentHeight: pageOwnsScroll ? height', layout)
        self.assertIn('anchors.bottom: nowPlayingBar.top', read('Main.qml'))

    def test_station_uses_available_height(self):
        station = read('qml/Pages/StationPage.qml')
        self.assertIn('readonly property bool fillHeight: true', station)
        self.assertIn('root.height - root.headerHeight - content.spacing', station)
        self.assertNotIn('trackList.implicitHeight', station)
        self.assertIn('objectName: "stationTrackList"', station)

    def test_expanded_columns_reserve_spacing(self):
        player = read('qml/Components/ExpandedNowPlaying.qml')
        self.assertIn('(mainRow.width - mainRow.spacing) * 0.58', player)
        self.assertIn('mainRow.width - playerPanel.width - mainRow.spacing', player)

    def test_top_directory_bounded_current_track_queue(self):
        controller = read('src/Core/AppController.cpp')
        timer = controller.split('connect(&m_aiTopTimer',1)[1].split('// Скрытие AI-треков',1)[0]
        self.assertIn('track.artists.at(m_aiTopIndex)', timer)
        self.assertIn('qMin<qsizetype>(track.artists.size(),16)', timer)
        self.assertIn('generation!=m_aiTopGeneration', timer)
        self.assertIn('m_aiTopTimer.start(m_aiService->topRetryDelayMs())', timer)
        manual = controller.split('void AppController::checkAiTopArtist()',1)[1].split('QString AppController::aiDatabaseStatus',1)[0]
        self.assertIn('m_aiTopManual=true;m_aiTopTimer.start(0)', manual)
        self.assertIn('track.isLocal()', manual)
        self.assertIn('m_topResults.size()>=1024', read('src/Yandex/Catalog/AiService.cpp'))

    def test_top_directory_persistent_cache_and_precheck(self):
        service = read('src/Yandex/Catalog/AiService.cpp')
        cache = read('src/Yandex/Catalog/AiTopCache.h')
        controller = read('src/Core/AppController.cpp')
        self.assertIn('settings.value("content/aiTopPrefetch",false)', service)
        self.assertIn('if(it->matched&&AiTopCache::fresh(it->checkedAt,now))', service)
        self.assertIn('QSaveFile file(path)', cache)
        self.assertIn('out.swap(entries)', cache)
        self.assertIn('epoch!=m_topEpoch||m_topReply.data()!=reply', service)
        self.assertIn('if(http==429||http==503)', service)
        self.assertIn('m_topBackoff.elapsed()<m_topBackoffMs', service)
        self.assertIn('m_aiService->topAutoEnabled()&&m_aiService->topPrefetchEnabled()', controller)
        self.assertIn('qMin<qsizetype>(next.artists.size(),4)', controller)
        self.assertIn('++m_aiTopPrefetchIndex', controller)
        self.assertIn('!next.isLocal()&&!isLocalTrackId(next.id)', controller)
        self.assertIn('m_topResults.clear();m_topExpiry.stop()', service)
        self.assertIn('clearAiTopCache()', read('qml/Pages/SettingsPage.qml'))

    def test_retry_after_uses_uniform_integer_types(self):
        cache = read("src/Yandex/Catalog/AiTopCache.h")
        self.assertIn("#include <algorithm>", cache)
        self.assertIn("std::clamp(seconds, qint64{5}, qint64{86400})", cache)
        self.assertNotIn("qBound<qint64>", cache)

    def test_registered_source_inventory(self):
        cmake = read('CMakeLists.txt')
        registered = re.findall(r'"\$\{YAMUSIC_QML_ROOT\}/([^"\n]+\.qml)"', cmake)
        sources = {p.relative_to(ROOT / 'qml').as_posix() for p in (ROOT / 'qml').rglob('*.qml')}
        self.assertEqual(set(registered), sources)
        self.assertIn('"${YAMUSIC_ROOT}/Main.qml"', cmake)
        navigation = read('qml/Layout/NavigationController.qml')
        sidebar = read('qml/Components/Sidebar.qml')
        for section in re.findall(r'section: "(\w+)"', sidebar):
            self.assertIn(f'case "{section}":', navigation)
        for page in re.findall(r'\.\./Pages/([^"\n]+\.qml)', navigation):
            self.assertIn('Pages/' + page, sources)

    def test_shared_controls(self):
        for native, modern in [('TextField','ModernTextField'), ('Slider','ModernSlider'), ('Dialog','ModernDialog'), ('Menu','ModernMenu'), ('MenuItem','ModernMenuItem')]:
            component = ROOT / f'qml/Components/{modern}.qml'
            for path in production_qml_files(ROOT):
                if path == component:
                    continue
                self.assertIsNone(re.search(rf'\b{native}\s*\{{', path.read_text(encoding='utf-8')), str(path))
            self.assertIn('AppTheme.', component.read_text(encoding='utf-8'))
            cmake = read('CMakeLists.txt')
            self.assertIn(f'Components/{modern}.qml', cmake)
            self.assertIn('foreach(_file IN LISTS YAMUSIC_QML_FILES)', cmake)
            self.assertIn('configure_file("${_file}" "${_qml_test_import}/YaMusic/${_rel}" COPYONLY)', cmake)

    def test_rename_wiring(self):
        card = read('qml/Home/PersonalPlaylistsSection.qml')
        page = read('qml/Pages/PlaylistPage.qml')
        dialog = read('qml/Components/RenamePlaylistDialog.qml')
        self.assertIn('renamePlaylist(uid, kind, renameDialog.requestedName)', card)
        self.assertIn('renameCurrentPlaylist(renameDialog.requestedName)', page)
        self.assertNotIn('playlistCard.renameDialog', card)
        self.assertNotIn('playlistCard.cardMenu', card)
        self.assertIn('nameField.text.trim()', dialog)
        self.assertIn('nameField.text = root.newName', dialog)
        self.assertNotIn('text: "Слушать"', card)
        self.assertIn('visible: !playlistCard.isAlbumCard', card)
        self.assertIn('root.requestedName.length > 0', dialog)

    def test_track_titles_are_plain_text(self):
        for name in ['NowPlayingBar', 'ExpandedNowPlaying', 'MiniPlayer']:
            text = read(f'qml/Components/{name}.qml')
            self.assertRegex(text, r'textFormat: Text\.PlainText\s+(?:width: parent\.width\s+)?text: root\.hasTrack\s*\? (?:String\()?root\.controller\.currentTrackTitle', name)

    def test_no_duplicate_explicit_bindings(self):
        paths = list(production_qml_files(ROOT))
        paths += sorted((ROOT / 'tests/qml_runtime').glob('*.qml'))
        errors = []
        for path in paths:
            for name, first, second in duplicate_bindings(path.read_text(encoding='utf-8')):
                errors.append(f'{path.relative_to(ROOT)}:{second}: duplicate {name} (first at {first})')
        self.assertFalse(errors, '\n' + '\n'.join(errors))

    def test_duplicate_binding_checker(self):
        original = "Text {\n    textFormat: Text.PlainText\n    width: parent.width\n    textFormat: Text.PlainText\n}"
        self.assertEqual(duplicate_bindings(original), [('textFormat', 2, 4)])
        self.assertEqual(duplicate_bindings('Text { text: "a"; text: "b" }'), [('text', 1, 1)])
        self.assertEqual(duplicate_bindings('Rectangle {\n    property int value: 1\n    value: 2\n}'), [('value', 2, 3)])
        self.assertEqual(duplicate_bindings('''Item {
    Text { text: "{ text: false }" }
    Text { text: "different" }
    // width: 3
    /* width: 4 */
    width: 5
    Component.onCompleted: {
        const object = { text: "a" }
        const other = { text: "b" }
    }
}'''), [])

    def test_compact_top_navigation(self):
        layout = read('qml/Layout/MainLayout.qml')
        bar = read('qml/Layout/TopBar.qml')
        self.assertIn('topBarHeight: root.canGoBack ? topBar.barHeight : 0', layout)
        self.assertRegex(layout, r'height: root\.topBarHeight\s+visible: root\.canGoBack')
        self.assertIn('anchors.top: topBar.bottom', layout)
        self.assertIn('anchors.topMargin: 8', layout)
        self.assertIn('barHeight: 40', bar)
        self.assertIn('onClicked: root.backRequested()', bar)
        self.assertIn('onBackRequested: navigationController.goBack()', layout)

    def test_wave_viewport_and_follow_contract(self):
        wave = read('qml/MyWave/MyWaveSection.qml')
        layout = read('qml/Layout/MainLayout.qml')
        self.assertIn('root.height - 2 * root.verticalMargin', wave)
        self.assertIn('FollowTrackList {', wave)
        shared = read('qml/Components/FollowTrackList.qml')
        self.assertIn('positionViewAtIndex(i, ListView.Center)', shared)
        self.assertIn('view.model.indexOfTrack(view.followKey)', shared)
        self.assertIn('onMovementStarted: suspendFollowing()', shared)
        self.assertIn('String(root.controller.currentTrackId || "") === root.trackId', read('qml/Components/TrackRow.qml'))
        self.assertIn('showLike: true', wave)
        self.assertIn('interactive: !pageOwnsScroll', layout)
        self.assertIn('clip: true', read('Main.qml'))

    def test_all_playable_lists_use_shared_follow(self):
        for path in ('Home/PlaylistView.qml', 'MyWave/MyWaveSection.qml', 'Pages/AlbumPage.qml',
                     'Pages/ArtistPage.qml', 'Pages/GenrePage.qml', 'Pages/LibraryPage.qml',
                     'Pages/SearchPage.qml', 'Pages/StationPage.qml', 'Pages/LocalMusicPage.qml'):
            self.assertIn('FollowTrackList {', read('qml/' + path), path)
        base = read('src/Yandex/Catalog/TrackListModelBase.cpp')
        self.assertIn('int TrackListModelBase::indexOfTrack', base)
        self.assertIn('m_tracks.at(i).id == trackId', base)
        follow = read('qml/Components/FollowTrackList.qml')
        self.assertIn('function onModelReset()', follow)
        self.assertIn('item.mapToItem(outer.contentItem', follow)
        self.assertIn('view.resumeOnTrackChange', follow)
        self.assertIn('trackFollowViewport: !pageOwnsScroll', read('qml/Layout/MainLayout.qml'))
        self.assertIn('trackFollowViewport: true', read('qml/Pages/LibraryPage.qml'))
        self.assertIn('currentLocalTrackPath', read('qml/Pages/LocalMusicPage.qml'))
        self.assertIn('return track.isLocal() ? QString() : track.id;', read('src/Core/AppController.cpp'))

    def test_rating_binding_and_confirmation_contract(self):
        row = read('qml/Components/TrackRow.qml')
        service = read('src/Yandex/Personal/LikesService.cpp')
        controller = read('src/Core/AppController.cpp')
        self.assertIn('root.controller.likesRevision', row)
        self.assertIn('root.controller.isTrackLiked(root.trackId)', row)
        self.assertIn('liked: root.liked', row)
        self.assertIn('LikesService::likesLoaded', controller)
        self.assertIn('m_ratingRequests.contains(id)', service)
        self.assertIn('epoch != m_ratingEpoch', service)
        self.assertIn('m_likeChangesDuringLoad', service)
        self.assertIn('m_dislikeChangesDuringLoad', service)
        self.assertIn('!DislikeConfirmation::accepted(*body)', service)
        self.assertIn('ratingPending(id)', controller)

    def test_release_audio_copy(self):
        for name in ['SettingsPage', 'HelpContent']:
            text = read(f'qml/Pages/{name}.qml')
            self.assertNotRegex(text.lower(), r'эксперимент|experimental')
        settings = read('qml/Pages/SettingsPage.qml')
        self.assertIn('Bit-perfect до ЦАП требует проверки', settings)
        self.assertIn('Нет автоматического перехода в Shared', settings)

    def test_yandex_ai_probe_is_diagnostic(self):
        settings = read('qml/Pages/SettingsPage.qml')
        controller = read('src/Core/AppController.cpp')
        client = read('src/Yandex/YandexClient.cpp')
        self.assertIn('controller.probeCurrentYandexAiLabel()', settings)
        self.assertIn('root.controller.clearAiProbeResult()', settings)
        self.assertIn('root.controller.aiYandexProbeDetails', settings)
        self.assertIn('!root.controller.currentTrackLocal', settings)
        self.assertIn('m_trackService->cancelAiLabelProbe()', controller)
        self.assertIn('recordAiEvent(QStringLiteral("Яндекс: диагностика full-info")', controller)
        self.assertIn('m_aiYandexProbeDetails = summary', controller)
        self.assertIn('QNetworkRequest::ManualRedirectPolicy', client)
        self.assertIn('AiLabelProbe::maxBytes, 10000', client)
        policy = controller.split('bool AppController::isAiTrack(const Track &track) const {', 1)[1].split('void AppController::notifyAiSourcesChanged()', 1)[0]
        self.assertNotIn('AiLabelProbe', policy)
        self.assertNotIn('m_aiYandexProbe', policy)

    def test_ai_badges_independent_of_skip_and_explain_source(self):
        for name in ('NowPlayingBar', 'MiniPlayer', 'ExpandedNowPlaying'):
            text = read(f'qml/Components/{name}.qml')
            self.assertIn('return root.controller.currentTrackIsAi()', text)
            self.assertIn('visible: root.currentTrackAi', text)
            self.assertIn('root.controller.currentAiReason()', text)
            self.assertNotIn('root.controller.skipAiTracks', text)
        self.assertIn('root.trackId.trim().toLowerCase().startsWith("local:")', read('qml/Components/TrackRow.qml'))

    def test_local_context_menu(self):
        menu = read('qml/Components/TrackContextMenu.qml')
        self.assertIn('!root.trackId.trim().toLowerCase().startsWith("local:")', menu)
        self.assertEqual(menu.count('enabled: root.onlineTrack'), 10)
        self.assertIn('visible: !subMenu || root.onlineTrack', menu)
        self.assertIn('setManualAiEntry(root.trackId, false, !marked)', menu)
        self.assertIn('setManualAiEntry(root.artistId, true, !marked)', menu)
        self.assertIn('root.controller.aiContextReason(root.trackId, root.artistId)', menu)
        self.assertIn('root.controller.copyTrack(root.trackTitle, root.artist)', menu)


    def test_ai_settings_quick_actions(self):
        settings = read('qml/Pages/SettingsPage.qml')
        self.assertIn('AiCurrentTrackActions {', settings)
        settings += read('qml/Components/AiCurrentTrackActions.qml')
        controller_h = read('src/Core/AppController.h')
        controller_cpp = read('src/Core/AppController.cpp')
        self.assertIn('text: qsTr("Отметить текущий трек")', settings)
        self.assertIn('text: qsTr("Снять отметку трека")', settings)
        self.assertIn('text: qsTr("Отметить основного исполнителя")', settings)
        self.assertIn('text: qsTr("Снять отметку исполнителя")', settings)
        self.assertIn('text: qsTr("Очистить журнал AI")', settings)
        self.assertIn('Q_INVOKABLE void clearAiProbeResult();', controller_h)
        self.assertIn('Q_INVOKABLE void clearAiEvents();', controller_h)
        self.assertIn('QString aiYandexProbeDetails() const { return m_aiYandexProbeDetails; }', controller_h)
        self.assertIn('void AppController::clearAiProbeResult()', controller_cpp)
        self.assertIn('void AppController::clearAiEvents()', controller_cpp)

    def test_expanded_catalog_preserves_preview_and_bounds_requests(self):
        service=read("src/Yandex/Catalog/ArtistService.cpp")
        self.assertIn('loadExpandedTracks(artistId, ArtistDetails{}, 0, generation,',service)
        self.assertNotIn('if (artist.tracks.isEmpty())',service)
        self.assertIn('artist.popularTrackCount = int(artist.tracks.size())',service)
        self.assertIn('trackLimit = 100',service)
        self.assertIn('pageLimit = 5',service)
        self.assertIn('query.addQueryItem("page-size", "100")',service)
        self.assertIn('seen.contains(track.id)',service)
        self.assertIn('done(artist);',service)
        self.assertIn('Популярные и другие треки',read("qml/Pages/ArtistPage.qml"))
    def test_artist_primary_tracks_do_not_wait_for_extras_or_navigate(self):
        service=read("src/Yandex/Catalog/ArtistService.cpp")
        self.assertIn('!*briefReady', service)
        self.assertIn('!*tracksReady', service)
        self.assertIn('emit artistReceived(*brief);', service)
        self.assertIn('emit artistExtrasReceived(*brief);', service)
        self.assertLess(service.index('loadExpandedTracks(artistId, ArtistDetails{}'),service.index('const auto infoPath'))
        controller=read("src/Core/ArtistController.cpp")
        extras=controller.split('&ArtistService::artistExtrasReceived, this,',1)[1].split('&ArtistService::artistLoadFailed',1)[0]
        self.assertNotIn('setArtist(',extras)
        self.assertIn('artist.requestedId != m_requestedArtistId',extras)
        self.assertIn('m_loading && artistId == m_requestedArtistId',controller)
        app=read("src/Core/AppController.cpp")
        branch=app.split('} else if (sourceType == "artist") {',1)[1].split('} else if (sourceType == "album") {',1)[0]
        self.assertNotIn('loadArtist(',branch)
        self.assertIn('return;',branch)
        self.assertIn('m_artistController->handleArtistRadioExhausted();',app)
        self.assertIn('неполный список',read('qml/Pages/ArtistPage.qml'))
    def test_artist_albums_order_and_early_reply(self):
        controller=read("src/Core/ArtistController.cpp")
        self.assertIn('if (artistId == m_requestedArtistId)',controller)
        self.assertIn('if (!m_fullAlbumsReceived)',controller)
        self.assertIn('m_fullAlbumsReceived = false;',controller)
        self.assertIn('std::stable_sort(filtered.begin(), filtered.end()',controller)
        self.assertIn('std::max(0, a.year) > std::max(0, b.year)',controller)
        self.assertNotIn('std::stable_sort(m_allAlbums',controller)
        self.assertIn('m_radioService->loadArtistAlbums(id, true)',controller)
        self.assertIn('query.addQueryItem("sort-by", ratingOrder ? "rating" : "year")',read('src/Yandex/Catalog/ArtistService.cpp'))

if __name__ == '__main__':
    unittest.main(verbosity=2)
