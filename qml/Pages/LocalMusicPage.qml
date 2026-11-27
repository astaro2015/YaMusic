import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import Qt.labs.folderlistmodel
import YaMusic 1.0

Item {
    id: root
    property var controller
    readonly property bool fillHeight: true
    property string feedback: ""

    function navigate(url) {
        if (!url || String(url).length === 0) return
        feedback = ""
        folderModel.folder = url
        if (controller) controller.rememberLocalMusicFolder(url)
    }
    function playAt(row) {
        if (!controller || folderModel.status !== FolderListModel.Ready) return
        let files = []
        let selected = -1
        for (let i = 0; i < folderModel.count; ++i) {
            if (folderModel.isFolder(i)) continue
            if (i === row || (row < 0 && selected < 0)) selected = files.length
            files.push(String(folderModel.get(i, "filePath")))
            if (files.length > 5000) {
                feedback = qsTr("В папке более 5000 аудиофайлов. Выберите меньшую папку.")
                return
            }
        }
        if (selected < 0) { feedback = qsTr("Нет доступных файлов FLAC или MP3"); return }
        feedback = ""
        controller.playLocalFiles(folderModel.folder, files, selected)
    }
    Component.onCompleted: if (controller) navigate(controller.localMusicFolder())
    FolderDialog {
        id: chooser
        title: qsTr("Выберите папку с музыкой")
        onAccepted: root.navigate(selectedFolder)
    }
    FolderListModel {
        id: folderModel
        showDirs: true
        showFiles: true
        showDirsFirst: true
        showDotAndDotDot: false
        nameFilters: ["*.flac", "*.FLAC", "*.mp3", "*.MP3"]
        sortField: FolderListModel.Name
        caseSensitive: false
        sortCaseSensitive: false
        showOnlyReadable: true
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10
        Text { text: qsTr("Локальная музыка"); font.pixelSize: 26; font.bold: true; color: AppTheme.textPrimary; Layout.fillWidth: true }
        Text { text: qsTr("Откройте папку и выберите FLAC или MP3. Играет очередь файлов этой папки через общий аудиовыход YaMusic; локальные файлы не отправляются в Яндекс и не проверяются AI-фильтром."); color: AppTheme.textSecondary; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            ModernButton { text: qsTr("Выбрать папку"); glyph: "localMusic"; onClicked: { chooser.currentFolder = folderModel.folder; chooser.open() } }
            ModernButton { text: qsTr("Вверх"); glyph: "chevronLeft"; enabled: String(folderModel.parentFolder).length > 0 && String(folderModel.parentFolder) !== String(folderModel.folder); onClicked: root.navigate(folderModel.parentFolder) }
            ModernButton { text: qsTr("Играть папку"); glyph: "play"; emphasized: true; enabled: !!root.controller && folderModel.status === FolderListModel.Ready && folderModel.count > 0; onClicked: root.playAt(-1) }
        }
        Text { text: String(folderModel.folder); textFormat: Text.PlainText; color: AppTheme.textSecondary; elide: Text.ElideMiddle; Layout.fillWidth: true }
        Text { text: root.feedback || (folderModel.status !== FolderListModel.Ready ? qsTr("Чтение папки…") : folderModel.count === 0 ? qsTr("Нет папок и поддерживаемых файлов") : ""); color: AppTheme.textSecondary; wrapMode: Text.Wrap; Layout.fillWidth: true; visible: text.length > 0 }
        ListView {
            id: filesView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: folderModel
            spacing: 4
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ItemDelegate {
                id: entry
                required property int index
                required property string fileName
                required property url fileUrl
                required property bool fileIsDir
                width: filesView.width
                implicitHeight: 44
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                background: Rectangle { radius: 8; color: entry.hovered || entry.visualFocus ? AppTheme.panelHover : AppTheme.backgroundSecondary; border.width: entry.visualFocus ? 1 : 0; border.color: AppTheme.accent }
                contentItem: RowLayout {
                    spacing: 10
                    Icon { glyph: entry.fileIsDir ? "localMusic" : "note"; size: 20; color: AppTheme.textSecondary }
                    Text { text: entry.fileName; textFormat: Text.PlainText; color: AppTheme.textPrimary; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; Layout.fillWidth: true }
                }
                onClicked: if (entry.fileIsDir) root.navigate(entry.fileUrl); else root.playAt(entry.index)
            }
        }
    }
}
