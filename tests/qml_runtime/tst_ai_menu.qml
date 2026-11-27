import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 520; height: 420
    QtObject {
        id: fake
        property int aiRevision: 0
        property bool trackMarked: false
        property bool artistMarked: false
        property int calls: 0
        property string lastId: ""
        property bool lastArtist: false
        function isManualAiEntry(id, artist) { return artist ? artistMarked : trackMarked }
        function setManualAiEntry(id, artist, blocked) {
            calls++
            lastId = id
            lastArtist = artist
            if (artist) artistMarked = blocked
            else trackMarked = blocked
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
        function init() {
            fake.trackMarked = false
            fake.artistMarked = false
            fake.calls = 0
            fake.aiRevision++
            menu.trackId = "155578379"
            menu.artistId = "123"
        }
        function cleanup() { menu.close() }
        function test_manual_actions() {
            const submenu = aiMenu()
            verify(submenu !== null)
            const track = submenu.itemAt(0)
            const artist = submenu.itemAt(1)
            verify(track.enabled && artist.enabled)
            // Signal dispatch and live binding test, not a platform mouse test.
            track.triggered()
            compare(fake.calls, 1)
            compare(fake.lastId, "155578379")
            compare(fake.lastArtist, false)
            compare(fake.trackMarked, true)
            verify(track.marked)
            track.triggered()
            compare(fake.trackMarked, false)
            artist.triggered()
            compare(fake.lastId, "123")
            compare(fake.lastArtist, true)
            compare(fake.artistMarked, true)
            verify(!track.marked)
        }
        function test_local_and_missing_artist() {
            const submenu = aiMenu()
            verify(submenu !== null)
            menu.artistId = ""
            verify(!submenu.itemAt(1).enabled)
            verify(submenu.itemAt(0).enabled)
            menu.trackId = "local:123"
            verify(!submenu.enabled)
            verify(!submenu.itemAt(0).enabled)
            verify(!submenu.itemAt(1).enabled)
        }
    }
}
