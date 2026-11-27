import QtQuick
import YaMusic 1.0

Item {
    id: root

    property var controller
    property string contextType: ""

    Loader {
        id: panelLoader

        anchors.fill: parent
        active: root.visible

        source: root.sourceForContext(root.contextType)

        onLoaded: {
            if (item) {
                item.controller = root.controller
            }
        }
    }

    // Контроллер может смениться, когда панель уже загружена
    onControllerChanged: {
        if (panelLoader.item) {
            panelLoader.item.controller = root.controller
        }
    }

    function sourceForContext(type) {
        switch (type) {
            case "artist":
                return "../Context/ContextPanelArtist.qml"
            case "album":
                return "../Context/ContextPanelAlbum.qml"
            case "library":
                return "../Context/ContextPanelLibrary.qml"
            case "playlist":
                return "../Context/ContextPanelPlaylist.qml"
            default:
                return ""
        }
    }
}