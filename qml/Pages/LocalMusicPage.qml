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
    property string cuePath: ""
    ListModel { id: cueTrackModel }
    // Browser history is independent of the playback queue. Entries include CUE.
    property var locationHistory: []
    property int locationIndex: -1
    readonly property bool canGoBack: locationIndex > 0
    readonly property bool canGoForward: locationIndex >= 0 && locationIndex + 1 < locationHistory.length
    readonly property bool canGoUp: folderModel.status === FolderListModel.Ready && String(folderModel.parentFolder).length > 0 && String(folderModel.parentFolder) !== String(folderModel.folder)
    readonly property bool audioPlaying: !!controller && controller.playing === true
    readonly property string currentFolder: String(folderModel.folder)

    function applyLocation(location) {
        let rows = []
        if (location.cue.length) {
            if (!controller) return false
            const result = controller.localCueTracks(location.folder, location.cue)
            if (String(result.error || "").length > 0) { feedback = result.error; return false }
            rows = result.tracks || []
        }
        const changedFolder = String(folderModel.folder) !== location.folder
        if (changedFolder) folderModel.folder = location.folder
        cueTrackModel.clear()
        for (let i=0; i<rows.length; ++i) {
            const row = rows[i]
            cueTrackModel.append({cueKey: String(row.key), trackTitle: String(row.title), trackArtist: String(row.artist || ""), durationMs: Number(row.durationMs || 0)})
        }
        cuePath = location.cue
        feedback = ""
        if (controller && changedFolder) controller.rememberLocalMusicFolder(folderModel.folder)
        if (changedFolder) filesView.positionViewAtBeginning()
        if (cuePath.length) cueView.positionViewAtBeginning()
        filesView.resumeFollowing()
        cueView.resumeFollowing()
        return true
    }
    function checkedLocation(folder, cue) {
        if (!controller) return null
        const normalized = String(controller.normalizedLocalMusicFolder(folder) || "")
        if (!normalized.length) { feedback = qsTr("Папка недоступна."); return null }
        return {folder: normalized, cue: String(cue || "")}
    }
    function visitLocation(folder, cue) {
        const location = checkedLocation(folder, cue)
        if (!location) return false
        const current = locationIndex >= 0 ? locationHistory[locationIndex] : null
        if (current && current.folder === location.folder && current.cue === location.cue) return true
        if (!applyLocation(location)) return false
        let history = locationHistory.slice(0, locationIndex + 1)
        history.push(location)
        // Bound memory use for very long browsing sessions.
        if (history.length > 200) history = history.slice(history.length - 200)
        locationHistory = history
        locationIndex = history.length - 1
        return true
    }
    function moveHistory(delta) {
        const next = locationIndex + delta
        if (next < 0 || next >= locationHistory.length) return false
        const saved = locationHistory[next]
        const location = checkedLocation(saved.folder, saved.cue)
        if (!location || !applyLocation(location)) return false
        locationIndex = next
        return true
    }
    function closeCue() { return visitLocation(folderModel.folder, "") }
    function openCue(path) {
        // Preserve the folder as the first history entry.
        if (locationIndex < 0 && String(folderModel.folder).length) visitLocation(folderModel.folder, "")
        return visitLocation(folderModel.folder, path)
    }
    function goUp() {
        if (cuePath.length) return closeCue()
        if (canGoUp) return navigate(folderModel.parentFolder)
        return false
    }
    function navigateButton(button) {
        if (button === Qt.BackButton) return moveHistory(-1)
        if (button === Qt.ForwardButton) return moveHistory(1)
        return false
    }
    // Only the two side buttons are captured, ordinary clicks and wheel remain untouched.
    TapHandler {
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: function(eventPoint, button) { root.navigateButton(button) }
    }
    function playCueAt(index) {
        if (controller && index >= 0 && index < cueTrackModel.count)
            controller.playLocalCueTrack(folderModel.folder, cuePath, index, cueTrackModel.get(index).cueKey)
    }
    function timeLabel(ms) {
        if (ms <= 0) return ""
        const sec = Math.floor(ms / 1000)
        return Math.floor(sec / 60) + ":" + ("0" + String(sec % 60)).slice(-2)
    }

    function pathKey(path) {
        const normalized = String(path || "").replace(/\\/g, "/")
        return Qt.platform.os === "windows" ? normalized.toLowerCase() : normalized
    }
    function navigate(url) {
        if (!url || String(url).length === 0) return false
        return visitLocation(url, "")
    }
    function playAt(row) {
        if (!controller || folderModel.status !== FolderListModel.Ready) return
        let files = []
        let selected = -1
        for (let i = 0; i < folderModel.count; ++i) {
            if (folderModel.isFolder(i)) continue
            if (i === row || (row < 0 && selected < 0 && !String(folderModel.get(i, "fileName")).toLowerCase().endsWith(".cue"))) selected = files.length
            files.push(String(folderModel.get(i, "filePath")))
            if (files.length > 5000) {
                feedback = qsTr("В папке более 5000 аудиофайлов. Выберите меньшую папку.")
                return
            }
        }
        if (selected < 0 && row < 0 && files.length > 0) selected = 0
        if (selected < 0) { feedback = qsTr("Нет доступных аудиофайлов"); return }
        feedback = ""
        if (files[selected].toLowerCase().endsWith(".cue")) openCue(files[selected])
        else controller.playLocalFiles(folderModel.folder, files, selected)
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
        nameFilters: ["*.flac", "*.mp3", "*.ape", "*.wav", "*.m4a", "*.alac", "*.wv", "*.aac", "*.ogg", "*.oga", "*.opus", "*.cue"]
        sortField: FolderListModel.Name
        caseSensitive: false
        sortCaseSensitive: false
        showOnlyReadable: true
    }
    component ParentEntry: ItemDelegate {
        id: parentEntry
        property string description: ""
        implicitHeight: 44
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.name: description
        background: Rectangle { radius: 8; color: parentEntry.hovered || parentEntry.visualFocus ? AppTheme.panelHover : AppTheme.backgroundSecondary }
        contentItem: RowLayout {
            spacing: 10
            Icon { glyph: "chevronLeft"; size: 20; color: AppTheme.textSecondary }
            Text { text: ".."; font.bold: true; color: AppTheme.textPrimary; Layout.fillWidth: true }
        }
        ToolTip.visible: hovered
        ToolTip.text: description
    }
    component PlayingIndicator: RowLayout {
        id: indicator
        property bool audioPlaying: false
        readonly property string labelText: audioPlaying ? qsTr("Играет") : qsTr("Текущий")
        spacing: 4
        Icon { glyph: indicator.audioPlaying ? "play" : "note"; size: 18; color: AppTheme.accent }
        Badge {
            visible: indicator.audioPlaying && !!root.controller && !!root.controller.playbackSettingsController && root.controller.playbackSettingsController.bitPerfectCandidate === true
            text: "BP*"; badgeColor: AppTheme.info
            ToolTip.visible: localBpHover.hovered
            ToolTip.text: qsTr("Bit-perfect: целочисленный тракт WASAPI; физический ЦАП не измерен.")
            HoverHandler { id: localBpHover }
        }
        Text { text: indicator.labelText; color: AppTheme.accent; font.bold: true; font.pixelSize: 12 }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10
        Text { text: qsTr("Локальная музыка"); font.pixelSize: 26; font.bold: true; color: AppTheme.textPrimary; Layout.fillWidth: true }
        Text { text: qsTr("FLAC, MP3, APE, WAV, M4A/ALAC, WV, AAC, OGG, OPUS. CUE открывает альбом по дорожкам (WASAPI Exclusive/ASIO). Локальные файлы не отправляются в Яндекс и не проверяются AI-фильтром."); color: AppTheme.textSecondary; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            ModernButton { text: qsTr("Выбрать папку"); glyph: "localMusic"; onClicked: { chooser.currentFolder = folderModel.folder; chooser.open() } }
            ModernButton { text: root.cuePath.length ? qsTr("Играть альбом") : qsTr("Играть папку"); glyph: "play"; emphasized: true; enabled: !!root.controller && (root.cuePath.length ? cueTrackModel.count > 0 : folderModel.status === FolderListModel.Ready && folderModel.count > 0); onClicked: root.cuePath.length ? root.playCueAt(0) : root.playAt(-1) }
        }
        Text { text: root.cuePath || String(folderModel.folder); textFormat: Text.PlainText; color: AppTheme.textSecondary; elide: Text.ElideMiddle; Layout.fillWidth: true }
        Text { text: root.feedback || (folderModel.status !== FolderListModel.Ready ? qsTr("Чтение папки…") : folderModel.count === 0 ? qsTr("Нет папок и поддерживаемых файлов") : ""); color: AppTheme.textSecondary; wrapMode: Text.Wrap; Layout.fillWidth: true; visible: text.length > 0 }
        FollowTrackList {
            id: filesView
            objectName: "localTrackList"
            visible: root.cuePath.length === 0
            controller: root.controller
            followKey: root.controller && root.controller.currentTrackLocal ? root.pathKey(root.controller.currentLocalTrackPath) : ""
            indexResolver: function(key) {
                if (folderModel.status !== FolderListModel.Ready) return -1
                for (let i = 0; i < folderModel.count; ++i)
                    if (!folderModel.isFolder(i) && root.pathKey(folderModel.get(i, "filePath")) === key) return i
                return -1
            }
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: folderModel
            headerPositioning: ListView.InlineHeader
            header: ParentEntry {
                objectName: "localParentEntry"
                width: filesView.width
                visible: root.canGoUp
                height: visible ? implicitHeight : 0
                description: qsTr("Родительская папка")
                onClicked: root.goUp()
            }
            spacing: 4
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ItemDelegate {
                id: entry
                required property int index
                required property string fileName
                required property url fileUrl
                required property bool fileIsDir
                required property string filePath
                readonly property bool playing: !fileIsDir && filesView.followKey.length > 0 && root.pathKey(filePath) === filesView.followKey
                width: filesView.width
                implicitHeight: 44
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                background: Rectangle { radius: 8; color: entry.playing ? AppTheme.panelActive : entry.hovered || entry.visualFocus ? AppTheme.panelHover : AppTheme.backgroundSecondary; border.width: entry.playing || entry.visualFocus ? 1 : 0; border.color: AppTheme.accent }
                contentItem: RowLayout {
                    spacing: 10
                    Icon { glyph: entry.fileIsDir ? "localMusic" : "note"; size: 20; color: entry.playing ? AppTheme.accent : AppTheme.textSecondary }
                    Text { text: entry.fileName; textFormat: Text.PlainText; color: AppTheme.textPrimary; font.bold: entry.playing; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; Layout.fillWidth: true }
                    PlayingIndicator { objectName: "localPlayingIndicator"; visible: entry.playing; audioPlaying: root.audioPlaying }
                }
                onClicked: if (entry.fileIsDir) root.navigate(entry.fileUrl); else root.playAt(entry.index)
            }
        }
        FollowTrackList {
            id: cueView
            objectName: "localCueTrackList"
            visible: root.cuePath.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            controller: root.controller
            followKey: root.controller && root.controller.currentTrackLocal ? String(root.controller.currentLocalTrackKey || "") : ""
            indexResolver: function(key) {
                for (let i=0; i<cueTrackModel.count; ++i)
                    if (cueTrackModel.get(i).cueKey === key) return i
                return -1
            }
            model: cueTrackModel
            headerPositioning: ListView.InlineHeader
            header: ParentEntry {
                objectName: "cueParentEntry"
                width: cueView.width
                description: qsTr("К файлам папки")
                onClicked: root.goUp()
            }
            spacing: 4
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ItemDelegate {
                id: cueRow
                required property int index
                required property string cueKey
                required property string trackTitle
                required property string trackArtist
                required property int durationMs
                readonly property bool playing: cueView.followKey.length > 0 && cueKey === cueView.followKey
                width: cueView.width
                implicitHeight: 52
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                background: Rectangle { radius: 8; color: cueRow.playing ? AppTheme.panelActive : cueRow.hovered || cueRow.visualFocus ? AppTheme.panelHover : AppTheme.backgroundSecondary; border.width: cueRow.playing || cueRow.visualFocus ? 1 : 0; border.color: AppTheme.accent }
                contentItem: RowLayout {
                    spacing: 10
                    Text { text: String(cueRow.index + 1); color: AppTheme.textSecondary }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: cueRow.trackTitle; textFormat: Text.PlainText; color: AppTheme.textPrimary; font.bold: cueRow.playing; elide: Text.ElideRight; Layout.fillWidth: true }
                        Text { text: cueRow.trackArtist; textFormat: Text.PlainText; color: AppTheme.textSecondary; elide: Text.ElideRight; Layout.fillWidth: true; visible: text.length > 0 }
                    }
                    Text { text: root.timeLabel(cueRow.durationMs); color: AppTheme.textSecondary }
                    PlayingIndicator { objectName: "cuePlayingIndicator"; visible: cueRow.playing; audioPlaying: root.audioPlaying }
                }
                onClicked: root.playCueAt(cueRow.index)
            }
        }
    }
}
