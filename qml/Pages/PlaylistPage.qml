import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import YaMusic 1.0

Item {
    id: root

    property var controller

    // Страница занимает всю высоту области просмотра, а не свою контентную.
    readonly property bool fillHeight: true

    width: parent ? parent.width : 0
    height: parent ? parent.height : 700
    implicitWidth: width
    implicitHeight: height

    Rectangle {
        anchors.fill: parent
        color: AppTheme.backgroundPrimary
    }

    Column {
        id: playlistContent
        anchors.fill: parent
        anchors.margins: 20

        spacing: 20

        // Шапка плейлиста
        Row {
            id: playlistHeader
            width: parent.width
            height: 180

            spacing: 20

            // Обложка
            Rectangle {
                width: 180
                height: 180

                radius: 12
                color: AppTheme.panelSecondary
                clip: true

                Image {
                    id: playlistArtwork

                    anchors.fill: parent

                    source: root.controller !== null && root.controller !== undefined &&
                        root.controller.currentPlaylistCoverUri.length > 0
                        ? "image://yandex/" + root.controller.currentPlaylistCoverUri
                        : ""

                    sourceSize: Qt.size(360, 360)

                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    smooth: true

                    visible: status === Image.Ready
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "note"
                    color: AppTheme.textSecondary
                    size: 48

                    visible: playlistArtwork.status !== Image.Ready
                }
            }

            // Информация и действия
            Column {
                anchors.verticalCenter: parent.verticalCenter

                width: parent.width - 200
                spacing: 8

                Row {
                    width: parent.width
                    spacing: 10

                    Label {
                        width: parent.width - renameButton.width - deleteButton.width -
                            parent.spacing * 2

                        text: root.controller !== null && root.controller !== undefined &&
                            root.controller.currentPlaylistTitle.length > 0
                            ? root.controller.currentPlaylistTitle
                            : "Плейлист"

                        color: AppTheme.textPrimary
                        font.pixelSize: 28
                        font.bold: true

                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    // Переименовать
                    Rectangle {
                        id: renameButton

                        width: 32
                        height: 32

                        radius: 7
                        color: renameMouse.containsMouse ? AppTheme.panelHover : AppTheme.panel

                        border.width: 1
                        border.color: AppTheme.borderSubtle

                        visible: root.controller && root.controller.currentPlaylistKind > 0

                        Icon {
                            anchors.centerIn: parent

                            glyph: "edit"
                            color: renameMouse.containsMouse ? AppTheme.accent : AppTheme.textSecondary
                            size: 16
                        }

                        MouseArea {
                            id: renameMouse

                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor

                            onClicked: {
                                renameDialog.newName = root.controller.currentPlaylistTitle
                                renameDialog.open()
                            }
                        }
                    }

                    // Удалить
                    Rectangle {
                        id: deleteButton

                        width: 32
                        height: 32

                        radius: 7
                        color: deleteMouse.containsMouse ? AppTheme.panelHover : AppTheme.panel

                        border.width: 1
                        border.color: AppTheme.borderSubtle

                        visible: root.controller && root.controller.currentPlaylistKind > 0

                        Icon {
                            anchors.centerIn: parent

                            glyph: "delete"
                            color: deleteMouse.containsMouse ? AppTheme.accent : AppTheme.textSecondary
                            size: 14
                        }

                        MouseArea {
                            id: deleteMouse

                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor

                            onClicked: {
                                if (root.controller) {
                                    deleteConfirmDialog.open()
                                }
                            }
                        }
                    }
                }

                Label {
                    width: parent.width

                    text: root.controller !== null && root.controller !== undefined &&
                        root.controller.loadingPlaylist
                        ? "Загрузка..."
                        : ""

                    color: AppTheme.textSecondary
                    font.pixelSize: 13
                }
            }

            // Подтверждение удаления
            ModernDialog {
                id: deleteConfirmDialog
                width: 320

                title: "Удалить плейлист?"
                standardButtons: Dialog.Yes | Dialog.No
                footer: DialogButtonBox { delegate: ModernButton {} }

                onAccepted: {
                    if (root.controller) {
                        root.controller.deleteCurrentPlaylist()
                    }
                }
            }

            // Переименование
            RenamePlaylistDialog {
                id: renameDialog

                onAccepted: {
                    if (root.controller && renameDialog.requestedName.length > 0) {
                        root.controller.renameCurrentPlaylist(renameDialog.requestedName)
                    }
                }
            }
        }

        // Треки
        PlaylistView {
            id: playlistView

            width: parent.width
            height: Math.max(0, playlistContent.height - playlistHeader.height - playlistContent.spacing)

            controller: root.controller

            visible: root.controller !== null && root.controller !== undefined &&
                !root.controller.loadingPlaylist
        }
    }
}