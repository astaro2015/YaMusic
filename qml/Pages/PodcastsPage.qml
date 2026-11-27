import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import YaMusic 1.0

Item {
    id: root
    readonly property bool fillHeight: true
    property var controller: null
    readonly property var catalog: controller && controller.personalController
        ? (controller.personalController.podcastCatalog || null) : null
    readonly property bool authenticated: catalog ? catalog.podcastAuthenticated : false
    readonly property bool busy: catalog ? catalog.podcastBusy : false
    readonly property bool more: catalog ? catalog.podcastMore : false
    readonly property string query: catalog ? catalog.podcastQuery : ""
    readonly property var items: catalog ? catalog.podcastItems : []
    readonly property var recommendations: controller && controller.podcasts ? controller.podcasts : []
    readonly property bool fallback: authenticated && query.length === 0 && items.length === 0 && recommendations.length > 0
    readonly property var displayed: fallback ? recommendations : items
    readonly property int columns: Math.max(1, Math.floor(grid.width / 188))
    width: parent ? parent.width : 0
    implicitHeight: 420
    clip: true
    property bool completed: false

    function submit(text) {
        if (!catalog || !authenticated) return
        grid.positionViewAtBeginning()
        catalog.searchPodcasts(String(text).trim())
    }
    function syncCards() {
        // Append rather than replace the model when loading more; preserve scroll.
        const values = displayed || []
        let samePrefix = values.length >= cardModel.count
        for (let i = 0; samePrefix && i < cardModel.count; ++i)
            samePrefix = String(values[i].id) === cardModel.get(i).podcastId
        if (!samePrefix) {
            cardModel.clear()
            grid.positionViewAtBeginning()
        }
        for (let i = 0; i < values.length; ++i) {
            const item = values[i]
            const next = {podcastId: String(item.id || ""), podcastTitle: String(item.title || ""),
                              description: String(item.description || ""), coverUri: String(item.coverUri || ""),
                              episodes: Number(item.trackCount || 0)}
            if (i >= cardModel.count) cardModel.append(next)
            else {
                const old = cardModel.get(i)
                if (old.podcastTitle !== next.podcastTitle || old.description !== next.description ||
                        old.coverUri !== next.coverUri || old.episodes !== next.episodes) cardModel.set(i, next)
            }
        }
    }
    onDisplayedChanged: if (completed) syncCards()
    onAuthenticatedChanged: {
        if (completed && authenticated && catalog) catalog.ensurePodcasts()
    }
    Connections {
        target: root.catalog
        function onPodcastCatalogChanged() {
            if (root.completed && root.authenticated) root.catalog.ensurePodcasts()
        }
    }
    Component.onCompleted: {
        completed = true
        syncCards()
        if (catalog) catalog.ensurePodcasts()
    }

    ListModel { id: cardModel }
    Rectangle { anchors.fill: parent; color: AppTheme.backgroundPrimary }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10
        Label {
            Layout.fillWidth: true
            text: qsTr("Подкасты")
            color: AppTheme.textPrimary
            font.pixelSize: 28
            font.bold: true
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ModernTextField {
                id: searchField
                objectName: "podcastSearchField"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 44
                text: root.query
                placeholderText: qsTr("Название или тема подкаста")
                enabled: root.authenticated
                onAccepted: root.submit(text)
            }
            ModernButton {
                objectName: "podcastSearchButton"
                text: qsTr("Найти")
                glyph: "search"
                emphasized: true
                enabled: root.authenticated
                onClicked: root.submit(searchField.text)
            }
            ModernButton {
                text: qsTr("Подборка")
                enabled: root.authenticated
                onClicked: { searchField.text = ""; root.submit("") }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: ["Наука", "Технологии", "История", "Юмор", "Новости", "Психология"]
                delegate: ModernButton {
                    required property string modelData
                    text: modelData
                    enabled: root.authenticated
                    emphasized: root.query === modelData
                    onClicked: { searchField.text = modelData; root.submit(modelData) }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Темы — быстрые поисковые запросы. Нажмите на обложку, чтобы открыть выпуски.")
            color: AppTheme.textSecondary
            font.pixelSize: 12
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        GridView {
            id: grid
            objectName: "podcastGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            model: cardModel
            cellWidth: Math.floor(width / root.columns)
            cellHeight: 230
            cacheBuffer: 120
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ModernButton {
                id: tile
                required property string podcastId
                required property string podcastTitle
                required property string description
                required property string coverUri
                required property int episodes
                objectName: "podcastCard_" + podcastId
                width: Math.max(0, grid.cellWidth - 10)
                height: grid.cellHeight - 8
                padding: 8
                hoverEnabled: true
                enabled: root.controller !== null && /^[1-9][0-9]*$/.test(podcastId)
                Accessible.name: podcastTitle
                onClicked: root.controller.loadAlbum(podcastId)
                HoverHandler { cursorShape: tile.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
                background: Rectangle {
                    radius: 10
                    color: tile.hovered ? AppTheme.panelHover : AppTheme.panel
                    border.width: tile.visualFocus ? 2 : 1
                    border.color: tile.visualFocus ? AppTheme.accent : AppTheme.borderSubtle
                }
                contentItem: Column {
                    spacing: 4
                    Rectangle {
                        id: artwork
                        width: Math.max(0, Math.min(parent.width, 138))
                        height: 138
                        anchors.horizontalCenter: parent.horizontalCenter
                        radius: 8
                        color: AppTheme.artworkPlaceholder
                        clip: true
                        Image {
                            id: cover
                            anchors.fill: parent
                            source: tile.coverUri.length > 0 ? "image://yandex/" + tile.coverUri : ""
                            sourceSize: Qt.size(276, 276)
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            cache: true
                            visible: status === Image.Ready
                        }
                        Icon {
                            anchors.centerIn: parent
                            glyph: "podcast"
                            color: AppTheme.textMuted
                            size: 28
                            visible: cover.status !== Image.Ready
                        }
                    }
                    Label {
                        width: parent.width
                        text: tile.podcastTitle
                        textFormat: Text.PlainText
                        color: AppTheme.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        text: tile.episodes > 0 ? qsTr("Выпусков: %1").arg(tile.episodes) : tile.description
                        textFormat: Text.PlainText
                        color: AppTheme.textSecondary
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: !root.authenticated ? qsTr("Войдите в аккаунт Яндекс Музыки")
                    : (root.catalog.podcastStatus || "") + (root.fallback ? qsTr(" • показаны рекомендации") : "")
                textFormat: Text.PlainText
                color: AppTheme.textSecondary
                font.pixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            ModernButton {
                objectName: "podcastMoreButton"
                text: root.busy ? qsTr("Загрузка…") : root.catalog && String(root.catalog.podcastStatus).startsWith("Не удалось") ? qsTr("Повторить") : qsTr("Показать ещё")
                enabled: root.authenticated && root.more && !root.busy
                visible: root.busy || root.more
                onClicked: root.catalog.loadMorePodcasts()
            }
        }
    }
}
