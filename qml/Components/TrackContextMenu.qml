import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0

// Контекстное меню трека: те же действия, что доступны в списках и плеере,
// плюс запуск «Моей волны» по этому треку.
ModernMenu {
    id: root
    width: 350
    delegate: ModernMenuItem {
        id: submenuItem
        visible: !subMenu || root.onlineTrack
        height: visible ? implicitHeight : 0
        arrow: Text {
            visible: !!submenuItem.subMenu
            x: submenuItem.width - width - 10
            anchors.verticalCenter: parent.verticalCenter
            text: "›"
            color: AppTheme.textSecondary
        }
    }

    property var controller
    property string trackId: ""
    // Не title: у Menu это FINAL-свойство заголовка меню.
    property string trackTitle: ""
    property string artist: ""
    property string artistId: ""
    property string album: ""
    property string albumId: ""
    property string coverUri: ""
    property int durationMs: 0
    property bool liked: false
    property bool disliked: false
    property bool showAdd: false

    signal addToPlaylistRequested()

    readonly property bool hasController:
        root.controller !== null && root.controller !== undefined

    readonly property bool hasTrack: root.trackId.length > 0

    readonly property bool onlineTrack: root.hasTrack && !root.trackId.trim().toLowerCase().startsWith("local:")

    component TrackMenuSeparator: MenuSeparator {
        contentItem: Rectangle {
            implicitHeight: 1
            color: AppTheme.borderSubtle
        }
    }

    ModernMenuItem {
        text: qsTr("Моя волна по треку")

        enabled: root.onlineTrack && root.hasController &&
            root.controller.stationsController !== undefined

        onTriggered: {
            if (root.hasController && root.controller.stationsController) {
                root.controller.stationsController.startTrackWave(root.trackId, root.trackTitle)
            }
        }
    }

    ModernMenuItem {
        text: root.liked
            ? qsTr("Убрать из «Мне нравится»")
            : qsTr("Нравится")

        enabled: root.onlineTrack && root.hasController

        onTriggered: {
            if (root.hasController) {
                root.controller.toggleLike(root.trackId, root.liked)
            }
        }
    }

    ModernMenuItem {
        text: root.disliked
            ? qsTr("Убрать дизлайк")
            : qsTr("Не нравится")

        enabled: root.onlineTrack && root.hasController

        onTriggered: {
            if (root.hasController) {
                root.controller.toggleDislike(root.trackId, root.disliked)
            }
        }
    }

    ModernMenu {
        title: qsTr("Блокировка ИИ")
        width: 350
        enabled: root.onlineTrack && root.hasController
        ModernMenuItem {
            objectName: "aiSource"
            text: {
                if (!root.hasController) return qsTr("Сейчас: источник не определён")
                root.controller.aiRevision
                return root.controller.aiContextReason(root.trackId, root.artistId)
            }
            enabled: false
        }
        TrackMenuSeparator {}
        ModernMenuItem {
            readonly property bool marked: {
                if (!root.hasController) return false
                root.controller.aiRevision
                return root.controller.isManualAiEntry(root.trackId, false)
            }
            objectName: "aiTrackAction"
            text: marked ? qsTr("Снять ручную отметку трека") : qsTr("Заблокировать трек")
            enabled: root.onlineTrack && root.hasController && /^[1-9][0-9]{0,19}$/.test(root.trackId)
            onTriggered: root.controller.setManualAiEntry(root.trackId, false, !marked)
        }
        ModernMenuItem {
            readonly property bool marked: {
                if (!root.hasController) return false
                root.controller.aiRevision
                return root.controller.isManualAiEntry(root.artistId, true)
            }
            objectName: "aiArtistAction"
            text: marked ? qsTr("Снять отметку основного исполнителя") : qsTr("Заблокировать основного исполнителя")
            enabled: root.onlineTrack && root.hasController && /^[1-9][0-9]{0,19}$/.test(root.artistId)
            onTriggered: root.controller.setManualAiEntry(root.artistId, true, !marked)
        }
    }

    TrackMenuSeparator {}

    ModernMenuItem {
        text: qsTr("Добавить в плейлист")

        visible: root.showAdd
        enabled: root.onlineTrack && root.hasController

        onTriggered: root.addToPlaylistRequested()
    }

    ModernMenuItem {
        text: qsTr("Скачать")

        enabled: root.onlineTrack && root.hasController

        onTriggered: {
            if (!root.hasController) {
                return
            }

            root.controller.downloadTrack(
                root.trackId,
                root.trackTitle,
                root.artist,
                root.album,
                root.coverUri,
                root.durationMs
            )
        }
    }

    TrackMenuSeparator {}

    ModernMenuItem {
        text: qsTr("Перейти к исполнителю")

        enabled: root.onlineTrack && root.artistId.length > 0 && root.hasController

        onTriggered: {
            if (root.hasController) {
                root.controller.loadArtist(root.artistId)
            }
        }
    }

    ModernMenuItem {
        text: qsTr("Перейти к альбому")

        enabled: root.onlineTrack && root.albumId.length > 0 && root.hasController

        onTriggered: {
            if (root.hasController) {
                root.controller.loadAlbum(root.albumId)
            }
        }
    }

    ModernMenuItem {
        text: qsTr("Скопировать «Исполнитель — Название»")

        enabled: root.hasController

        onTriggered: {
            if (root.hasController) {
                root.controller.copyTrack(root.trackTitle, root.artist)
            }
        }
    }
}
