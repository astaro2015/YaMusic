import QtQuick
import QtTest
import YaMusic 1.0

Item {
    width: 1100; height: 600
    QtObject {
        id: fake
        property string currentTrackTitle: "Cover hold test"
        property string currentTrackId: "123"
        property string currentTrackArtist: ""
        property string currentTrackArtistId: ""
        property var currentTrackArtists: []
        property string currentTrackAlbumId: ""
        property string currentTrackAlbumTitle: ""
        property string currentTrackCoverUri: ""
        property bool currentTrackLocal: false
        property bool currentTrackLiked: false
        property bool playing: false
        property int playbackState: 3
        property real volume: 0.4
        property int position: 10000
        property int duration: 60000
        property int aiRevision: 0
        property int censorRevision: 0
        property int dislikesRevision: 0
        property bool aiTopMatched: false
        property bool aiTopUnconfirmed: false
        property string aiTopStatus: ""
        property string currentAudioDetails: ""
        property string currentCodec: ""
        property bool shuffleEnabled: false
        property int repeatMode: 0
        property var playbackSettingsController: null
        property var downloadService: null
        property var accentController: QtObject { property color playerAccent: "#8aadf4" }
        function currentTrackIsAi() { return false }
        function currentAiReason() { return "" }
        function isTrackDisliked(id) { return false }
        function isTrackUncensored(id) { return false }
        function isManualAiEntry(id, artist) { return false }
        function aiContextReason(id, artist) { return "" }
    }
    NowPlayingBar { id: bar; width: parent.width; anchors.bottom: parent.bottom; controller: fake }
    TestCase {
        name: "CoverHold"
        when: windowShown
        function test_ai_match_refreshes_during_same_track() {
            const badge = findChild(bar, "nowPlayingTopBadge")
            const unconfirmed = findChild(bar, "aiCheckUnconfirmedBadge")
            verify(badge && unconfirmed)
            fake.aiTopUnconfirmed = true
            compare(unconfirmed.text, "AI: не подтверждено")
            compare(unconfirmed.visible, true)
            compare(badge.visible, false)
            fake.aiTopMatched = true
            compare(badge.visible, true)
            compare(unconfirmed.visible, false)
            compare(fake.currentTrackId, "123")
            fake.aiTopMatched = false
            fake.aiTopUnconfirmed = false
            compare(badge.visible, false)
        }
        function test_press_and_release_outside() {
            const cover=findChild(bar,"nowPlayingCover")
            const area=findChild(bar,"coverHoldArea")
            const zoom=findChild(bar,"coverHoldZoom")
            verify(cover && area && zoom)
            cover.source=Qt.resolvedUrl("../../resources/YaMusic.png")
            tryCompare(cover,"status",Image.Ready)
            for (const width of [1100,1440]) {
                bar.width=width
                wait(30)
                const originalWidth=cover.width, originalHeight=cover.height
                mousePress(area,area.width/2,area.height/2,Qt.LeftButton)
                tryCompare(zoom,"visible",true)
                compare(zoom.width,originalWidth*3)
                compare(zoom.height,originalHeight*3)
                compare(cover.width,originalWidth)
                mouseMove(area,-20,-20)
                mouseRelease(area,-20,-20,Qt.LeftButton)
                tryCompare(zoom,"visible",false)
                compare(cover.height,originalHeight)
            }
            mousePress(area,area.width/2,area.height/2,Qt.LeftButton)
            tryCompare(zoom,"visible",true)
            bar.visible=false
            tryCompare(zoom,"visible",false)
            mouseRelease(area,0,0,Qt.LeftButton)
            bar.visible=true
        }
    }
}
