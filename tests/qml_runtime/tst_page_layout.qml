import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 1440; height: 900
    MainLayout { id: main; width: 1100; height: 596; controller: null; authController: null }
    ListModel { id: stationTracks }
    QtObject {
        id: fake
        property var stationsController: QtObject {
            property var tracksModel: stationTracks
            property bool stationLoading: true
            function selectStation(type, tag, title) {}
            function selectStationTrack(index) { fake.currentTrackId = stationTracks.get(index).trackId }
        }
        property string currentTrackId: "1"
        property int likesRevision: 0
        property int dislikesRevision: 0
        property int aiRevision: 0
        property int censorRevision: 0
        function isTrackLiked(id) { return false }
        function isTrackDisliked(id) { return false }
        function isAiTrackId(id) { return false }
        function isAiArtist(id) { return false }
        function isTrackUncensored(id) { return false }
        function aiContextReason(id, artist) { return "" }
        function isManualAiEntry(id, artist) { return false }
    }
    StationPage { id: station; width: 720; height: 480; controller: fake; stationTitle: "Волна исполнителя"; stationType: "artist"; stationTag: "12" }
    Item {
        id: expandedHost; width: 1100; height: 720
        ExpandedNowPlaying { id: expanded; controller: null }
    }
    NowPlayingBar { id: bar; width: 1100; height: 124; controller: null }
    QtObject {
        id: localFake
        property bool currentTrackLocal: true
        property bool playing: true
        property string currentLocalTrackPath: ""
        property string currentLocalTrackKey: ""
        property int chosen: -1
        property string chosenKey: ""
        function localMusicFolder() { return Qt.resolvedUrl(".") }
        function normalizedLocalMusicFolder(url) { return url }
        function rememberLocalMusicFolder(url) {}
        function localCueTracks(folder, path) {
            let rows=[]
            for (let i=0; i<30; ++i) rows.push({key: "local:"+i, title: "Дорожка "+(i+1), artist: "Исполнитель", durationMs: 180000})
            return {error: "", tracks: rows}
        }
        function playLocalCueTrack(folder, path, index, key) { chosen=index; chosenKey=key; currentLocalTrackKey=key }
    }
    LocalMusicPage { id: localPage; width: 720; height: 480; controller: localFake }
    TestCase {
        name: "PageLayout"
        when: windowShown
        function cleanup() { AppTheme.dark = false }
        function inside(child, parent) {
            if (!child || !parent) return false
            const p = child.mapToItem(parent, 0, 0)
            return p.x >= -1 && p.y >= -1 && p.x + child.width <= parent.width + 1 && p.y + child.height <= parent.height + 1
        }
        function checkPage(loader, view) {
            tryCompare(loader, "status", Loader.Ready)
            verify(loader.item !== null)
            tryVerify(function() {
                return loader.width > 0 && loader.height > 0 &&
                    Math.abs(loader.item.width - loader.width) < 1 &&
                    Math.abs(loader.item.height - loader.height) < 1 &&
                    inside(view, main)
            }, 2000, "Page must have a positive, bounded viewport: " + loader.source)
            if (loader.item.fillHeight) {
                tryCompare(loader, "height", view.height)
                compare(view.contentHeight, view.height)
                verify(!view.interactive)
            } else {
                verify(view.interactive)
                verify(view.contentHeight >= loader.height)
            }
        }
        function test_navigation() {
            const nav = findChild(main, "pageNavigation")
            const view = findChild(main, "pageViewport")
            const loader = findChild(main, "pageLoader")
            verify(nav && view && loader)
            const sections = ["home", "search", "wave", "releases", "genres", "stations", "podcasts", "playlists", "sport", "liked", "stats", "localMusic", "settings", "library"]
            for (const dark of [false, true]) {
                AppTheme.dark = dark
                for (const size of [[1100,720], [1440,900], [1920,1080]]) {
                    main.width = size[0]; main.height = size[1] - 124
                    for (const section of sections) {
                        nav.selectSection(section)
                        checkPage(loader, view)
                        if (section === "settings") {
                            const settings = findChild(loader.item, "settingsViewport")
                            verify(settings && settings.clip)
                            for (let tab = 0; tab < 7; ++tab) {
                                loader.item.settingsTab = tab
                                tryVerify(function() { return settings.height > 0 && inside(settings, loader.item) })
                            }
                        }
                    }
                    nav.selectSection("home")
                    nav.openStationPage("artist", "12", "Волна исполнителя")
                    checkPage(loader, view)
                    nav.goBack(); checkPage(loader, view)
                    nav.openArtistPage("12"); checkPage(loader, view)
                    nav.goBack(); checkPage(loader, view)
                    nav.openAlbumPage("12"); checkPage(loader, view)
                    nav.goBack(); checkPage(loader, view)
                    nav.openPlaylistPage(); checkPage(loader, view)
                    nav.goBack(); checkPage(loader, view)
                    nav.openGenrePage("12", "Жанр", "", ""); checkPage(loader, view)
                }
            }
        }
        function test_station_populated() {
            stationTracks.clear()
            const list = findChild(station, "stationTrackList")
            verify(list && list.clip)
            tryCompare(list, "count", 0)
            verify(list.height > 64)
            for (let i = 1; i <= 30; ++i)
                stationTracks.append({trackId: String(i), title: "Трек " + i, artist: "Исполнитель", artistId: "12", artists: [], album: "Альбом", albumId: "", coverUri: "", durationMs: 180000})
            fake.stationsController.stationLoading = false
            tryCompare(list, "count", 30)
            list.suspendFollowing()
            for (const h of [480, 340, 620]) {
                station.height = h
                tryVerify(function() { return inside(list, station) && list.height > 64 })
                list.positionViewAtEnd()
                tryVerify(function() {
                    const last = list.itemAtIndex(29)
                    return last && inside(last, list)
                })
            }
            fake.currentTrackId = "26"
            tryVerify(function() { return inside(list.itemAtIndex(25), list) })
        }
        function test_local_cue_list() {
            localPage.openCue("album.cue")
            const list=findChild(localPage,"localCueTrackList")
            const files=findChild(localPage,"localTrackList")
            verify(list && files && list.clip)
            tryCompare(list,"count",30)
            verify(list.visible && !files.visible)
            for (const dark of [false,true]) {
                AppTheme.dark=dark
                for (const height of [340,480,620]) {
                    localPage.height=height
                    localPage.playCueAt(26)
                    compare(localFake.chosen,26)
                    compare(localFake.chosenKey,"local:26")
                    tryVerify(function() { return inside(list,localPage) && list.height>64 && inside(list.itemAtIndex(26),list) })
                    localFake.currentLocalTrackKey="local:0"
                    tryVerify(function() { return inside(list.itemAtIndex(0),list) })
                }
            }
            localPage.closeCue()
            verify(files.visible && !list.visible)
        }
        function test_player_bounds() {
            const row = findChild(expanded, "expandedMainRow")
            const left = findChild(expanded, "expandedPlayerPanel")
            const right = findChild(expanded, "expandedQueuePanel")
            const controls = findChild(expanded, "expandedControls")
            const download = findChild(expanded, "expandedDownloadRow")
            const track = findChild(bar, "bottomTrackInfo")
            const transport = findChild(bar, "bottomTransport")
            const actions = findChild(bar, "bottomRightControls")
            for (const size of [[1100,720], [1440,900], [1920,1080]]) {
                expandedHost.width = size[0]; expandedHost.height = size[1]
                bar.width = size[0]
                tryVerify(function() { return inside(left, row) && inside(right, row) && inside(controls, left) && inside(download, left) })
                tryVerify(function() { return inside(track, bar) && inside(transport, bar) && inside(actions, bar) })
            }
        }
    }
}
