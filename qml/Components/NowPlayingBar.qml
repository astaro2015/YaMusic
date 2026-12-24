import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Effects
import YaMusic 1.0

Rectangle {
    id: root

    property var controller

    signal expandedRequested()
    signal lyricsRequested()
    signal miniPlayerRequested()

    readonly property bool hasController:
        root.controller !== null && root.controller !== undefined

    readonly property bool hasTrack:
        root.hasController &&
        String(root.controller.currentTrackTitle || "").length > 0

    readonly property bool hardwareMuted: root.hasController && !!root.controller.playbackSettingsController && root.controller.playbackSettingsController.hardwareMuted === true
    readonly property bool volumeAdjustable: !root.hasController || !root.controller.playbackSettingsController ||
        !root.controller.playbackSettingsController.nativeOutput || root.controller.playbackSettingsController.hardwareVolumeAvailable === true || root.controller.volume < 1
    readonly property bool loading:
        root.hasController && root.controller.playbackState === 1

    readonly property bool playing:
        root.hasController && root.controller.playing

    // Дизлайк хранится в LikesService, а не в модели: пересчитываем
    // привязку по счётчику изменений, иначе кнопка не обновится.
    readonly property bool currentTrackDisliked: {
        if (!root.hasController) {
            return false
        }

        root.controller.dislikesRevision
        return root.controller.isTrackDisliked(String(root.controller.currentTrackId || ""))
    }

    readonly property bool hasPlayerAccent:
        root.hasTrack &&
        root.hasController &&
        root.controller.accentController.playerAccent !== undefined &&
        root.controller.accentController.playerAccent !== null &&
        root.controller.accentController.playerAccent.valid

    readonly property color playerAccent:
        root.hasPlayerAccent
            ? root.controller.accentController.playerAccent
            : AppTheme.accent

    // Бейджи текущего трека: AI и «Без цензуры». Считаем через контроллер,
    // ревизии пересчитывают привязку после загрузки списков.
    readonly property bool currentTopMatch: root.hasTrack && !root.currentTrackAi && root.controller.aiTopMatched === true
    readonly property bool currentTopUnconfirmed: root.hasTrack && !root.currentTrackAi &&
        !root.currentTopMatch && root.controller.aiTopUnconfirmed === true
    readonly property bool currentBitPerfect: root.hasTrack && root.playing &&
        !!root.controller.playbackSettingsController && root.controller.playbackSettingsController.bitPerfectCandidate === true

    readonly property bool currentTrackAi: {
        if (!root.hasController) {
            return false
        }

        // Пересчитываем при смене трека и после загрузки базы Slopless.
        root.controller.currentTrackId
        root.controller.aiRevision

        return root.controller.currentTrackIsAi()
    }

    readonly property bool currentTrackUncensored: {
        if (!root.hasController) {
            return false
        }
        const id = String(root.controller.currentTrackId || "")
        if (id.length === 0) {
            return false
        }
        root.controller.censorRevision
        return root.controller.isTrackUncensored(id)
    }

    height: 124

    // 108 px при широком окне, 84 px при минимальной ширине 1100.
    // Высота панели не меняется; на узком окне оставляем место тексту.
    readonly property int coverSide: Math.round(Math.min(height - 16,
        Math.max(84, 84 + (width - 1100) / 10)))

    color: AppTheme.panel

    border.color: root.hasPlayerAccent
        ? Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.26)
        : AppTheme.border

    border.width: 1
    radius: 12

    // Непрозрачная панель с отдельным акцентным слоем.
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.hasPlayerAccent
            ? Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.08)
            : "transparent"
        visible: root.hasPlayerAccent
        z: 0
    }

    // Декоративная градиентная кромка по верху панели.
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right

        height: 2

        visible: root.hasPlayerAccent

        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.0)
            }
            GradientStop {
                position: 0.5
                color: Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.5)
            }
            GradientStop {
                position: 1.0
                color: Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.0)
            }
        }
    }

    PlaylistPicker {
        id: addToPlaylistPopup

        controller: root.controller
    }

    TrackContextMenu {
        id: trackMenu

        controller: root.controller

        trackId: root.hasTrack ? String(root.controller.currentTrackId || "") : ""
        trackTitle: root.hasTrack ? String(root.controller.currentTrackTitle || "") : ""
        artist: root.hasTrack ? String(root.controller.currentTrackArtist || "") : ""
        artistId: root.hasTrack ? String(root.controller.currentTrackArtistId || "") : ""
        album: root.hasTrack ? String(root.controller.currentTrackAlbumTitle || "") : ""
        albumId: root.hasTrack ? String(root.controller.currentTrackAlbumId || "") : ""
        coverUri: root.hasTrack ? String(root.controller.currentTrackCoverUri || "") : ""
        durationMs: root.hasTrack ? Number(root.controller.duration || 0) : 0
        liked: root.hasTrack && root.controller.currentTrackLiked
        disliked: root.currentTrackDisliked
        showAdd: true

        onAddToPlaylistRequested: {
            if (!root.hasController) {
                return
            }

            addToPlaylistPopup.trackId = trackMenu.trackId
            addToPlaylistPopup.albumId = trackMenu.albumId
            addToPlaylistPopup.open()
        }
    }

    Popup {
        id: coverHoldZoom
        objectName: "coverHoldZoom"
        parent: Overlay.overlay
        visible: coverHoldArea.pressed && root.visible && root.hasTrack
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose
        padding: 0
        margins: 0
        width: cover.width * 2
        height: cover.height * 2
        x: parent ? Math.max(0, Math.min(parent.width - width,
            cover.mapToItem(parent, 0, 0).x)) : 0
        y: parent ? Math.max(0, Math.min(parent.height - height,
            cover.mapToItem(parent, 0, cover.height).y - height)) : 0
        background: Rectangle { color: AppTheme.panelSecondary }
        contentItem: Image {
            source: cover.source
            fillMode: Image.PreserveAspectCrop
            cache: true
            asynchronous: true
        }
    }

    RowLayout {
        id: bottomControls
        objectName: "bottomControls"
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 18
        anchors.topMargin: 8
        anchors.bottomMargin: 8

        spacing: 0

        RowLayout {
            id: trackInfo
            objectName: "bottomTrackInfo"

            Layout.fillWidth: true
            Layout.minimumWidth: root.coverSide + 72 + 36 + 104
            Layout.preferredWidth: 360
            Layout.maximumWidth: 430

            spacing: 12

            TapHandler {
                acceptedButtons: Qt.RightButton

                enabled: root.hasTrack

                onTapped: trackMenu.popup()
            }

            Image {
                id: cover
                objectName: "nowPlayingCover"

                Layout.minimumWidth: root.coverSide
                Layout.preferredWidth: root.coverSide
                Layout.maximumWidth: root.coverSide
                Layout.minimumHeight: root.coverSide
                Layout.preferredHeight: root.coverSide
                Layout.maximumHeight: root.coverSide
                Layout.alignment: Qt.AlignVCenter
                clip: true

                source: root.hasTrack && root.controller.currentTrackCoverUri
                    ? "image://yandex/" + root.controller.currentTrackCoverUri
                    : ""

                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true

                Rectangle {
                    anchors.fill: parent
                    radius: 9

                    color: AppTheme.panelSecondary
                    border.color: AppTheme.borderSubtle
                    border.width: 1
                    z: -1
                }
                MouseArea {
                    id: coverHoldArea
                    objectName: "coverHoldArea"
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    preventStealing: true
                    enabled: root.hasTrack && cover.status === Image.Ready
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                }
            }

            ColumnLayout {
                Layout.fillWidth: true

                spacing: 3

                Label {
                    id: titleLabel

                    Layout.fillWidth: true

                    textFormat: Text.PlainText
                    text: root.hasTrack
                        ? root.controller.currentTrackTitle
                        : "Нет воспроизводимого трека"

                    color: titleMouseArea.containsMouse && titleMouseArea.enabled
                        ? AppTheme.accent
                        : AppTheme.textPrimary
                    font.pixelSize: 14
                    font.weight: Font.DemiBold

                    elide: Text.ElideRight
                    maximumLineCount: 1

                    MouseArea {
                        id: titleMouseArea

                        anchors.fill: parent

                        hoverEnabled: true
                        enabled: root.hasTrack && root.controller &&
                            String(root.controller.currentTrackAlbumId || "").length > 0

                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                        onClicked: {
                            if (!root.controller) {
                                return
                            }

                            root.controller.loadAlbum(root.controller.currentTrackAlbumId)
                        }
                    }
                }

                ArtistLinks {
                    Layout.fillWidth: true

                    clip: true

                    artists: root.hasTrack && root.controller
                        ? root.controller.currentTrackArtists
                        : []
                    controller: root.controller
                    pixelSize: 12
                    baseColor: AppTheme.textSecondary
                }

                Label {
                    id: audioDetailsLabel
                    Layout.fillWidth: true

                    visible: root.hasTrack &&
                        root.controller &&
                        String(root.controller.currentCodec || "").length > 0

                    readonly property var settings: root.hasController ? root.controller.playbackSettingsController : null
                    text: root.controller ? root.controller.currentAudioDetails + (settings && root.playing
                        ? (settings.nativeOutput ? " · " + qsTr("Прямой вывод") : " · Shared") : "") : ""
                    color: AppTheme.textMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    ToolTip.visible: detailsHover.hovered
                    ToolTip.text: audioDetailsLabel.text + (audioDetailsLabel.settings
                        ? "\n" + audioDetailsLabel.settings.audioOutputStatus + "\n" +
                          (audioDetailsLabel.settings.nativeOutput ? qsTr("Bit-perfect до ЦАП не подтверждён измерением.") : qsTr("Системный микшер: Bit-perfect не гарантируется.")) : "")
                    HoverHandler { id: detailsHover }

                }

                Row {
                    Layout.fillWidth: true

                    visible: root.hasTrack && (root.currentTrackAi || root.currentTrackUncensored || root.currentBitPerfect || root.currentTopMatch || root.currentTopUnconfirmed)
                    spacing: 4

                    Badge {
                        objectName: "aiCheckUnconfirmedBadge"
                        visible: root.currentTopUnconfirmed
                        text: qsTr("AI: не определено")
                        badgeColor: AppTheme.textMuted
                        ToolTip.visible: topUnconfirmedHover.hovered
                        ToolTip.text: root.hasController ? root.controller.aiTopStatus : ""
                        HoverHandler { id: topUnconfirmedHover }
                    }
                    Badge {
                        visible: root.currentTopMatch
                        text: "AI?"
                        badgeColor: AppTheme.warning
                        ToolTip.visible: topHover.hovered
                        ToolTip.text: qsTr("iimuzyka.top: совпадение карточки одного из исполнителей; не доказательство генерации трека, не блокирует")
                        HoverHandler { id: topHover }
                    }
                    Badge {
                        objectName: "bitPerfectBadge"
                        visible: root.currentBitPerfect
                        text: "BP*"
                        badgeColor: AppTheme.info
                        ToolTip.visible: bpHover.hovered
                        ToolTip.text: qsTr("Bit-perfect: целочисленный прямой тракт, формат WASAPI подтверждён, пропуски не обнаружены. Физический выход ЦАП не измерен.")
                        HoverHandler { id: bpHover }
                    }

                    Badge {
                        visible: root.currentTrackAi
                        text: "AI"
                        badgeColor: AppTheme.warning
                        ToolTip.visible: aiBadgeHover.hovered
                        ToolTip.text: {
                            if (!root.hasController) return ""
                            root.controller.aiRevision
                            root.controller.currentTrackId
                            return root.controller.currentAiReason() + " — " + qsTr("отметка, не анализ звука")
                        }
                        HoverHandler { id: aiBadgeHover }
                    }

                    Badge {
                        visible: root.currentTrackUncensored
                        text: "Без цензуры"
                        badgeColor: AppTheme.info
                    }
                }
            }

            Item {
                id: likeButton

                Layout.preferredWidth: 36
                Layout.preferredHeight: 36

                visible: root.hasTrack

                Rectangle {
                    anchors.fill: parent
                    radius: 18

                    color: likeMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    opacity: likeMouseArea.containsMouse ? 1 : 0

                    Behavior on opacity {
                        NumberAnimation { duration: 100 }
                    }
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: root.controller && root.controller.currentTrackLiked ? "heartFilled" : "heart"
                    color: root.controller && root.controller.currentTrackLiked
                        ? AppTheme.accent
                        : AppTheme.textSecondary
                    size: 22
                    strokeWidth: 1.7

                    Behavior on color {
                        ColorAnimation { duration: 120 }
                    }
                }

                MouseArea {
                    id: likeMouseArea

                    anchors.fill: parent

                    hoverEnabled: true

                    enabled: root.hasTrack && root.hasController &&
                        String(root.controller.currentTrackId || "").length > 0

                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                    onClicked: {
                        if (!root.controller) {
                            return
                        }

                        const trackId = String(root.controller.currentTrackId || "")

                        if (trackId.length === 0) {
                            return
                        }

                        root.controller.toggleLike(trackId, root.controller.currentTrackLiked)
                    }
                }

                PlayerTip {
                    text: root.controller && root.controller.currentTrackLiked
                        ? qsTr("Убрать из «Мне нравится»")
                        : qsTr("Мне нравится")
                    target: likeMouseArea
                }
            }

            Item {
                id: dislikeButton

                Layout.preferredWidth: 36
                Layout.preferredHeight: 36

                visible: root.hasTrack

                Rectangle {
                    anchors.fill: parent
                    radius: 18

                    color: dislikeMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    opacity: dislikeMouseArea.containsMouse ? 1 : 0

                    Behavior on opacity {
                        NumberAnimation { duration: 100 }
                    }
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "heartOff"
                    color: root.currentTrackDisliked
                        ? AppTheme.accent
                        : AppTheme.textSecondary
                    size: 22
                    strokeWidth: 1.7

                    Behavior on color {
                        ColorAnimation { duration: 120 }
                    }
                }

                MouseArea {
                    id: dislikeMouseArea

                    anchors.fill: parent

                    enabled: root.hasTrack && root.hasController &&
                        String(root.controller.currentTrackId || "").length > 0

                    hoverEnabled: true
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                    onClicked: {
                        if (!root.controller) {
                            return
                        }

                        const trackId = String(root.controller.currentTrackId || "")

                        if (trackId.length === 0) {
                            return
                        }

                        root.controller.toggleDislike(trackId, root.currentTrackDisliked)
                    }
                }

                PlayerTip {
                    text: root.currentTrackDisliked
                        ? qsTr("Убрать дизлайк")
                        : qsTr("Не нравится")
                    target: dislikeMouseArea
                }
            }
        }

        Item {
            Layout.preferredWidth: 18
        }

        ColumnLayout {
            id: centerControls
            objectName: "bottomTransport"

            Layout.alignment: Qt.AlignVCenter
            Layout.fillWidth: true
            Layout.minimumWidth: 250
            Layout.preferredWidth: 470

            spacing: 7

            RowLayout {
                Layout.alignment: Qt.AlignHCenter

                spacing: 8

                Item {
                    Layout.minimumWidth: 38
                    Layout.preferredWidth: 38
                    Layout.maximumWidth: 38
                    Layout.preferredHeight: 38

                    Rectangle {
                        anchors.fill: parent
                        radius: 19

                        color: shuffleMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    }

                    Icon {
                        anchors.centerIn: parent

                        glyph: "shuffle"
                        color: root.controller && root.controller.shuffleEnabled
                            ? root.playerAccent
                            : AppTheme.textSecondary
                        size: 20
                        strokeWidth: 1.7
                    }

                    MouseArea {
                        id: shuffleMouseArea

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: {
                            if (root.controller) {
                                root.controller.toggleShuffle()
                            }
                        }
                    }

                    PlayerTip {
                        text: qsTr("Перемешать")
                        target: shuffleMouseArea
                    }
                }

                Item {
                    Layout.minimumWidth: 42
                    Layout.preferredWidth: 42
                    Layout.maximumWidth: 42
                    Layout.preferredHeight: 42

                    Rectangle {
                        anchors.fill: parent
                        radius: 21

                        color: previousMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    }

                    Icon {
                        anchors.centerIn: parent

                        glyph: "prev"
                        color: AppTheme.textPrimary
                        size: 28
                        strokeWidth: 1.9
                    }

                    MouseArea {
                        id: previousMouseArea

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: {
                            if (root.controller) {
                                root.controller.previous()
                            }
                        }
                    }

                    PlayerTip {
                        text: qsTr("Предыдущий трек")
                        target: previousMouseArea
                    }
                }

                Item {
                    Layout.minimumWidth: 50
                    Layout.preferredWidth: 50
                    Layout.maximumWidth: 50
                    Layout.preferredHeight: 50

                    // Мягкое пульсирующее свечение вокруг кнопки при воспроизведении.
                    // В QtQuick.Effects свечение реализуется цветной тенью
                    // с размытием (shadowColor=акцент, амплитуда анимируется).
                    MultiEffect {
                        id: playGlow

                        anchors.fill: parent
                        source: playButton
                        shadowEnabled: true
                        shadowBlur: 0.7
                        shadowColor: root.playerAccent
                        shadowHorizontalOffset: 0
                        shadowVerticalOffset: 0
                        shadowOpacity: root.playing ? glowStrengthHolder.value : 0

                        Behavior on shadowOpacity {
                            NumberAnimation { duration: 250 }
                        }
                    }

                    // Посредник для плавной пульсации амплитуды свечения.
                    QtObject {
                        id: glowStrengthHolder
                        property real value: 0.45
                    }

                    SequentialAnimation {
                        id: pulseGlowAnim
                        loops: Animation.Infinite
                        running: root.playing

                        NumberAnimation {
                            target: glowStrengthHolder
                            property: "value"
                            from: 0.25
                            to: 0.75
                            duration: 1300
                            easing.type: Easing.InOutSine
                        }
                        NumberAnimation {
                            target: glowStrengthHolder
                            property: "value"
                            from: 0.75
                            to: 0.25
                            duration: 1300
                            easing.type: Easing.InOutSine
                        }
                    }

                    Rectangle {
                        id: playButton
                        anchors.fill: parent
                        radius: 25
                        color: root.playerAccent
                    }

                    Icon {
                        anchors.centerIn: parent

                        glyph: root.loading ? "note" : (root.playing ? "pause" : "play")
                        color: AppTheme.accentOn
                        size: root.playing ? 22 : 21
                    }

                    MouseArea {
                        id: playMouseArea

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: {
                            if (!root.controller || root.loading) {
                                return
                            }

                            if (root.playing) {
                                root.controller.pause()
                            } else {
                                root.controller.play()
                            }
                        }
                    }

                    PlayerTip {
                        text: root.loading
                            ? qsTr("Загрузка")
                            : (root.playing ? qsTr("Пауза") : qsTr("Воспроизвести"))
                        target: playMouseArea
                    }
                }

                Item {
                    Layout.minimumWidth: 42
                    Layout.preferredWidth: 42
                    Layout.maximumWidth: 42
                    Layout.preferredHeight: 42

                    Rectangle {
                        anchors.fill: parent
                        radius: 21

                        color: nextMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    }

                    Icon {
                        anchors.centerIn: parent

                        glyph: "next"
                        color: AppTheme.textPrimary
                        size: 28
                        strokeWidth: 1.9
                    }

                    MouseArea {
                        id: nextMouseArea

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: {
                            if (root.controller) {
                                root.controller.next()
                            }
                        }
                    }

                    PlayerTip {
                        text: qsTr("Следующий трек")
                        target: nextMouseArea
                    }
                }

                Item {
                    Layout.minimumWidth: 38
                    Layout.preferredWidth: 38
                    Layout.maximumWidth: 38
                    Layout.preferredHeight: 38

                    Rectangle {
                        anchors.fill: parent
                        radius: 19

                        color: repeatMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                    }

                    Icon {
                        anchors.centerIn: parent

                        glyph: root.controller && root.controller.repeatMode === 1 ? "repeatOne" : "repeat"
                        color: root.controller && root.controller.repeatMode !== 0
                            ? root.playerAccent
                            : AppTheme.textSecondary
                        size: 19
                        strokeWidth: 1.7
                    }

                    MouseArea {
                        id: repeatMouseArea

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: {
                            if (root.controller) {
                                root.controller.cycleRepeat()
                            }
                        }
                    }

                    PlayerTip {
                        text: {
                            const mode = root.controller ? root.controller.repeatMode : 0

                            if (mode === 1) {
                                return qsTr("Повтор трека")
                            }
                            if (mode === 2) {
                                return qsTr("Повтор списка")
                            }
                            return qsTr("Повтор выключен")
                        }
                        target: repeatMouseArea
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true

                spacing: 8

                Label {
                    Layout.preferredWidth: 38

                    text: AppTheme.formatTime(root.controller ? root.controller.position : 0)
                    color: AppTheme.textMuted
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignRight
                }

                Item {
                    id: progressArea

                    Layout.fillWidth: true
                    Layout.preferredHeight: 16

                    readonly property real progress: root.controller && root.controller.duration > 0
                        ? Math.max(0, Math.min(1, root.controller.position / root.controller.duration))
                        : 0
                    // Keep the cover hue while making the played portion readable.
                    readonly property color progressColor: Qt.hsla(
                        root.playerAccent.hslHue, root.playerAccent.hslSaturation,
                        AppTheme.dark ? Math.max(0.65, root.playerAccent.hslLightness)
                                      : Math.min(0.40, root.playerAccent.hslLightness), 1)

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right

                        height: progressMouse.containsMouse ? 6 : 4
                        radius: height / 2

                        Behavior on height { NumberAnimation { duration: 120 } }

                        color: AppTheme.panelSecondary

                        Rectangle {
                            width: parent.width * progressArea.progress

                            height: parent.height
                            radius: height / 2

                            color: progressArea.progressColor
                        }
                    }

                    Rectangle {
                        width: progressMouse.containsMouse ? 12 : 8
                        height: width
                        radius: width / 2
                        x: Math.max(0, Math.min(parent.width - width,
                            parent.width * progressArea.progress - width / 2))
                        anchors.verticalCenter: parent.verticalCenter
                        color: AppTheme.textPrimary
                        border.width: 1
                        border.color: AppTheme.panel
                        visible: !!root.controller && root.controller.duration > 0

                        Behavior on width { NumberAnimation { duration: 120 } }
                    }

                    MouseArea {
                        id: progressMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        onClicked: function(mouse) {
                            if (!root.controller || root.controller.duration <= 0) {
                                return
                            }

                            const ratio = Math.max(0, Math.min(1, mouse.x / width))

                            root.controller.seek(Math.round(root.controller.duration * ratio))
                        }
                    }
                }

                Label {
                    Layout.preferredWidth: 38

                    text: AppTheme.formatTime(root.controller ? root.controller.duration : 0)
                    color: AppTheme.textMuted
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignLeft
                }
            }
        }

        Item {
            Layout.preferredWidth: 18
        }

        RowLayout {
            id: rightControls
            objectName: "bottomRightControls"
            Layout.fillWidth: true
            // Five icon buttons, normalization, slider and seven gaps.
            Layout.minimumWidth: 5 * 38 + 66 + 45 + 7 * spacing
            Layout.preferredWidth: 360
            Layout.maximumWidth: 430

            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            Item {
                Layout.minimumWidth: 38
                Layout.preferredWidth: 38
                Layout.maximumWidth: 38
                Layout.preferredHeight: 38

                visible: root.hasTrack

                Rectangle {
                    anchors.fill: parent
                    radius: 19

                    color: downloadMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                }

                Icon {
                    id: downloadIcon

                    anchors.centerIn: parent

                    property int dlState:
                        root.hasController && root.controller.downloadService
                            ? (root.controller.downloadService.activeTrackId === String(root.controller.currentTrackId || "") ? root.controller.downloadService.state : 0)
                            : 0

                    glyph: downloadIcon.dlState === 1 ? "downloadBusy" : downloadIcon.dlState === 2 ? "downloadDone" : downloadIcon.dlState === 3 ? "downloadError" : "download"
                    color: downloadIcon.dlState === 2
                        ? AppTheme.accent
                        : (downloadIcon.dlState === 3 ? AppTheme.error : AppTheme.textSecondary)
                    size: 20
                }

                MouseArea {
                    id: downloadMouseArea

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    enabled: root.hasTrack && root.hasController && !root.controller.currentTrackLocal

                    onClicked: {
                        if (!root.controller) {
                            return
                        }

                        root.controller.downloadCurrentTrack()
                    }
                }

                PlayerTip {
                    text: {
                        const state = downloadIcon.dlState

                        if (state === 1) {
                            return qsTr("Скачивание…")
                        }
                        if (state === 2) {
                            return qsTr("Скачано")
                        }
                        if (state === 3) {
                            return qsTr("Повторить скачивание")
                        }
                        return qsTr("Скачать трек")
                    }
                    target: downloadMouseArea
                }
            }

            Item {
                Layout.minimumWidth: 38
                Layout.preferredWidth: 38
                Layout.maximumWidth: 38
                Layout.preferredHeight: 38

                visible: root.hasTrack

                Rectangle {
                    anchors.fill: parent
                    radius: 19

                    color: lyricsMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "lyrics"
                    color: AppTheme.textSecondary
                    size: 19
                    strokeWidth: 1.7
                }

                MouseArea {
                    id: lyricsMouseArea

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    enabled: root.hasTrack && !root.controller.currentTrackLocal
                    onClicked: root.lyricsRequested()
                }

                PlayerTip {
                    text: qsTr("Текст песни")
                    target: lyricsMouseArea
                }
            }

            Item {
                Layout.minimumWidth: 38
                Layout.preferredWidth: 38
                Layout.maximumWidth: 38
                Layout.preferredHeight: 38

                Rectangle {
                    anchors.fill: parent
                    radius: 19

                    color: volumeMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: root.controller && root.controller.volume > 0 && !root.hardwareMuted ? "volume" : "volumeOff"
                    color: AppTheme.textSecondary
                    size: 20
                }

                MouseArea {
                    id: volumeMouseArea
                    enabled: root.volumeAdjustable

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: {
                        if (!root.controller) {
                            return
                        }

                        if (!root.hardwareMuted) root.controller.toggleVolumeSilence()
                    }
                }

                PlayerTip {
                    text: root.hardwareMuted ? qsTr("Аппаратный Mute включён в Windows; снимите его в системном регуляторе") : root.controller && root.controller.volume > 0
                        ? qsTr("Выключить звук")
                        : qsTr("Включить звук")
                    target: volumeMouseArea
                }
            }

            ModernButton {
                id: normalizationButton
                readonly property var settings: root.hasController ? root.controller.playbackSettingsController : null
                readonly property int normState: settings ? settings.normalizationState : 0
                Layout.minimumWidth: 66
                Layout.preferredWidth: 66
                Layout.maximumWidth: 66
                Layout.preferredHeight: 46
                padding: 2
                leftPadding: 2
                rightPadding: 2
                topPadding: 2
                bottomPadding: 2
                checkable: true
                enabled: !!settings && !settings.nativeOutput
                checked: enabled && settings.normalizationEnabled
                onClicked: if (enabled) settings.normalizationEnabled = checked
                Accessible.name: qsTr("Нормализация громкости")
                background: Rectangle {
                    radius: width / 2
                    color: normalizationButton.enabled && normalizationButton.hovered ? AppTheme.panelHover : "transparent"
                    border.width: normalizationButton.visualFocus ? 2 : 0
                    border.color: AppTheme.accent
                }
                contentItem: Item {
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        glyph: "normalization"
                        size: 23
                        color: !normalizationButton.checked ? AppTheme.textSecondary
                            : normalizationButton.normState === 5 ? "#ef6262"
                            : (normalizationButton.normState === 2 || normalizationButton.normState === 6) ? "#e5ad55"
                            : AppTheme.accent
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        text: normalizationButton.settings ? normalizationButton.settings.normalizationDisplay : "—"
                        font.pixelSize: 11
                        color: normalizationButton.checked ? AppTheme.textPrimary : AppTheme.textSecondary
                    }
                }
                ToolTip.visible: hovered
                ToolTip.delay: 350
                ToolTip.text: settings ? settings.normalizationStatus : qsTr("Нормализация громкости")
            }

            ModernSlider {
                id: volumeSlider
                enabled: root.volumeAdjustable
                accentColor: root.playerAccent

                Layout.minimumWidth: 45
                Layout.preferredWidth: 83
                Layout.maximumWidth: 105

                from: 0
                to: 1

                value: root.controller ? root.controller.volume : 0

                onMoved: {
                    if (root.controller) {
                        root.controller.setVolume(value)
                    }
                }
            }

            Item {
                Layout.minimumWidth: 38
                Layout.preferredWidth: 38
                Layout.maximumWidth: 38
                Layout.preferredHeight: 38

                Rectangle {
                    anchors.fill: parent
                    radius: 19

                    color: miniMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "mini"
                    color: AppTheme.textSecondary
                    size: 18
                    strokeWidth: 1.7
                }

                MouseArea {
                    id: miniMouseArea

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: root.miniPlayerRequested()
                }

                PlayerTip {
                    text: qsTr("Мини-плеер")
                    target: miniMouseArea
                }
            }

            Item {
                Layout.minimumWidth: 38
                Layout.preferredWidth: 38
                Layout.maximumWidth: 38
                Layout.preferredHeight: 38

                Rectangle {
                    anchors.fill: parent
                    radius: 19

                    color: expandMouseArea.containsMouse ? AppTheme.panelHover : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "expand"
                    color: AppTheme.textSecondary
                    size: 18
                    strokeWidth: 1.7
                }

                MouseArea {
                    id: expandMouseArea

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onClicked: root.expandedRequested()
                }

                PlayerTip {
                    text: qsTr("Развернуть плеер")
                    target: expandMouseArea
                    alignRight: true
                }
            }
        }
    }
}
