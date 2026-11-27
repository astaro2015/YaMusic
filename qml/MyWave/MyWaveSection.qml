import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0

Item {
    id: root

    property var controller: null
    property bool compactMode: false

    readonly property bool hasController:
        root.controller !== null && root.controller !== undefined

    readonly property var waveModel:
        root.hasController ? root.controller.myWaveModel : null

    readonly property int trackCount:
        root.waveModel !== null && root.waveModel !== undefined
            ? Number(root.waveModel.count)
            : 0

    readonly property bool hasTracks: root.trackCount > 0
    readonly property bool canStartQueue: root.hasController &&
        root.controller.playbackSourceType === "myWave" && root.controller.queueCount > 0
    readonly property bool showStartQueue: !root.hasTracks && root.canStartQueue

    readonly property int horizontalMargin: root.compactMode ? 12 : 20
    readonly property int verticalMargin: root.compactMode ? 12 : 20
    readonly property int contentSpacing: root.compactMode ? 10 : 14
    readonly property int headerHeight: 44
    readonly property int trackHeight: root.compactMode ? 58 : 68
    readonly property int trackSpacing: 6

    property alias followPlayback: trackList.followPlayback
    readonly property int playingIndex: trackList.playingIndex
    readonly property int maxVisibleTracks: root.compactMode ? 5 : 10
    readonly property int listHeight: Math.max(0, Math.min(
        root.trackCount * (root.trackHeight + root.trackSpacing) - root.trackSpacing,
        root.height - 2 * root.verticalMargin - root.headerHeight - 3 - 2 * root.contentSpacing))
    implicitHeight: root.hasTracks || root.showStartQueue
        ? 2 * root.verticalMargin + root.headerHeight + 3 + 2 * root.contentSpacing +
          (root.hasTracks ? Math.min(root.trackCount, root.maxVisibleTracks) *
           (root.trackHeight + root.trackSpacing) - root.trackSpacing : 72)
        : 0
    clip: true

    function resumeFollowing() { trackList.resumeFollowing() }

    Rectangle {
        anchors.fill: parent

        visible: root.hasTracks || root.showStartQueue

        radius: root.compactMode ? 10 : 14
        color: AppTheme.panel
        border.width: 1
        border.color: AppTheme.borderSubtle
    }

    Column {
        id: contentColumn

        x: root.horizontalMargin
        y: root.verticalMargin

        width: Math.max(0, root.width - root.horizontalMargin * 2)

        spacing: root.contentSpacing

        Row {
            width: parent.width
            height: root.headerHeight
            spacing: 8
            Label {
                width: Math.max(0, parent.width - (returnButton.visible ? returnButton.width + parent.spacing : 0))
                height: parent.height
                text: qsTr("Моя волна")
                color: AppTheme.textPrimary
                font.pixelSize: root.compactMode ? 18 : 26
                font.bold: true
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            ModernButton {
                id: returnButton
                objectName: "waveReturnToCurrent"
                anchors.verticalCenter: parent.verticalCenter
                visible: root.playingIndex >= 0
                text: root.followPlayback ? qsTr("К текущему треку") : qsTr("Следить за треком")
                glyph: "play"
                onClicked: root.resumeFollowing()
            }
        }

        // Градиентный акцентный штрих под заголовком «Моя волна».
        Rectangle {
            width: 46
            height: 3
            radius: 1.5

            gradient: Gradient {
                GradientStop { position: 0.0; color: AppTheme.accent }
                GradientStop { position: 1.0; color: AppTheme.mauveAccent }
            }
        }

        ModernButton {
            visible: root.showStartQueue
            text: "Искать разрешённые треки"
            glyph: "search"
            emphasized: true
            onClicked: root.controller.selectQueuedTrack(0)
        }
        FollowTrackList {
            id: trackList
            controller: root.controller
            followKey: root.hasController && root.controller.playbackSourceType === "myWave"
                ? String(root.controller.currentTrackId || "") : ""
            showResumeButton: false
            objectName: "waveTrackList"

            width: parent.width
            height: root.listHeight

            model: root.waveModel

            clip: true
            spacing: root.trackSpacing

            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            cacheBuffer: root.trackHeight * 3
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: TrackRow {
                width: trackList.width -
                    (trackList.ScrollBar.vertical.visible ? 10 : 0)

                controller: root.controller
                rowIndex: model.index
                trackId: model.trackId
                title: model.title
                artist: model.artist
                artistId: model.artistId
                artists: model.artists
                album: model.album
                albumId: model.albumId
                coverUri: model.coverUri
                durationMs: model.durationMs

                rowHeight: root.trackHeight
                showAdd: false
                showLike: true
                showDislike: true

                // Альбом в компактном режиме скрываем — не хватает
                // ширины
                showAlbum: !root.compactMode && model.album.length > 0

                onActivated: {
                    if (root.hasController) {
                        root.resumeFollowing()
                        root.controller.selectMyWaveTrack(model.index)
                    }
                }
            }
        }
    }
}