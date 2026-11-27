import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 720; height: 560
    ListModel {
        id: tracks
        function indexOfTrack(id) {
            for (let i = 0; i < count; ++i)
                if (get(i).trackId === id) return i
            return -1
        }
        function add(id) {
            append({trackId: String(id), title: "Same title", artist: "Same artist",
                artistId: "12", artists: [], album: "Album", albumId: "", coverUri: "", durationMs: 180000})
        }
    }
    QtObject {
        id: fake
        property var myWaveModel: tracks
        property string playbackSourceType: "myWave"
        property string currentTrackId: ""
        property int queueCount: 0
        property int likesRevision: 0
        property int dislikesRevision: 0
        property int aiRevision: 0
        property int censorRevision: 0
        property var likedIds: ({})
        property var dislikedIds: ({})
        function isTrackLiked(id) { return !!likedIds[id] }
        function isTrackDisliked(id) { return !!dislikedIds[id] }
        function isAiTrackId(id) { return false }
        function isAiArtist(id) { return false }
        function isTrackUncensored(id) { return false }
        function aiContextReason(id, artist) { return "none" }
        function isManualAiEntry(id, artist) { return false }
        function selectMyWaveTrack(index) { currentTrackId = tracks.get(index).trackId }
        function toggleLike(id, liked) {
            likedIds[id] = !liked
            if (!liked) dislikedIds[id] = false
            likesRevision++; dislikesRevision++
        }
        function toggleDislike(id, disliked) {
            dislikedIds[id] = !disliked
            if (!disliked) likedIds[id] = false
            likesRevision++; dislikesRevision++
        }
    }
    MyWaveSection {
        id: wave
        width: scene.width; height: 440
        controller: fake
    }
    // Fixed row exercises the real icon/menu binding without delegate recycling.
    TrackRow {
        id: ratingRow
        y: 465; width: scene.width
        controller: fake
        trackId: "7"
        title: "Same title"
        artist: "Same artist"
        artistId: "12"
        showLike: true
        showDislike: true
    }
    TestCase {
        name: "WaveFollowAndRatings"
        when: windowShown
        function init() {
            tracks.clear()
            for (let i = 1; i <= 30; i++) tracks.add(i)
            fake.likedIds = ({}); fake.dislikedIds = ({})
            fake.likesRevision++; fake.dislikesRevision++
            fake.currentTrackId = "1"
            fake.playbackSourceType = "myWave"
            wave.height = 440
            wave.resumeFollowing()
            wait(0)
        }
        function list() { return findChild(wave, "waveTrackList") }
        function fullyVisible(view, index) {
            const item = view.itemAtIndex(index)
            if (!item) return false
            const y = item.mapToItem(view, 0, 0).y
            return y >= -1 && y + item.height <= view.height + 1
        }
        function test_follow_and_resize() {
            const view = list()
            verify(view !== null)
            verify(view.mapToItem(wave, 0, 0).y + view.height <= wave.height - wave.verticalMargin + 1)
            fake.currentTrackId = "25"
            tryVerify(function() { return fullyVisible(view, 24) })
            verify(view.itemAtIndex(24).highlighted)
            const previous = view.itemAtIndex(23)
            if (previous) verify(!previous.highlighted)
            wave.height = 280
            tryVerify(function() { return fullyVisible(view, 24) })
            verify(view.mapToItem(wave, 0, 0).y + view.height <= wave.height - wave.verticalMargin + 1)
            tracks.add(31)
            fake.currentTrackId = "31"
            tryVerify(function() { return fullyVisible(view, 30) })
            // Manual scrolling suspends following; explicit return resumes it.
            wave.followPlayback = false
            view.positionViewAtBeginning()
            wave.height = 300
            wait(50)
            verify(view.atYBeginning)
            const button = findChild(wave, "waveReturnToCurrent")
            verify(button.visible)
            button.clicked()
            tryVerify(function() { return fullyVisible(view, 30) })
            verify(wave.followPlayback)
            wave.followPlayback = false
            view.positionViewAtBeginning()
            fake.currentTrackId = "30"
            tryVerify(function() { return fullyVisible(view, 29) })
            // A filtered or removed track must not scroll to an arbitrary row.
            fake.currentTrackId = "999"
            tryCompare(wave, "playingIndex", -1)
            fake.playbackSourceType = "album"
            fake.currentTrackId = "5"
            compare(wave.playingIndex, -1)
        }
        function test_ratings_same_id() {
            const like = findChild(ratingRow, "trackLikeIcon")
            const dislike = findChild(ratingRow, "trackDislikeIcon")
            const likeMouse = findChild(ratingRow, "trackLikeMouse")
            const dislikeMouse = findChild(ratingRow, "trackDislikeMouse")
            verify(like && dislike && likeMouse && dislikeMouse)
            compare(like.glyph, "heart")
            compare(dislike.glyph, "heartOff")
            // Model-independent server state load with an unchanged track ID.
            fake.likedIds["7"] = true
            fake.likesRevision++
            tryCompare(like, "glyph", "heartFilled")
            verify(ratingRow.liked)
            mouseClick(likeMouse)
            tryCompare(like, "glyph", "heart")
            mouseClick(likeMouse)
            tryCompare(like, "glyph", "heartFilled")
            mouseClick(dislikeMouse)
            tryCompare(ratingRow, "disliked", true)
            tryCompare(like, "glyph", "heart")
            mouseClick(likeMouse)
            tryCompare(like, "glyph", "heartFilled")
            tryCompare(ratingRow, "disliked", false)
        }
    }
}
