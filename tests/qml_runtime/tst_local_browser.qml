import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 900; height: 600
    QtObject {
        id: fake
        property bool currentTrackLocal: true
        property bool playing: true
        property string currentLocalTrackPath: ""
        property string currentLocalTrackKey: ""
        property int playCalls: 0
        function localMusicFolder() { return localBrowserRoot }
        function normalizedLocalMusicFolder(folder) { return localBrowserFixture.normalize(folder) }
        function rememberLocalMusicFolder(folder) {}
        function playLocalFiles(folder, paths, index) { playCalls++; currentLocalTrackPath = paths[index] }
        function localCueTracks(folder, path) {
            if (path === "missing.cue") return {error: "missing", tracks: []}
            let rows = []
            for (let i=0; i<80; ++i) rows.push({key: "local:"+i, title: "Track " + i, artist: "Artist", durationMs: 180000})
            return {error: "", tracks: rows}
        }
        function playLocalCueTrack(folder,path,index,key) { playCalls++; currentLocalTrackKey = key }
    }
    LocalMusicPage { id: page; width: parent.width; height: parent.height; controller: fake }
    TestCase {
        name: "LocalBrowserNavigationAndPlaying"
        when: windowShown
        function inside(item, list) {
            if (!item) return false
            const y = item.mapToItem(list, 0, 0).y
            return y >= -1 && y + item.height <= list.height + 1
        }
        function test_browser_history_and_follow() {
            const list = findChild(page,"localTrackList")
            tryCompare(list,"count",2)
            verify(page.navigate(localBrowserFirst))
            tryCompare(list,"count",80)
            tryVerify(function() { return page.canGoUp && list.headerItem && list.headerItem.visible })
            verify(page.canGoBack)
            verify(!page.canGoForward)
            // Actual side mouse event, not just direct navigation function.
            mouseClick(list, 30, 80, Qt.BackButton)
            tryCompare(page,"currentFolder",String(localBrowserRoot))
            tryCompare(list,"count",2)
            mouseClick(list, 30, 80, Qt.ForwardButton)
            tryCompare(page,"currentFolder",String(localBrowserFirst))
            tryCompare(list,"count",80)
            const before = fake.playCalls
            fake.currentLocalTrackPath = localBrowserLastFile
            tryVerify(function() { return list.playingIndex === 79 && inside(list.itemAtIndex(79),list) })
            const row = list.itemAtIndex(79)
            verify(row.playing)
            const marker = findChild(row,"localPlayingIndicator")
            verify(marker.visible)
            compare(marker.labelText,"Играет")
            fake.playing = false
            tryCompare(marker,"labelText","Текущий")
            fake.playing = true
            page.height = 380
            tryVerify(function() { return inside(list.itemAtIndex(79),list) })
            list.suspendFollowing(); list.positionViewAtBeginning()
            tryVerify(function() { return !inside(list.itemAtIndex(79),list) })
            fake.currentLocalTrackPath = localBrowserFirstFile
            tryVerify(function() { return list.playingIndex === 0 && inside(list.itemAtIndex(0),list) })
            list.positionViewAtBeginning()
            tryVerify(function() { return list.headerItem && inside(list.headerItem,list) })
            mouseClick(list.headerItem)
            tryCompare(page,"currentFolder",String(localBrowserRoot))
            tryCompare(list,"count",2)
            verify(page.moveHistory(-1))
            tryCompare(page,"currentFolder",String(localBrowserFirst))
            verify(page.canGoForward)
            verify(page.navigate(localBrowserSecond))
            verify(!page.canGoForward)
            const count = page.locationHistory.length
            verify(page.navigate(localBrowserSecond)); compare(page.locationHistory.length,count)
            verify(!page.openCue("missing.cue")); compare(page.locationHistory.length,count)
            verify(!page.navigate(Qt.resolvedUrl("not-a-folder"))); compare(page.locationHistory.length,count)
            verify(page.openCue("album.cue"))
            const cue = findChild(page,"localCueTrackList")
            tryCompare(cue,"count",80)
            fake.currentLocalTrackKey = "local:79"
            tryVerify(function() { return inside(cue.itemAtIndex(79),cue) })
            verify(findChild(cue.itemAtIndex(79),"cuePlayingIndicator").visible)
            verify(page.moveHistory(-1)); compare(page.cuePath,"")
            verify(page.moveHistory(1)); compare(page.cuePath,"album.cue")
            tryVerify(function() { return inside(cue.itemAtIndex(79),cue) })
            verify(page.goUp()); compare(page.cuePath,"")
            compare(fake.playCalls,before)
        }
    }
}
