import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import QtQuick.Window
import QtMultimedia
import YaMusic 1.0

// Компактное отдельное окно поверх других окон: диск-обложка, название,
// артист и кнопки управления. Живёт в собственном QQuickWindow, но делит
// с основным окном один QQmlEngine, поэтому видит AppTheme-сингилтон,
// контекстные свойства и image-провайдер "yandex".
Window {
    id: root

    property var controller

    readonly property int miniTheme: root.hasController && root.controller.themeController
        ? Number(root.controller.themeController.miniTheme || 0) : 0
    readonly property bool meterMode: miniTheme >= 3 && miniTheme <= 6
    readonly property int meterAlgorithm: root.hasController && root.controller.themeController
        ? Number(root.controller.themeController.miniMeterMode || 0) : 0
    readonly property string meterAlgorithmLabel: meterAlgorithm === 1 ? "Peak" : meterAlgorithm === 2 ? "VU/RMS" : "RMS"
    onMeterAlgorithmChanged: meterValues = []
    readonly property color miniPanel: miniTheme === 3 ? "#302a21" : miniTheme === 4 ? "#101011" : miniTheme === 5 ? "#080a0b" : miniTheme === 6 ? "#201a14" : miniTheme === 1 ? "#e6e9ef" : miniTheme === 2 ? "#1e2030" : AppTheme.panel
    readonly property color miniText: miniTheme === 3 ? "#f2dfb6" : miniTheme === 4 ? "#e6e3db" : miniTheme === 5 ? "#d5e9f1" : miniTheme === 6 ? "#f4dfb9" : miniTheme === 1 ? "#4c4f69" : miniTheme === 2 ? "#cad3f5" : AppTheme.textPrimary
    readonly property color miniSecondary: miniTheme === 3 ? "#cbb78f" : miniTheme === 4 ? "#bbb8ad" : miniTheme === 5 ? "#94c895" : miniTheme === 6 ? "#d4b68b" : miniTheme === 1 ? "#5c5f77" : miniTheme === 2 ? "#b8c0e0" : AppTheme.textSecondary
    readonly property color miniSurface: miniTheme === 3 ? "#534331" : miniTheme === 4 ? "#353637" : miniTheme === 5 ? "#233c42" : miniTheme === 6 ? "#5c4127" : miniTheme === 1 ? "#ccd0da" : miniTheme === 2 ? "#363a4f" : AppTheme.surface
    readonly property color miniAccent: miniTheme === 3 ? "#d5b675" : miniTheme === 4 ? "#e1b095" : miniTheme === 5 ? "#42bcf1" : miniTheme === 6 ? "#e9ad55" : miniTheme === 1 ? "#1e66f5" : miniTheme === 2 ? "#8aadf4" : AppTheme.accent
    readonly property color miniOnAccent: meterMode ? "#24201b" : miniTheme === 1 ? "white" : miniTheme === 2 ? "#181926" : AppTheme.accentOn
    readonly property bool meterActive: visible && meterMode && playing && visibility !== Window.Minimized
    readonly property bool meterRendering: meterActive && hasController && controller.miniMeterRendering === true
    property var meterValues: []
    property bool meterMixEstimated: false
    function updateMeterSubscription() {
        meterValues = []
        if (hasController && typeof controller.setMiniMeterWindow === "function")
            controller.setMiniMeterWindow(root, meterActive)

    }
    onMeterActiveChanged: updateMeterSubscription()
    onMeterRenderingChanged: if (!meterRendering) meterValues = []
    Component.onCompleted: updateMeterSubscription()
    onControllerChanged: updateMeterSubscription()
    onPlayingChanged: if (!playing) meterValues = []
    onCurrentTrackIdChanged: meterValues = []
    Timer {
        interval: 100; repeat: true; running: root.meterRendering && root.hasController
        onTriggered: {
            root.meterMixEstimated = typeof root.controller.miniMeterMixEstimated === "function" && root.controller.miniMeterMixEstimated()
            root.meterValues = typeof root.controller.miniMeterLevels === "function" ? root.controller.miniMeterLevels() : []
        }
    }
    readonly property int designWidth: meterMode ? 800 : 500
    readonly property int designHeight: meterMode ? 440 : 164
    property rect workArea: Qt.rect(0, 0, 0, 0)
    readonly property real fitScale: workArea.width > 0 && workArea.height > 0
        ? Math.min(1, workArea.width / designWidth, workArea.height / designHeight) : 1
    width: Math.floor(designWidth * fitScale)
    height: Math.floor(designHeight * fitScale)
    function updateWorkArea() {
        if (hasController && typeof controller.miniWindowWorkArea === "function")
            workArea = controller.miniWindowWorkArea(root)
    }
    function fitPosition() {
        if (!visible || workArea.width <= 0 || workArea.height <= 0) return
        x = Math.max(workArea.x, Math.min(x, workArea.x + workArea.width - width))
        y = Math.max(workArea.y, Math.min(y, workArea.y + workArea.height - height))
    }
    onScreenChanged: { updateWorkArea(); Qt.callLater(fitPosition) }
    onWidthChanged: Qt.callLater(fitPosition)
    onHeightChanged: Qt.callLater(fitPosition)
    onVisibleChanged: if (visible) { updateWorkArea(); Qt.callLater(fitPosition) }


    // Поверх других окон, без рамки и без кнопки в таск-баре.
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    visible: false
    modality: Qt.NonModal

    readonly property bool hasController:
        root.controller !== null && root.controller !== undefined

    readonly property bool hasTrack:
        root.hasController &&
        String(root.controller.currentTrackTitle || "").length > 0

    readonly property bool playing:
        root.hasController && root.controller.playing

    readonly property bool hasPlayerAccent:
        root.hasTrack &&
        root.hasController &&
        root.controller.accentController &&
        root.controller.accentController.playerAccent !== undefined &&
        root.controller.accentController.playerAccent !== null &&
        root.controller.accentController.playerAccent.valid

    readonly property color playerAccent:
        root.hasPlayerAccent
            ? root.controller.accentController.playerAccent
            : root.miniAccent

    readonly property string currentTrackId:
        root.hasController ? String(root.controller.currentTrackId || "") : ""

    readonly property bool currentTopMatch: root.hasTrack && !root.currentTrackAi && root.controller.aiTopMatched === true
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

    readonly property bool currentTrackLiked:
        root.hasController && root.controller.currentTrackLiked

    // Дизлайк хранится в LikesService, а не в модели: пересчитываем
    // привязку по счётчику изменений, иначе кнопка не обновится.
    readonly property bool currentTrackDisliked: {
        if (!root.hasController) {
            return false
        }
        root.controller.dislikesRevision
        return root.controller.isTrackDisliked(root.currentTrackId)
    }

    // Расширенный плеер по клику на обложку.
    signal expandedRequested()

    // Переход в большое окно плеера по отдельной кнопке.
    signal expandRequested()

    // Закрытие мини-плеера по «×»: возврат в основное окно.
    signal closeRequested()

    function showPlayer() {
        root.show()
        root.raise()
        root.requestActivate()
    }

    function hidePlayer() {
        root.visible = false
    }

    Rectangle {
        id: miniCard
        objectName: "miniCard"
        anchors.centerIn: parent
        width: root.designWidth - 12
        height: root.designHeight - 12
        scale: root.fitScale
        radius: 16

        color: root.miniPanel

        border.width: 1
        border.color: root.miniTheme === 0 && root.hasPlayerAccent
            ? Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.40)
            : root.miniTheme === 0 ? AppTheme.border : root.miniSurface

        // Непрозрачная карточка: акцент добавляем отдельным слоем,
        // чтобы окно выглядело живым, но не просвечивало насквозь.
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: root.hasPlayerAccent
                ? Qt.rgba(root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.12)
                : "transparent"
            visible: root.miniTheme === 0 && root.hasPlayerAccent
            z: 0
        }

        // Перетаскивание окна за фон и заголовок. Объявлен первым, чтобы
        // лежать под кнопками и обложкой и не перехватывать их клики.
        MouseArea {
            id: dragArea

            anchors.fill: parent
            cursorShape: Qt.ArrowCursor

            property var dragOffset: null

            onPressed: function(mouse) {
                dragOffset = Qt.point(mouse.x, mouse.y)
            }

            onMouseXChanged: {
                if (dragOffset) {
                    root.setX(root.x + (mouseX - dragOffset.x) * root.fitScale)
                }
            }

            onMouseYChanged: {
                if (dragOffset) {
                    root.setY(root.y + (mouseY - dragOffset.y) * root.fitScale)
                }
            }

            onReleased: {
                dragOffset = null
                root.updateWorkArea(); root.fitPosition()
            }
            onCanceled: dragOffset = null
        }

        // Кадр обрезает только края диска, оставляя этикетку целиком.
        Item {
            id: vinylViewport
            objectName: "miniVinylViewport"
            visible: !root.meterMode
            anchors.left: parent.left
            anchors.leftMargin: 16
            width: vinylDisc.width
            height: progressTrack.y - 6
            clip: true

            Rectangle {
                id: vinylDisc
                objectName: "miniDiscSlot"
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 4
                width: 184
                height: width
                radius: width / 2
                border.width: 1
                border.color: "#383a3f"
                antialiasing: true
                gradient: Gradient {
                    GradientStop { position: 0; color: "#25272b" }
                    GradientStop { position: 0.45; color: "#101113" }
                    GradientStop { position: 0.75; color: "#191b1e" }
                    GradientStop { position: 1; color: "#0c0d0f" }
                }
                Item {
                    id: vinylGrooves
                    objectName: "miniVinylGrooves"
                    anchors.fill: parent
                    readonly property real phase: spinHolder.angle * Math.PI / 180
                    readonly property bool animating: root.hasTrack && root.playing && !root.meterMode && root.visible
                    readonly property int count: 24
                    readonly property real innerRadius: cover.width / 2 + 4
                    readonly property real grooveStep: (width / 2 - 3 - innerRadius) / count

                    function traceGrooves(ctx, center, offset, start, end) {
                        const xFactor = Math.cos(start), yFactor = Math.sin(start)
                        ctx.beginPath()
                        for (let i = 0; i < count; ++i) {
                            const radius = innerRadius + grooveStep * (i + 0.5) + offset
                            ctx.moveTo(center + radius * xFactor, center + radius * yFactor)
                            ctx.arc(center, center, radius, start, end)
                        }
                    }

                    Canvas {
                        anchors.fill: parent
                        antialiasing: true
                        onPaint: {
                            const ctx = getContext("2d")
                            const center = width / 2
                            ctx.reset()
                            vinylGrooves.traceGrooves(ctx, center, 0, 0, 2 * Math.PI)
                            ctx.lineWidth = 1
                            ctx.strokeStyle = "#050608"
                            ctx.stroke()
                            vinylGrooves.traceGrooves(ctx, center, 0.65, 0, 2 * Math.PI)
                            ctx.lineWidth = 0.55
                            ctx.strokeStyle = "rgba(110,119,132,0.43)"
                            ctx.stroke()
                        }
                    }

                    // Текстура бликов рисуется один раз, при вращении меняется только её положение и яркость.
                    Canvas {
                        anchors.fill: parent
                        antialiasing: true
                        rotation: 4 * Math.sin(vinylGrooves.phase)
                        opacity: 0.72 + 0.20 * Math.sin(2 * vinylGrooves.phase)
                        onPaint: {
                            const ctx = getContext("2d")
                            const center = width / 2
                            ctx.reset()
                            for (let side = 0; side < 2; ++side) {
                                const angle = -Math.PI / 4 + side * Math.PI
                                const dx = Math.cos(angle) * center
                                const dy = Math.sin(angle) * center
                                const shine = ctx.createLinearGradient(center + dx - dy * 0.34, center + dy + dx * 0.34,
                                                                       center + dx + dy * 0.34, center + dy - dx * 0.34)
                                shine.addColorStop(0, "transparent")
                                shine.addColorStop(0.5, side === 0 ? "#a2b3c9" : "#6e7d93")
                                shine.addColorStop(1, "transparent")
                                ctx.strokeStyle = shine
                                ctx.lineWidth = 0.9
                                vinylGrooves.traceGrooves(ctx, center, 0.65, angle - 0.45, angle + 0.45)
                                ctx.stroke()
                            }
                        }
                    }
                }

                Image {
                    id: cover
                    objectName: "miniVinylLabel"

                    anchors.centerIn: parent
                    width: 84
                    height: width

                    source: root.hasTrack && root.controller.currentTrackCoverUri
                        ? "image://yandex/circle/" + root.controller.currentTrackCoverUri
                        : ""

                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    smooth: true

                    transform: Rotation {
                        origin.x: cover.width / 2
                        origin.y: cover.height / 2
                        angle: spinHolder.angle
                    }

                    // Пока артворк не загрузился — плэйсхолдер круга.
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: parent.height
                        radius: width / 2
                        visible: cover.status !== Image.Ready
                        color: root.miniSurface

                        Icon {
                            anchors.centerIn: parent
                            glyph: "note"
                            color: root.miniSecondary
                            size: 24
                            strokeWidth: 1.7
                        }
                    }
                }

                // Плавное вращение угла картинки.
                QtObject {
                    id: spinHolder
                    property real angle: 0
                }

                SequentialAnimation {
                    id: spinAnim
                    loops: Animation.Infinite
                    running: vinylGrooves.animating

                    NumberAnimation {
                        target: spinHolder
                        property: "angle"
                        from: 0
                        to: 360
                        duration: 6000
                        easing.type: Easing.Linear
                    }
                }

                // Центр (отверстие) пластинки.
                Rectangle {
                    id: discHole

                    anchors.centerIn: parent
                    width: 10
                    height: 10
                    radius: width / 2
                    color: "#0a0a0a"
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.3)
                }

            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.expandedRequested()
            }
        }

        // Yamaha: two channels behind one glass panel, with metal rails.
        Rectangle {
            visible: root.miniTheme === 4
            anchors.fill: meterRow
            color: "#090909"; radius: 3
            border.color: "#626461"; border.width: 1
        }
        Row {
            id: meterRow
            objectName: "miniMeterRow"
            visible: root.meterMode
            anchors.top: parent.top; anchors.topMargin: 12
            anchors.left: parent.left; anchors.right: parent.right
            anchors.leftMargin: 16; anchors.rightMargin: 16
            height: 304; spacing: root.miniTheme === 4 ? 0 : 12
            AnalogLevelMeter {
                width: (meterRow.width - meterRow.spacing) / 2; height: meterRow.height
                dialStyle: root.miniTheme; channelLabel: "LEFT"
                available: root.meterValues.length === 2
                level: available ? Number(root.meterValues[0]) : 0
            }
            AnalogLevelMeter {
                width: (meterRow.width - meterRow.spacing) / 2; height: meterRow.height
                dialStyle: root.miniTheme; channelLabel: "RIGHT"
                available: root.meterValues.length === 2
                level: available ? Number(root.meterValues[1]) : 0
            }
        }
        Rectangle {
            visible: root.miniTheme === 4
            x: meterRow.x; y: meterRow.y
            width: meterRow.width; height: 7
            gradient: Gradient {
                GradientStop { position: 0; color: "#c2c5bd" }
                GradientStop { position: 0.35; color: "#777d78" }
                GradientStop { position: 1; color: "#282c2b" }
            }
        }
        Rectangle {
            visible: root.miniTheme === 4
            x: meterRow.x; y: meterRow.y + meterRow.height - height
            width: meterRow.width; height: 7
            gradient: Gradient {
                GradientStop { position: 0; color: "#242725" }
                GradientStop { position: 1; color: "#9ba198" }
            }
        }
        Text {
            id: meterStatus
            objectName: "miniMeterStatus"
            visible: root.meterMode
            x: 64; y: meterRow.y + meterRow.height + 5
            width: parent.width - 128; height: 16
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: root.meterValues.length === 2 ? (root.meterMixEstimated
                ? qsTr("Crossfade · %1 L/R · dBFS (оценка)").arg(root.meterAlgorithmLabel)
                : qsTr("PCM · %1 L/R · dBFS").arg(root.meterAlgorithmLabel)) : qsTr("PCM · нет данных уровня")
            color: root.miniSecondary; font.pixelSize: 11
        }

        // Three independent columns: metadata, centered transport, right-hand volume.
        Item {
            id: meterControlsHost
            objectName: "meterControlsHost"
            visible: root.meterMode
            x: parent.width - width - 16
            y: transportControls.y + (transportControls.height - height) / 2
            width: 228; height: 26
            Item {
                objectName: "miniVolumeRow"
                x: parent.width - width; y: 0
                width: 208; height: 26
                Icon { x: 0; glyph: root.hasController && !!root.controller.playbackSettingsController && root.controller.playbackSettingsController.hardwareMuted === true ? "volumeOff" : "volume"; color: root.miniSecondary; size: 20; anchors.verticalCenter: parent.verticalCenter }
                ModernSlider {
                    objectName: "miniMeterVolume"
                    x: 25; y: 0
                    width: 136; height: 26
                    from: 0; to: 1
                    accentColor: root.miniAccent
                    trackColor: root.miniSurface
                    disabledColor: root.miniSecondary
                    focusColor: root.miniText
                    hoverColor: root.miniAccent
                    enabled: root.hasController && (!root.controller.playbackSettingsController ||
                        !root.controller.playbackSettingsController.nativeOutput ||
                        root.controller.playbackSettingsController.hardwareVolumeAvailable === true || Number(root.controller.volume) < 1)
                    value: root.hasController ? Number(root.controller.volume || 0) : 0
                    onMoved: if (root.hasController && typeof root.controller.setVolume === "function") root.controller.setVolume(value)
                }
                Text { x: 166; width: 42; anchors.verticalCenter: parent.verticalCenter; color: root.miniSecondary; font.pixelSize: 12; text: Math.round(Number(root.hasController ? root.controller.volume || 0 : 0)*100) + "%" }
            }
        }
        // Инфо и кнопки.
        Item {
            id: infoColumn
            objectName: "miniInfoColumn"
            // Fixed slots are independent of text metrics, badge visibility and theme.
            // All coordinates are in the unscaled card's design space.
            x: root.meterMode ? 16 : vinylViewport.x + vinylViewport.width + 14
            width: Math.max(0, (root.meterMode ? transportControls.x - 12 : parent.width - 36) - x)
            height: root.meterMode ? 64 : 56
            y: root.meterMode ? progressTrack.y - 8 - height : transportControls.y - 4 - height
            clip: true

            Item {
                objectName: "miniTitleSlot"
                x: 0; y: 0
                width: parent.width
                height: root.meterMode ? 24 : 20
                clip: true

                Text {
                    id: titleText
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: root.hasTrack ? root.controller.currentTrackTitle : "Нет трека"
                    color: titleMouseArea.containsMouse && titleMouseArea.enabled
                        ? root.miniAccent
                        : root.miniText
                    font.pixelSize: root.meterMode ? 18 : 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }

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
                objectName: "miniArtistSlot"
                x: 0; y: root.meterMode ? 26 : 22
                width: parent.width
                height: root.meterMode ? 20 : 16
                clip: true

                artists: root.hasTrack && root.controller
                    ? root.controller.currentTrackArtists
                    : []
                controller: root.controller
                pixelSize: root.meterMode ? 15 : 12
                baseColor: root.miniSecondary
                hoverColor: root.miniAccent
            }

            Row {
                objectName: "miniBadgeSlot"
                x: 0; y: root.meterMode ? 48 : 40
                width: parent.width; height: 16
                clip: true
                spacing: 4
                visible: root.currentTrackAi || root.currentBitPerfect || root.currentTopMatch
                Badge {
                    objectName: "miniTopBadge"
                    visible: root.currentTopMatch
                    text: "AI?"
                    badgeColor: root.miniTheme === 0 ? AppTheme.warning : "#d8a44a"
                    textColor: root.miniTheme === 0 ? AppTheme.backgroundPrimary : "#231a0d"
                    ToolTip.visible: topHover.hovered
                    ToolTip.text: qsTr("iimuzyka.top: совпадение карточки одного из исполнителей; не доказательство генерации трека, не блокирует")
                    HoverHandler { id: topHover }
                }
                Badge {
                    objectName: "bitPerfectBadge"
                    visible: root.currentBitPerfect
                    text: "BP*"
                    badgeColor: root.miniTheme === 0 ? AppTheme.info : "#88bed2"
                    textColor: root.miniTheme === 0 ? AppTheme.backgroundPrimary : "#13232a"
                    ToolTip.visible: bpHover.hovered
                    ToolTip.text: qsTr("Bit-perfect: целочисленный прямой тракт, формат WASAPI подтверждён, пропуски не обнаружены. Физический выход ЦАП не измерен.")
                    HoverHandler { id: bpHover }
                }
                Badge {
                    objectName: "miniAiBadge"
                    visible: root.currentTrackAi
                    text: "AI"
                    badgeColor: root.miniTheme === 0 ? AppTheme.warning : "#d8a44a"
                    textColor: root.miniTheme === 0 ? AppTheme.backgroundPrimary : "#231a0d"
                    ToolTip.visible: aiBadgeHover.hovered
                    ToolTip.text: {
                        if (!root.hasController) return ""
                        root.controller.aiRevision
                        root.controller.currentTrackId
                        return root.controller.currentAiReason() + " — " + qsTr("отметка, не анализ звука")
                    }
                    HoverHandler { id: aiBadgeHover }
                }
            }

        }

        Item {
            id: transportControls
            objectName: "miniTransportControls"
            // Stable parent and explicit hit rectangles, independent of positioner polish.
            x: root.meterMode ? (parent.width - width) / 2 : infoColumn.x
            y: root.meterMode ? progressTrack.y - 10 - height
                : (parent.height + infoColumn.height + 4 - height) / 2
            width: 196
            height: 36

            Item {
                objectName: "miniTransportButton0"
                x: 0; y: 1
                width: 34
                height: 34

                Rectangle {
                    anchors.fill: parent
                    radius: 17
                    color: likeArea.containsMouse ? Qt.rgba(
                        root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.14)
                        : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: root.currentTrackLiked ? "heartFilled" : "heart"
                    color: root.currentTrackLiked
                        ? root.miniAccent
                        : root.miniSecondary
                    size: 20
                    strokeWidth: 1.7

                    Behavior on color {
                        ColorAnimation { duration: 120 }
                    }
                }

                MouseArea {
                    id: likeArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: root.hasTrack && root.controller &&
                        root.currentTrackId.length > 0

                    onClicked: {
                        if (!root.controller) {
                            return
                        }
                        root.controller.toggleLike(root.currentTrackId,
                            root.currentTrackLiked)
                    }
                }

                PlayerTip {
                    tipAccent: root.miniAccent; tipText: root.miniOnAccent
                    text: root.currentTrackLiked
                        ? qsTr("Убрать из «Мне нравится»")
                        : qsTr("Мне нравится")
                    target: likeArea
                }
            }

            Item {
                objectName: "miniTransportButton1"
                x: 40; y: 1
                width: 34
                height: 34

                Rectangle {
                    anchors.fill: parent
                    radius: 17
                    color: dislikeArea.containsMouse ? Qt.rgba(
                        root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.14)
                        : "transparent"
                }

                Icon {
                    anchors.centerIn: parent

                    glyph: "heartOff"
                    color: root.currentTrackDisliked
                        ? root.miniAccent
                        : root.miniSecondary
                    size: 20
                    strokeWidth: 1.7

                    Behavior on color {
                        ColorAnimation { duration: 120 }
                    }
                }

                MouseArea {
                    id: dislikeArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: root.hasTrack && root.controller &&
                        root.currentTrackId.length > 0

                    onClicked: {
                        if (!root.controller) {
                            return
                        }
                        root.controller.toggleDislike(root.currentTrackId,
                            root.currentTrackDisliked)
                    }
                }

                PlayerTip {
                    tipAccent: root.miniAccent; tipText: root.miniOnAccent
                    text: root.currentTrackDisliked
                        ? qsTr("Убрать дизлайк")
                        : qsTr("Не нравится")
                    target: dislikeArea
                }
            }

            Item {
                objectName: "miniTransportButton2"
                x: 80; y: 1
                width: 34
                height: 34

                Rectangle {
                    anchors.fill: parent
                    radius: 17
                    color: prevArea.containsMouse ? Qt.rgba(
                        root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.14)
                        : "transparent"
                }

                Icon {
                    anchors.centerIn: parent
                    glyph: "prev"
                    color: root.miniText
                    size: 22
                    strokeWidth: 2
                }

                MouseArea {
                    id: prevArea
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
                    tipAccent: root.miniAccent; tipText: root.miniOnAccent
                    text: qsTr("Предыдущий трек")
                    target: prevArea
                }
            }

            Item {
                objectName: "miniTransportButton3"
                x: 120; y: 0
                width: 36
                height: 36

                Rectangle {
                    id: miniPlayBg
                    anchors.fill: parent
                    radius: 18
                    color: root.playerAccent
                }

                Icon {
                    anchors.centerIn: parent
                    glyph: root.playing ? "pause" : "play"
                    color: AppTheme.playerGlyphColor(root.playerAccent)
                    size: 16
                }

                MouseArea {
                    id: playArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (!root.controller) {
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
                    tipAccent: root.miniAccent; tipText: root.miniOnAccent
                    text: root.playing
                        ? qsTr("Пауза")
                        : qsTr("Воспроизвести")
                    target: playArea
                }
            }

            Item {
                objectName: "miniTransportButton4"
                x: 162; y: 1
                width: 34
                height: 34

                Rectangle {
                    anchors.fill: parent
                    radius: 17
                    color: nextArea.containsMouse ? Qt.rgba(
                        root.playerAccent.r, root.playerAccent.g, root.playerAccent.b, 0.14)
                        : "transparent"
                }

                Icon {
                    anchors.centerIn: parent
                    glyph: "next"
                    color: root.miniText
                    size: 22
                    strokeWidth: 2
                }

                MouseArea {
                    id: nextArea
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
                    tipAccent: root.miniAccent; tipText: root.miniOnAccent
                    text: qsTr("Следующий трек")
                    target: nextArea
                }
            }
        }

        // Прогресс-бар воспроизведения.
        Rectangle {
            id: progressTrack
            objectName: "miniProgressTrack"

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.bottomMargin: 8

            height: root.meterMode ? 4 : 3
            radius: 1.5

            color: root.miniSurface

            Rectangle {
                objectName: "miniProgressFill"
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter

                width: {
                    if (!root.hasController || Number(root.controller.duration) <= 0) {
                        return 0
                    }
                    const ratio = Math.max(0, Math.min(1,
                        Number(root.controller.position) / Number(root.controller.duration)))
                    return parent.width * ratio
                }
                height: parent.height
                radius: parent.radius

                color: AppTheme.playerProgressColor(root.playerAccent,
                    root.miniTheme === 0 ? AppTheme.dark : root.miniTheme !== 1)
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor

                onClicked: function(mouse) {
                    if (!root.hasController) {
                        return
                    }
                    const duration = Number(root.controller.duration)
                    if (duration <= 0) {
                        return
                    }
                    const ratio = Math.max(0, Math.min(1, mouse.x / width))
                    root.controller.seek(Math.round(duration * ratio))
                }
            }
        }

        // Кнопка в правом верхнем углу: переход в большое окно.
        Item {
            objectName: "miniExpandButton"
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: root.meterMode ? 316 : 6
            anchors.rightMargin: root.meterMode ? 16 : 6

            width: 24
            height: root.meterMode ? 20 : 24

            Icon {
                anchors.centerIn: parent
                glyph: "expand"
                color: expandArea.containsMouse ? root.miniText : root.miniSecondary
                size: 16
                strokeWidth: 1.8
            }

            MouseArea {
                id: expandArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.expandRequested()
            }

            PlayerTip {
                tipAccent: root.miniAccent; tipText: root.miniOnAccent
                text: qsTr("Открыть в окне плеера")
                target: expandArea
                alignRight: true
                below: true
            }
        }
    }
}
