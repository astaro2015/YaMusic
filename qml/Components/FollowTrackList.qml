import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0

// One viewport policy for playable lists; never changes the playback queue.
ListView {
    id: view
    property var controller: null
    property string followKey: controller ? String(controller.currentTrackId || "") : ""
    property var indexResolver: null
    property bool followPlayback: true
    property bool showResumeButton: true
    property bool resumeOnTrackChange: true
    property int modelRevision: 0
    readonly property int playingIndex: {
        view.modelRevision
        view.count
        if (!view.followKey.length || !view.model) return -1
        if (view.indexResolver) return view.indexResolver(view.followKey)
        if (typeof view.model.indexOfTrack === "function") return view.model.indexOfTrack(view.followKey)
        // QML ListModel fixtures and other models exposing get().
        if (typeof view.model.get === "function") {
            for (let i = 0; i < view.count; ++i)
                if (String(view.model.get(i).trackId || "") === view.followKey) return i
        }
        return -1
    }
    readonly property var outerViewport: {
        let p = view.parent
        while (p) {
            if (p.trackFollowViewport === true) return p
            p = p.parent
        }
        return null
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    function scheduleReveal() { Qt.callLater(view.revealCurrent) }
    function resumeFollowing() {
        view.followPlayback = true
        view.scheduleReveal()
    }
    function suspendFollowing() { view.followPlayback = false }
    function fullyInside(item, viewport) {
        if (!item) return false
        const y = item.mapToItem(viewport, 0, 0).y
        return y >= -0.5 && y + item.height <= viewport.height + 0.5
    }
    function revealCurrent() {
        retry.stop()
        const i = view.playingIndex
        if (!view.followPlayback || !view.visible || view.height <= 0 || i < 0 || i >= view.count || view.moving || (view.outerViewport && view.outerViewport.moving)) return
        view.forceLayout()
        if (!view.fullyInside(view.itemAtIndex(i), view)) {
            view.positionViewAtIndex(i, ListView.Center)
            view.forceLayout()
        }
        if (!view.revealOuter(i)) retry.start()
    }
    function revealOuter(i) {
        const item = view.itemAtIndex(i)
        if (!item) return false
        const outer = view.outerViewport
        if (!outer || view.fullyInside(item, outer)) return true
        const y = item.mapToItem(outer.contentItem, 0, 0).y
        const minY = outer.originY
        const maxY = Math.max(minY, minY + outer.contentHeight - outer.height)
        outer.contentY = Math.max(minY, Math.min(maxY, y - Math.max(0, (outer.height - item.height) / 3)))
        return true
    }
    Timer {
        id: retry
        interval: 16
        repeat: false
        onTriggered: if (view.followPlayback && view.visible && !view.moving && !(view.outerViewport && view.outerViewport.moving) && view.playingIndex >= 0) view.revealOuter(view.playingIndex)
    }
    onFollowKeyChanged: {
        if (view.resumeOnTrackChange && !view.moving && !(view.outerViewport && view.outerViewport.moving)) view.followPlayback = true
        view.scheduleReveal()
    }
    onPlayingIndexChanged: scheduleReveal()
    onVisibleChanged: if (visible) scheduleReveal()
    onHeightChanged: scheduleReveal()
    onWidthChanged: scheduleReveal()
    onCountChanged: scheduleReveal()
    onModelChanged: { view.modelRevision++; view.scheduleReveal() }
    onMovementStarted: suspendFollowing()
    onMovementEnded: if (view.followPlayback) scheduleReveal()
    WheelHandler {
        target: null
        blocking: false
        onWheel: function(event) { view.suspendFollowing() }
    }
    Connections {
        target: view.model
        ignoreUnknownSignals: true
        function onModelReset() { view.modelRevision++; view.scheduleReveal() }
        function onDataChanged() { view.modelRevision++ }
        function onRowsMoved() { view.modelRevision++; view.scheduleReveal() }
        function onLayoutChanged() { view.modelRevision++; view.scheduleReveal() }
        function onStatusChanged() { view.modelRevision++; view.scheduleReveal() }
    }
    Connections {
        target: view.ScrollBar.vertical || null
        function onPressedChanged() { if (view.ScrollBar.vertical.pressed) view.suspendFollowing() }
    }
    Connections {
        target: view.outerViewport
        function onHeightChanged() { view.scheduleReveal() }
        function onContentHeightChanged() { view.scheduleReveal() }
        function onMovementStarted() { view.suspendFollowing() }
        function onMovementEnded() { if (view.followPlayback) view.scheduleReveal() }
    }
    ModernButton {
        parent: view
        z: 10
        objectName: "returnToPlayingTrack"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.rightMargin: 16
        width: Math.min(implicitWidth, Math.max(0, view.width - 24))
        visible: view.showResumeButton && !view.followPlayback && view.playingIndex >= 0 && view.height >= implicitHeight
        text: qsTr("К текущему треку")
        glyph: "play"
        emphasized: true
        onClicked: view.resumeFollowing()
    }
    Component.onCompleted: scheduleReveal()
}
