import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 520; height: 420
    QtObject {
        id: fake
        property int aiRevision: 0
        property var state: ({ track: false, artist: false })
        property string currentTrackId: "155578379"
        property string currentTrackArtistId: "123"
        property string currentTrackTitle: "Track"
        property string currentTrackArtist: "Artist"
        property bool currentTrackLocal: false
        function currentAiReason() { return aiContextReason(currentTrackId, currentTrackArtistId) }
        property int calls: 0
        property string lastId: ""
        property bool lastArtist: false
        function aiContextReason(id, artist) { return state.track ? "manual" : state.artist ? "artist" : "none" }
        function isManualAiEntry(id, artist) { return artist ? state.artist : state.track }
        function setManualAiEntry(id, artist, blocked) {
            calls++
            lastId = id
            lastArtist = artist
            if (artist) state.artist = blocked
            else state.track = blocked
            aiRevision++
        }
    }
    TrackContextMenu {
        id: menu
        parent: scene
        controller: fake
        trackId: "155578379"
        artistId: "123"
    }
    AiCurrentTrackActions { id: actions; controller: fake; width: scene.width }
    TestCase {
        name: "AiMenuContract"
        when: windowShown
        function aiMenu() {
            for (let i=0; i<menu.count; i++) {
                const item = menu.itemAt(i)
                if (item && item.subMenu) return item.subMenu
            }
            return null
        }
        function named(menu, name) {
            for (let i=0; i<menu.count; i++) {
                const item = menu.itemAt(i)
                if (item && item.objectName === name) return item
            }
            return null
        }
        function init() {
            fake.state.track = false
            fake.state.artist = false
            fake.calls = 0
            fake.aiRevision++
            fake.currentTrackId = "155578379"
            fake.currentTrackArtistId = "123"
            fake.currentTrackLocal = false
            menu.trackId = "155578379"
            menu.artistId = "123"
        }
        function cleanup() { menu.close() }
        function test_manual_actions() {
            const submenu = aiMenu()
            verify(submenu !== null)
            const track = named(submenu, "aiTrackAction")
            const artist = named(submenu, "aiArtistAction")
            const source = named(submenu, "aiSource")
            verify(track && artist && source)
            verify(!source.enabled)
            compare(source.text, "none")
            verify(track.enabled && artist.enabled)
            // Signal dispatch and live binding test, not a platform mouse test.
            track.triggered()
            compare(fake.calls, 1)
            compare(fake.lastId, "155578379")
            compare(fake.lastArtist, false)
            compare(fake.state.track, true)
            verify(track.marked)
            compare(source.text, "manual")
            track.triggered()
            compare(fake.state.track, false)
            artist.triggered()
            compare(fake.lastId, "123")
            compare(fake.lastArtist, true)
            compare(fake.state.artist, true)
            verify(!track.marked)
        }
        function test_same_track_revision() {
            const mark = findChild(actions, "aiMarkTrack")
            const unmark = findChild(actions, "aiUnmarkTrack")
            const markArtist = findChild(actions, "aiMarkArtist")
            const unmarkArtist = findChild(actions, "aiUnmarkArtist")
            const reason = findChild(actions, "aiCurrentReason")
            const source = named(aiMenu(), "aiSource")
            verify(mark && unmark && markArtist && unmarkArtist && reason && source)
            verify(mark.enabled && !unmark.enabled)
            compare(reason.text, "none")
            // No QML notify on a mutation inside the JS object. Only aiRevision changes.
            fake.setManualAiEntry("155578379", false, true)
            tryCompare(unmark, "enabled", true)
            verify(!mark.enabled)
            compare(reason.text, "manual")
            compare(source.text, "manual")
            unmark.clicked()
            tryCompare(mark, "enabled", true)
            verify(!unmark.enabled)
            compare(reason.text, "none")
            markArtist.clicked()
            tryCompare(unmarkArtist, "enabled", true)
            verify(!markArtist.enabled)
            compare(reason.text, "artist")
            compare(source.text, "artist")
            unmarkArtist.clicked()
            tryCompare(markArtist, "enabled", true)
            compare(reason.text, "none")
            compare(fake.currentTrackId, "155578379")
            fake.currentTrackLocal = true
            verify(!mark.enabled && !unmark.enabled && !markArtist.enabled && !unmarkArtist.enabled)
        }
        function test_local_and_missing_artist() {
            const submenu = aiMenu()
            verify(submenu !== null)
            menu.artistId = ""
            verify(!named(submenu, "aiArtistAction").enabled)
            verify(named(submenu, "aiTrackAction").enabled)
            menu.trackId = "local:123"
            verify(!submenu.enabled)
            verify(!named(submenu, "aiTrackAction").enabled)
            verify(!named(submenu, "aiArtistAction").enabled)
        }
    }
}
