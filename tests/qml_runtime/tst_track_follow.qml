import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 900; height: 620
    ListModel { id: tracks }
    QtObject {
        id: fake
        property var playlistModel: tracks
        property var libraryPlaylistsModel: null
        property string currentPlaylistTitle: "Громкие новинки: поп"
        property string currentPlaylistCoverUri: ""
        property int currentPlaylistTrackCount: tracks.count
        property int currentPlaylistKind: 1
        property bool loadingPlaylist: false
        property string currentTrackId: ""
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
        function selectPlaylistTrack(index) { currentTrackId = tracks.get(index).trackId }
    }
    Item {
        id: host
        width: 900; height: 500
        PlaylistPage { id: playlist; anchors.fill: parent; controller: fake }
    }
    Flickable {
        id: outer
        readonly property bool trackFollowViewport: true
        visible: false
        width: 600; height: 300
        contentWidth: width; contentHeight: 1100
        clip: true
        FollowTrackList {
            id: nested
            y: 450; width: 580; height: 400
            controller: fake
            model: tracks
            delegate: Rectangle { width: nested.width; height: 68 }
            spacing: 6
        }
    }
    TestCase {
        name: "AllTrackListsFollow"
        when: windowShown
        function row(id) { return {trackId: String(id), title: "Same title", artist: "Same artist", artistId: "12", artists: [], album: "Album", albumId: "", coverUri: "", durationMs: 180000} }
        function inside(item, viewport) {
            if (!item) return false
            const y = item.mapToItem(viewport, 0, 0).y
            return y >= -1 && y + item.height <= viewport.height + 1
        }
        function init() {
            outer.visible = false; host.visible = true; host.height = 500
            tracks.clear()
            for (let i = 1; i <= 80; ++i) tracks.append(row(i))
            fake.currentTrackId = "1"
            const list = findChild(playlist, "playlistTrackList")
            list.resumeFollowing()
            wait(0)
        }
        function test_playlist_playing_below_viewport() {
            const list = findChild(playlist, "playlistTrackList")
            verify(list && list.clip)
            fake.currentTrackId = "70"
            tryVerify(function() { return inside(list.itemAtIndex(69), list) })
            verify(list.itemAtIndex(69).highlighted)
            host.height = 390
            tryVerify(function() { return inside(list.itemAtIndex(69), list) && inside(list, host) })
            fake.currentTrackId = "80"
            tryVerify(function() { return inside(list.itemAtIndex(79), list) })
            list.suspendFollowing(); list.positionViewAtBeginning()
            wait(50); verify(list.atYBeginning)
            const button = findChild(list, "returnToPlayingTrack")
            verify(button.visible)
            button.clicked()
            tryVerify(function() { return inside(list.itemAtIndex(79), list) })
            list.suspendFollowing(); list.positionViewAtBeginning()
            fake.currentTrackId = "61"
            tryVerify(function() { return inside(list.itemAtIndex(60), list) })
            // Same count, same playing ID, changed row position.
            tracks.move(60, 2, 1)
            tryCompare(list, "playingIndex", 2)
            tryVerify(function() { return inside(list.itemAtIndex(2), list) })
            tracks.remove(2)
            tryCompare(list, "playingIndex", -1)
            fake.currentTrackId = "missing"
            compare(list.playingIndex, -1)
        }
        function test_outer_page_is_also_revealed() {
            host.visible = false; outer.visible = true
            outer.contentY = 0
            nested.resumeFollowing()
            fake.currentTrackId = "75"
            tryVerify(function() { const item = nested.itemAtIndex(74); return inside(item, nested) && inside(item, outer) })
            verify(outer.contentY > 0)
            outer.height = 220
            tryVerify(function() { const item = nested.itemAtIndex(74); return inside(item, nested) && inside(item, outer) })
        }
    }
}
