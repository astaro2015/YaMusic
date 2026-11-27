import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import YaMusic 1.0

Item {
    id: root

    readonly property bool fillHeight: true
    clip: true

    property var controller
    property string stationType: ""
    property string stationTag: ""
    property string stationTitle: ""

    width: parent ? parent.width : 0
    implicitWidth: width
    height: parent ? parent.height : 0
    implicitHeight: height

    readonly property var stationsController:
        root.controller !== null && root.controller !== undefined &&
        root.controller.stationsController !== undefined
            ? root.controller.stationsController
            : null

    readonly property var trackModel:
        root.stationsController !== null
            ? root.stationsController.tracksModel
            : null

    readonly property int trackHeight: 64

    readonly property int headerHeight: 90

    Component.onCompleted: {
        if (root.stationsController !== null && root.stationsController !== undefined) {
            root.stationsController.selectStation(
                root.stationType, root.stationTag, root.stationTitle || "Волна")
        }
    }

    Column {
        id: content

        anchors.fill: parent
        spacing: 20

        Rectangle {
            width: parent.width
            height: root.headerHeight
            radius: 14
            color: AppTheme.panel
            border.width: 1
            border.color: AppTheme.borderSubtle

            Column {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 16
                anchors.bottomMargin: 16

                spacing: 8

                Label {
                    width: parent.width
                    height: 28

                    text: root.stationTitle.length > 0
                        ? root.stationTitle
                        : "Станция"
                    color: AppTheme.textPrimary
                    font.pixelSize: 24
                    font.bold: true

                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }

                Label {
                    width: parent.width
                    height: 20

                    text: qsTr("Радиостанция · умный поток по вашим предпочтениям")
                    color: AppTheme.textMuted
                    font.pixelSize: 12

                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }

        Rectangle {
            width: parent.width
            height: Math.max(0, root.height - root.headerHeight - content.spacing)
            clip: true
            radius: 14
            color: AppTheme.panel
            border.width: 1
            border.color: AppTheme.borderSubtle


            Label {
                anchors.centerIn: parent
                width: Math.max(0, parent.width - 32)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: AppTheme.textSecondary
                visible: trackList.count === 0
                text: root.stationsController && root.stationsController.stationLoading
                    ? qsTr("Загрузка треков…") : qsTr("Нет доступных треков")
            }

            FollowTrackList {
                id: trackList
                objectName: "stationTrackList"
                controller: root.controller

                anchors.fill: parent
                anchors.margins: 14

                model: root.trackModel

                clip: true
                spacing: 6

                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height

                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }

                delegate: TrackRow {
                    width: trackList.width -
                        (trackList.ScrollBar.vertical.visible ? 10 : 0)
                    rowHeight: root.trackHeight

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
                    showAlbum: true
                    showLike: true
                    showDislike: true

                    onActivated: {
                        if (root.stationsController) {
                            root.stationsController.selectStationTrack(model.index)
                        }
                    }
                }
            }
        }
    }
}