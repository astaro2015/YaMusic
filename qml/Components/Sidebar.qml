import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0
import "." as LocalIcons

Item {
    id: root

    property string currentSection: "home"
    property int sidebarWidth: 220

    signal sectionSelected(string section)

    readonly property int itemHeight: 40

    implicitWidth: root.sidebarWidth
    implicitHeight: column.height

    Rectangle {
        anchors.fill: parent
        color: AppTheme.backgroundSecondary
    }

    Rectangle {
        anchors.top: parent.top
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: AppTheme.divider
    }

    Flickable {
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
    Column {
        id: column

        width: parent.width

        // ---- Бренд ----
        Item {
            width: parent.width
            height: 64

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.verticalCenter: parent.verticalCenter

                text: "YaMusic"
                color: AppTheme.textPrimary
                font.pixelSize: 20
                font.weight: Font.Bold
            }
        }

        // ---- Навигация ----
        Repeater {
            model: [
                { title: "Главная", section: "home", glyph: "home" },
                { title: "Поиск", section: "search", glyph: "search" },
                { title: "Моя волна", section: "wave", glyph: "wave" },
                { title: "Новые релизы", section: "releases", glyph: "chart" },
                { title: "Жанры", section: "genres", glyph: "genre" },
                { title: "Станции", section: "stations", glyph: "station" },
                { title: "Подкасты", section: "podcasts", glyph: "podcast" },
                { title: "Плейлисты", section: "playlists", glyph: "playlist" },
                { title: "Спорт", section: "sport", glyph: "sport" },
                { title: "Мне нравится", section: "liked", glyph: "heart" },
                { title: "Статистика", section: "stats", glyph: "stats" },
                { title: "Локальные", section: "localMusic", glyph: "localMusic" },
                { title: "Настройки", section: "settings", glyph: "settings" }
            ]

            delegate: Item {
                id: navItem

                required property var modelData

                readonly property bool active:
                    root.currentSection === modelData.section

                width: parent.width
                height: root.itemHeight

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12

                    radius: 10

                    color: navItem.active
                        ? Qt.rgba(AppTheme.accent.r, AppTheme.accent.g, AppTheme.accent.b, AppTheme.dark ? 0.20 : 0.13)
                        : navMouse.containsMouse ? AppTheme.panelHover : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: 100 }
                    }
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 24
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter

                    spacing: 12

                    LocalIcons.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        objectName: "navIcon_" + navItem.modelData.section
                        glyph: navItem.active && navItem.modelData.glyph === "heart" ? "heartFilled" : navItem.modelData.glyph
                        color: navItem.active ? AppTheme.accent : AppTheme.textSecondary
                        size: 22
                        strokeWidth: 2.0
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter

                        text: navItem.modelData.title
                        color: navItem.active ? AppTheme.accent : AppTheme.textSecondary
                        font.pixelSize: 14
                        font.weight: navItem.active ? Font.DemiBold : Font.Normal

                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    id: navMouse

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: root.sectionSelected(navItem.modelData.section)
                }
            }
        }
    }
    }
}
