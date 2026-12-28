import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import YaMusic 1.0

Item {
    id: root

    property var controller
    property var authController
    property bool showLicenseDetails: false
    property string aiTestResult: "Самотест ещё не запускался"
    property bool showAiEvents: false
    readonly property var accentSettings: root.controller ? root.controller.accentController : null
    ColorDialog {
        id: playerColorDialog
        title: qsTr("Цвет проигрывателя")
        options: ColorDialog.DontUseNativeDialog
        onAccepted: if (root.accentSettings) root.accentSettings.customColor = selectedColor
    }

    signal crashReportsRequested()

    // Страница занимает всю высоту области просмотра, а не свою контентную.
    readonly property bool fillHeight: true

    width: parent ? parent.width : 0
    height: parent ? parent.height : 700
    implicitWidth: width
    implicitHeight: height

    readonly property var preloadController:
        root.controller !== null && root.controller !== undefined &&
        root.controller.preloadController !== undefined
            ? root.controller.preloadController
            : null

    readonly property bool preloadEnabled:
        root.preloadController !== null && root.preloadController.enabled

    readonly property var coverCache: root.controller?.coverCacheController ?? null

    readonly property string cacheUsage:
        root.preloadController !== null
            ? root.preloadController.usedMb.toFixed(0) + " МБ из " +
              root.preloadController.limitMb + " МБ"
            : ""

    readonly property string preloadReady:
        root.preloadController !== null && root.preloadController.windowCount > 0
            ? "Готово " + root.preloadController.readyCount + " из " +
              root.preloadController.windowCount
            : ""

    readonly property var crashReporter:
        root.controller !== null && root.controller !== undefined &&
        root.controller.crashReporter !== undefined
            ? root.controller.crashReporter
            : null

    readonly property string crashReportLabel:
        root.crashReporter !== null && root.crashReporter.reportCount > 0
            ? "Отчёты о падениях: " + root.crashReporter.reportCount
            : "Отчёты о падениях"

    readonly property var playbackSettings:
        root.controller !== null && root.controller !== undefined &&
        root.controller.playbackSettingsController !== undefined
            ? root.controller.playbackSettingsController
            : null

    readonly property var downloads: root.controller ? root.controller.downloadService : null
    FolderDialog {
        id: downloadFolderDialog
        title: qsTr("Папка для скачивания музыки")
        onAccepted: if (root.downloads) root.downloads.setDirectoryUrl(selectedFolder)
    }

    readonly property int crossfadeSeconds:
        root.playbackSettings !== null ? root.playbackSettings.crossfadeSeconds : 0

    property int settingsTab: 0
    Column {
        id: tabHeader
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        anchors.margins: 12; anchors.topMargin: 4; spacing: 8
        Text { text: qsTr("Настройки"); color: AppTheme.textPrimary; font.pixelSize: 24; font.bold: true }
        Flow {
            width: parent.width; spacing: 6
            Repeater {
                model: [qsTr("Общие"), qsTr("Звук"), qsTr("Exclusive"), qsTr("AI"), qsTr("Файлы и кэш"), qsTr("О программе"), qsTr("Помощь")]
                delegate: ModernButton {
                    required property int index
                    required property string modelData
                    text: modelData; emphasized: root.settingsTab === index
                    onClicked: { root.settingsTab = index; pageFlickable.contentY = 0 }
                }
            }
        }
    }
    Flickable {
        id: pageFlickable
        objectName: "settingsViewport"

        anchors.top: tabHeader.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right

        clip: true
        boundsBehavior: Flickable.StopAtBounds

        contentWidth: width
        contentHeight: settingsColumn.implicitHeight + 40

        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        Column {
            id: settingsColumn

            width: Math.max(0, Math.min(760, pageFlickable.width - 48))
            anchors.left: parent.left
            anchors.leftMargin: 24
            anchors.top: parent.top
            anchors.topMargin: 8

            spacing: 8

            Column {
                id: generalSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 0
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Тёмная тема")
                    enabled: !!(root.controller && root.controller.themeController)
                    checked: AppTheme.dark
                    onClicked: if (enabled) root.controller.themeController.setDarkTheme(checked)
                }

                ModernCheckBox {
                    objectName: "dynamicPlayerColor"
                    width: parent.width
                    text: qsTr("Цвет проигрывателя по обложке")
                    enabled: !!root.accentSettings
                    checked: enabled && root.accentSettings.dynamicEnabled
                    onClicked: if (enabled) root.accentSettings.dynamicEnabled = checked
                }
                Row {
                    spacing: 10
                    visible: !!root.accentSettings && !root.accentSettings.dynamicEnabled
                    Rectangle {
                        width: 30; height: 30; radius: 5
                        color: root.accentSettings ? root.accentSettings.customColor : AppTheme.accent
                        border.color: AppTheme.borderSubtle
                    }
                    ModernButton {
                        objectName: "choosePlayerColor"
                        text: qsTr("Выбрать свой цвет")
                        onClicked: {
                            playerColorDialog.selectedColor = root.accentSettings.customColor
                            playerColorDialog.open()
                        }
                    }
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    text: qsTr("Очередь, трек и позиция сохраняются автоматически. После запуска проигрыватель ожидает нажатия Play. Громкость и аудиовыход также запоминаются.")
                }
                Text {
                    width: parent.width; text: qsTr("Оформление малого проигрывателя")
                    color: AppTheme.textPrimary; font.bold: true
                }
                ModernComboBox {
                    objectName: "miniThemeSelector"
                    width: parent.width
                    enabled: !!(root.controller && root.controller.themeController && typeof root.controller.themeController.setMiniTheme === "function")
                    model: [qsTr("Винил — общая тема"), qsTr("Винил — светлый"), qsTr("Винил — тёмный"), qsTr("Аккуфейз"), qsTr("Ямаха"), qsTr("Макинтош"), qsTr("Маранц")]
                    currentIndex: enabled ? root.controller.themeController.miniTheme : 0
                    onActivated: function(index) { if (enabled) root.controller.themeController.setMiniTheme(index) }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 12
                    color: AppTheme.textSecondary
                    text: qsTr("Независимо от основной темы. Стрелочные варианты показывают уровень PCM в dBFS, а не мощность усилителя. При недоступности данных стрелки не имитируют сигнал.")
                }

                Text {
                    width: parent.width; text: qsTr("Режим стрелочных индикаторов")
                    color: AppTheme.textPrimary; font.bold: true
                }
                ModernComboBox {
                    objectName: "miniMeterModeSelector"
                    width: parent.width
                    enabled: !!(root.controller && root.controller.themeController && typeof root.controller.themeController.setMiniMeterMode === "function")
                    model: [qsTr("RMS — динамичный"), qsTr("Peak — пиковый"), qsTr("VU — инерционный RMS")]
                    currentIndex: enabled ? root.controller.themeController.miniMeterMode : 0
                    onActivated: function(index) { if (enabled) root.controller.themeController.setMiniMeterMode(index) }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 12
                    color: AppTheme.textSecondary
                    text: qsTr("RMS: средняя энергия, 80 мс. Peak: максимум блока с плавным спадом. VU: более спокойный RMS, 300 мс; не калиброванный аналоговый VU. Измерение только при видимых стрелках, без изменения PCM.")
                }
                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                ModernButton {
                    visible: root.controller !== null && root.controller !== undefined && root.controller.mediaKeysAvailable === true
                    text: root.controller && root.controller.mediaKeysEnabled ? qsTr("Мультимедийные клавиши: включены") : qsTr("Мультимедийные клавиши: выключены")
                    onClicked: if (root.controller) root.controller.mediaKeysEnabled = !root.controller.mediaKeysEnabled
                }
                Text {
                    visible: root.controller !== null && root.controller !== undefined && root.controller.mediaKeysAvailable === true
                    width: parent.width
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                    color: AppTheme.textSecondary
                    text: qsTr("Play/Pause, Next, Previous, Stop работают вне окна. Отключите, если клавиши нужны другому проигрывателю. Занятые сочетания не перехватываются.")
                }
                Text {
                    width: parent.width
                    text: "Обновления"
                    color: AppTheme.textSecondary
                    font.pixelSize: 11
                    font.bold: true

                    horizontalAlignment: Text.AlignHCenter
                    anchors.topMargin: 6
                }

                Text {
                    width: parent.width
                    text: qsTr("Релизы astaro2015/YaMusic на GitHub. Проверка при запуске и каждые 6 часов.")
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Сообщать о новых версиях")
                    enabled: !!(root.controller && root.controller.updateController)
                    checked: enabled && root.controller.updateController.autoCheckEnabled
                    onClicked: if (enabled) root.controller.updateController.autoCheckEnabled = checked
                }
                ModernButton {
                    text: root.controller && root.controller.updateController.checking
                        ? qsTr("Проверка…") : qsTr("Проверить обновления")
                    enabled: !!(root.controller && root.controller.updateController) && !root.controller.updateController.checking
                    onClicked: root.controller.updateController.checkForUpdates()
                }
                Text {
                    width: parent.width
                    text: root.controller && root.controller.updateController ? root.controller.updateController.status : ""
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Треки без цензуры")
                    enabled: !!(root.controller && root.controller.audioQualityController)
                    checked: enabled && root.controller.audioQualityController.censorBypass
                    onClicked: if (enabled) root.controller.audioQualityController.setCensorBypass(checked)
                }

            }
            Column {
                id: audioSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 1
                Text {
                    width: parent.width
                    text: qsTr("Устройство вывода звука")
                    font.pixelSize: 14
                    font.bold: true
                    color: AppTheme.textPrimary
                }
                Text {
                    width: parent.width
                    visible: Qt.platform.os === "windows"
                    text: qsTr("Для WASAPI Exclusive сначала разрешите монопольный доступ к выбранному устройству в Windows.")
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                ModernComboBox {
                    id: outputSelector
                    width: parent.width
                    enabled: root.playbackSettings !== null
                    textRole: "title"
                    valueRole: "id"
                    model: root.playbackSettings ? root.playbackSettings.audioOutputs : []
                    currentValue: root.playbackSettings ? root.playbackSettings.selectedOutputId : ""
                    onActivated: if (root.playbackSettings) root.playbackSettings.selectAudioOutput(valueAt(index))
                }
                Text {
                    width: parent.width
                    text: root.playbackSettings ? root.playbackSettings.audioOutputStatus + "\n" + (root.playbackSettings.volumeControlStatus || "") + "\n" + (root.playbackSettings.bitPerfectStatus || "") : ""
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Column {
                    id: exclusiveHelp
                    width: parent.width
                    spacing: 6
                    visible: Qt.platform.os === "windows" && root.playbackSettings !== null
                             && root.playbackSettings.wasapiExclusiveOutput
                    property bool launchFailed: false
                    onVisibleChanged: launchFailed = false
                    Text {
                        width: parent.width
                        text: qsTr("Важно: разрешите монопольный режим Windows")
                        color: AppTheme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    Text {
                        width: parent.width
                        text: qsTr("Воспроизведение → выберите тот же ЦАП/устройство → Свойства → Дополнительно → включите «Разрешить приложениям использовать устройство в монопольном режиме». Нажмите «Применить». Закройте другие проигрыватели, если устройство занято. Затем повторите запуск трека. YaMusic не проверяет и не изменяет это разрешение автоматически.")
                        color: AppTheme.textPrimary
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                    ModernButton {
                        text: qsTr("Открыть настройки звука Windows")
                        width: Math.min(implicitWidth, parent.width)
                        enabled: exclusiveHelp.visible
                        onClicked: exclusiveHelp.launchFailed = !root.playbackSettings.openWindowsSoundSettings()
                    }
                    Text {
                        width: parent.width
                        visible: exclusiveHelp.launchFailed
                        text: qsTr("Не удалось открыть настройки. Нажмите Win+R, введите mmsys.cpl и нажмите Enter.")
                        color: AppTheme.error
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                }
                ModernButton {
                    text: qsTr("Параметры и диагностика Exclusive")
                    visible: root.playbackSettings !== null && root.playbackSettings.wasapiExclusiveOutput
                    onClicked: { root.settingsTab = 2; pageFlickable.contentY = 0 }
                }
                ModernButton {
                    text: qsTr("Обновить список устройств")
                    glyph: "repeat"
                    enabled: root.playbackSettings !== null
                    onClicked: if (root.playbackSettings) root.playbackSettings.refreshAudioOutputs()
                }
                Text {
                    width: parent.width
                    text: root.playbackSettings && root.playbackSettings.nativeOutput
                        ? qsTr("Прямой вывод: частота трека, без ресемплинга, нормализации и Crossfade. Bit-perfect до ЦАП требует проверки. Если аппаратная регулировка через Windows не подтверждена, установите громкость 100% и регулируйте уровень на ЦАП. Смена устройства останавливает трек. Нет автоматического перехода в Shared.")
                        : qsTr("Системный вывод Qt (Windows Shared). В списке также показаны обнаруженные WASAPI Exclusive и ASIO устройства. Прямой режим без аппаратного регулятора требует 100% громкости. Перед выбором уменьшите уровень усилителя/ЦАП.")
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    visible: Qt.platform.os === "windows"
                    text: {
                        const drivers = root.playbackSettings ? root.playbackSettings.detectedAsioDrivers : []
                        return drivers.length ? qsTr("ASIO (установленные драйверы в реестре): ") + drivers.join(", ")
                                              : qsTr("ASIO: 64-битные драйверы в системном реестре не обнаружены")
                    }
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Rectangle { width: parent.width; height: 1; color: AppTheme.borderSubtle }
                Text {
                    width: parent.width
                    text: "Качество аудио"
                    color: AppTheme.textSecondary
                    font.pixelSize: 11
                    font.bold: true

                    horizontalAlignment: Text.AlignHCenter
                    anchors.topMargin: 6
                }

                Repeater {
                    model: [
                        { key: "low", title: "Низкое" },
                        { key: "normal", title: "Среднее" },
                        { key: "high", title: "Высокое" },
                        { key: "lossless", title: "Lossless (приоритет FLAC)" }
                    ]

                    delegate: Row {
                        id: qualityRow

                        required property var modelData

                        width: parent.width
                        height: 24
                        spacing: 8

                        function isCurrent() {
                            return root.controller &&
                                root.controller.audioQualityController &&
                                root.controller.audioQualityController.quality === modelData.key
                        }

                        Text {
                            width: parent.width - 28
                            height: parent.height

                            text: modelData.title
                            color: AppTheme.textPrimary
                            font.pixelSize: 12

                            verticalAlignment: Text.AlignVCenter
                        }

                        Item {
                            width: 20
                            height: 20

                            anchors.verticalCenter: parent.verticalCenter

                            Rectangle {
                                anchors.fill: parent
                                radius: width / 2

                                color: qualityRow.isCurrent()
                                    ? AppTheme.accent
                                    : AppTheme.panelSecondary

                                border.width: 1
                                border.color: AppTheme.border

                                Icon {
                                    anchors.centerIn: parent

                                    glyph: "check"
                                    visible: qualityRow.isCurrent()
                                    color: AppTheme.accentOn
                                    size: 11
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor

                                onClicked: {
                                    if (root.controller &&
                                        root.controller.audioQualityController) {
                                        root.controller.audioQualityController.setQuality(
                                            modelData.key)
                                    }
                                }
                            }
                        }
                    }
                }

                ModernCheckBox {
                    width: parent.width
                    text: "Разрешить MP3 при отсутствии FLAC"
                    enabled: root.controller && root.controller.audioQualityController
                    checked: enabled && root.controller.audioQualityController.mp3FallbackEnabled
                    onClicked: if (enabled) root.controller.audioQualityController.mp3FallbackEnabled = checked
                }
                Text {
                    width: parent.width
                    text: "Если переход на MP3 отключён, в режиме Lossless воспроизводится только FLAC. Звуковое предупреждение настраивается отдельно."
                    wrapMode: Text.Wrap
                    font.pixelSize: 11
                    color: AppTheme.textSecondary
                }

                ModernCheckBox {
                    width: parent.width
                    text: "Звуковое предупреждение перед MP3 (А-HA)"
                    enabled: !!root.controller && !!root.controller.audioQualityController && root.controller.audioQualityController.mp3FallbackEnabled
                    checked: !!root.controller && !!root.controller.audioQualityController && root.controller.audioQualityController.mp3WarningEnabled
                    onClicked: if (enabled) root.controller.audioQualityController.mp3WarningEnabled = checked
                }
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Нормализация громкости")
                    enabled: root.playbackSettings !== null && !root.playbackSettings.nativeOutput
                    checked: enabled && root.playbackSettings.normalizationEnabled
                    onClicked: if (enabled) root.playbackSettings.normalizationEnabled = checked
                }
                Text {
                    width: parent.width
                    text: root.playbackSettings ? root.playbackSettings.normalizationStatus : ""
                    wrapMode: Text.Wrap
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                }
                ModernButton {
                    text: qsTr("Проверить нормализацию и записать журнал")
                    glyph: "normalization"
                    enabled: root.playbackSettings !== null
                    onClicked: normalizationResult.text = root.playbackSettings.checkNormalization()
                }
                Text {
                    id: normalizationResult
                    width: parent.width
                    visible: text.length > 0
                    wrapMode: Text.WrapAnywhere
                    color: AppTheme.textSecondary
                    font.pixelSize: 11
                }
                Text {
                    width: parent.width
                    text: "Перекрёстное затухание"
                    color: AppTheme.textSecondary
                    font.pixelSize: 11
                    font.bold: true

                    horizontalAlignment: Text.AlignHCenter
                    anchors.topMargin: 6
                }

                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    Text {
                        width: parent.width - crossfadeSlider.width - parent.spacing
                        height: parent.height

                        text: root.crossfadeSeconds > 0
                            ? root.crossfadeSeconds + " с"
                            : "Выключено"
                        color: AppTheme.textPrimary
                        font.pixelSize: 12

                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }

                    ModernSlider {
                        id: crossfadeSlider
                        enabled: root.playbackSettings !== null && !root.playbackSettings.nativeOutput
                        width: Math.min(220, parent.width * 0.6)
                        height: parent.height

                        anchors.verticalCenter: parent.verticalCenter

                        from: 0
                        to: 12
                        stepSize: 1
                        value: root.crossfadeSeconds

                        onMoved: {
                            if (root.playbackSettings) {
                                root.playbackSettings.crossfadeSeconds = Math.round(value)
                            }
                        }
                    }
                }

                Text {
                    width: parent.width

                    text: "Следующий трек заводится до конца текущего: поток запрашивается заранее, играет с диска или из сети"
                    color: AppTheme.textMuted
                    font.pixelSize: 10
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                }

            }
            Column {
                id: exclusiveSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 2
                Text { width: parent.width; text: qsTr("WASAPI Exclusive — совместимость"); color: AppTheme.textPrimary; font.bold: true; font.pixelSize: 16; wrapMode: Text.Wrap }
                Text { width: parent.width; text: qsTr("Выберите WASAPI Exclusive во вкладке «Звук». Параметры запоминаются по логическому имени устройства и применяются при следующем запуске трека или теста. После замены ЦАП на одноимённый проверьте параметры: физический идентификатор пока не используется. Частота исходной записи не меняется. Формат по умолчанию в Windows относится к Shared."); color: AppTheme.textSecondary; wrapMode: Text.Wrap }
                Column {
                    width: parent.width; spacing: 8
                    enabled: root.playbackSettings !== null && root.playbackSettings.wasapiExclusiveOutput && !root.playbackSettings.toneRunning
                    Text { text: qsTr("Синхронизация"); color: AppTheme.textPrimary }
                    ModernComboBox { width: parent.width; model: ["Event-driven", "Polling"]; currentIndex: root.playbackSettings && root.playbackSettings.exclusivePolling ? 1 : 0
                        onActivated: root.playbackSettings.setExclusiveOptions(index===1, root.playbackSettings.exclusivePcm, root.playbackSettings.exclusiveLatency) }
                    Text { width: parent.width; color: AppTheme.textSecondary; font.pixelSize: 12; wrapMode: Text.Wrap; text: qsTr("Polling (по умолчанию): периодический опрос драйвера. Рекомендуется при ритмических заиканиях. Event-driven: драйвер сообщает о готовности буфера, обычно меньше пробуждений CPU. Оба режима передают те же PCM-отсчёты и сами по себе не нарушают Bit-perfect.") }
                    Text { text: qsTr("Формат PCM (FLAC)"); color: AppTheme.textPrimary }
                    ModernComboBox { width: parent.width; textRole: "title"; valueRole: "value"; model: [{title:"Авто",value:0},{title:"16 бит",value:16},{title:"24 бит",value:24},{title:"24 в 32 битах",value:2432},{title:"32 бита",value:32}]
                        currentValue: root.playbackSettings ? root.playbackSettings.exclusivePcm : 0
                        onActivated: root.playbackSettings.setExclusiveOptions(root.playbackSettings.exclusivePolling,valueAt(index),root.playbackSettings.exclusiveLatency) }
                    Text { width: parent.width; color: AppTheme.textSecondary; font.pixelSize: 12; wrapMode: Text.Wrap; text: qsTr("Авто — рекомендуемый выбор: подбирается совместимый целочисленный формат. 24 в 32 битах — 24 значащих бита в четырёхбайтовом контейнере; дополнительных деталей записи это не создаёт. Принудительный формат, теряющий значащие биты целочисленного PCM (FLAC, APE, ALAC, WAV, WV), отклоняется. Для Float32 используйте Авто, для MP3 выбор не применяется.") }
                    Text { text: qsTr("Запрашиваемая задержка драйвера"); color: AppTheme.textPrimary }
                    ModernComboBox { width: parent.width; textRole: "title"; valueRole: "value"; model: [{title:"Авто (драйвер)",value:0},{title:"20 мс",value:20},{title:"50 мс",value:50},{title:"100 мс",value:100},{title:"200 мс",value:200}]
                        currentValue: root.playbackSettings ? root.playbackSettings.exclusiveLatency : 0
                        onActivated: root.playbackSettings.setExclusiveOptions(root.playbackSettings.exclusivePolling,root.playbackSettings.exclusivePcm,valueAt(index)) }
                    Text { width: parent.width; color: AppTheme.textSecondary; font.pixelSize: 12; wrapMode: Text.Wrap; text: qsTr("Авто использует рекомендацию драйвера. При сбоях попробуйте 50–100 мс, затем 200 мс. Это запрос, фактическое значение может отличаться. Увеличение буфера не меняет PCM, но может увеличить задержку реакции.") }
                    ModernButton { text: qsTr("Сбросить параметры Exclusive"); onClicked: root.playbackSettings.setExclusiveOptions(true,0,0) }
                }
                Rectangle { width: parent.width; height: 1; color: AppTheme.borderSubtle }
                Text { width: parent.width; text: qsTr("Диагностика ЦАП — синус 1 кГц"); font.bold: true; color: AppTheme.textPrimary; wrapMode: Text.Wrap }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: qsTr("Остановите музыку, уменьшите громкость усилителя. Тест: 5 секунд, −30 dBFS, без Яндекса и декодера. Регулятор громкости YaMusic не действует.") }
                ModernComboBox { id: toneRate; width: parent.width; model: ["44100","48000","88200","96000","192000"]; enabled: root.playbackSettings && !root.playbackSettings.toneRunning }
                Row {
                    spacing: 8; width: parent.width
                    ModernButton { text: qsTr("Запустить тест"); width: Math.min(implicitWidth,(parent.width-8)/2); enabled: root.playbackSettings && root.playbackSettings.wasapiExclusiveOutput && !root.playbackSettings.toneRunning
                        onClicked: root.playbackSettings.startExclusiveTone(Number(toneRate.currentText)) }
                    ModernButton { text: qsTr("Остановить"); width: Math.min(implicitWidth,(parent.width-8)/2); enabled: root.playbackSettings && root.playbackSettings.toneRunning
                        onClicked: root.playbackSettings.stopExclusiveTone() }
                }
                Text { width: parent.width; color: AppTheme.textPrimary; wrapMode: Text.Wrap; text: root.playbackSettings ? root.playbackSettings.toneStatus : "" }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: qsTr("Журналы рядом с YaMusic.exe: YaMusic-native-audio.log (музыка), YaMusic-exclusive-tone.log (последний тест). Скорость расхода PCM не является измерением аппаратного клока ЦАП.") }
            }
            Column {
                id: aiSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 3
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: qsTr("Проверка ID исполнителей и треков по Slopless (если ID треков есть в JSON) и ручным спискам. Пока Slopless загружается, воспроизведение продолжается по доступным данным. Значок AI остаётся при отключённом автопропуске. Аудио не анализируется. Отсутствие совпадения не доказывает, что трек создан человеком.") }
                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Скрывать AI-треки")
                    enabled: !!root.controller
                    checked: enabled && root.controller.hideAiTracks
                    onClicked: if (enabled) root.controller.hideAiTracks = checked
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Автодизлайк AI-треков")
                    enabled: !!root.controller
                    checked: enabled && root.controller.autoDislikeAiTracks
                    onClicked: if (enabled) root.controller.autoDislikeAiTracks = checked
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Пропускать AI-треки")
                    enabled: !!root.controller
                    checked: enabled && root.controller.skipAiTracks
                    onClicked: if (enabled) root.controller.skipAiTracks = checked
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: AppTheme.borderSubtle
                }

                AiCurrentTrackActions {
                    width: parent.width
                    controller: root.controller
                }

                Text {
                    width: parent.width
                    color: AppTheme.textPrimary
                    font.weight: Font.DemiBold
                    text: qsTr("Источники AI и категории блокировки")
                }
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Slopless: ID исполнителей и треков")
                    enabled: !!root.controller
                    checked: enabled && root.controller.aiSloplessEnabled
                    onClicked: if (enabled) root.controller.aiSloplessEnabled = checked
                }
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Ручные списки")
                    enabled: !!root.controller
                    checked: enabled && root.controller.aiManualEnabled
                    onClicked: if (enabled) root.controller.aiManualEnabled = checked
                }
                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Маркировка Яндекса (credits)")
                    enabled: !!root.controller
                    checked: enabled && root.controller.aiYandexEnabled
                    onClicked: if (enabled) root.controller.aiYandexEnabled = checked
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    text: qsTr("Яндекс проверяется после выбора онлайн-трека. Категории ниже разрешают скрытие и пропуск при включённых общих настройках. Автодизлайк только по метке Яндекса пока отключён. Неизвестные формулировки не блокируются.")
                }
                Repeater {
                    model: [qsTr("Полностью создан с ИИ"), qsTr("Частично создан с ИИ"), qsTr("Возможно создан с ИИ")]
                    delegate: ModernCheckBox {
                        required property int index
                        required property string modelData
                        width: parent.width
                        text: modelData
                        enabled: !!root.controller && root.controller.aiYandexEnabled
                        checked: enabled && !!(root.controller.aiYandexBlockMask & (1 << index))
                        onClicked: if (enabled) root.controller.aiYandexBlockMask = checked
                            ? (root.controller.aiYandexBlockMask | (1 << index))
                            : (root.controller.aiYandexBlockMask & ~(1 << index))
                    }
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: root.controller ? root.controller.aiCreditsStatus : ""
                }
                ModernButton {
                    text: qsTr("Повторить проверку credits")
                    enabled: !!root.controller && root.controller.aiYandexEnabled && !root.controller.currentTrackLocal && /^[1-9][0-9]{0,19}$/.test(root.controller.currentTrackId)
                    onClicked: if (enabled) root.controller.checkCurrentAiCredits()
                }
                Text {
                    width: parent.width
                    color: AppTheme.textPrimary
                    font.weight: Font.DemiBold
                    text: qsTr("Маркировка Яндекса: диагностика full-info")
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    text: qsTr("Запрашивает полную карточку текущего онлайн-трека. Пока формат официальной метки не подтверждён, запрос не влияет на AI-бейдж, пропуск или дизлайк. В журнал записываются ограниченные имена полей и типы, а не полный ответ или токен.")
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    ModernButton {
                        text: qsTr("Проверить метку текущего трека")
                        enabled: !!root.controller && !root.controller.aiYandexProbeBusy && !root.controller.currentTrackLocal && root.controller.currentTrackId.length > 0
                        onClicked: if (enabled) root.controller.probeCurrentYandexAiLabel()
                    }
                    ModernButton {
                        text: qsTr("Сбросить результат")
                        enabled: !!root.controller && (root.controller.aiYandexProbeBusy || root.controller.aiYandexProbeDetails.length > 0 || root.controller.aiYandexProbeStatus !== "Карточка ещё не проверена")
                        onClicked: if (enabled) root.controller.clearAiProbeResult()
                    }
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: root.controller ? root.controller.aiYandexProbeStatus : ""
                }
                Text {
                    width: parent.width
                    visible: root.controller && root.controller.aiYandexProbeDetails.length > 0
                    color: AppTheme.textSecondary
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    text: root.controller ? root.controller.aiYandexProbeDetails : ""
                }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: root.controller ? root.controller.aiDatabaseStatus : ""
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    text: root.controller ? root.controller.aiFilterStats : ""
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                ModernCheckBox {
                    width: parent.width
                    text: "Сверять исполнителей текущего трека с iimuzyka.top"
                    enabled: !!root.controller
                    checked: enabled && root.controller.aiTopAutoEnabled === true
                    onClicked: if (enabled) root.controller.aiTopAutoEnabled = checked
                }
                ModernCheckBox {
                    width: parent.width
                    text: "Заранее проверять ближайший предзагружаемый трек"
                    enabled: !!root.controller && root.controller.aiTopAutoEnabled === true && root.controller.aiTopPrefetchEnabled !== undefined
                    checked: !!root.controller && root.controller.aiTopPrefetchEnabled === true
                    onClicked: if (enabled) root.controller.aiTopPrefetchEnabled = checked
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: "Дополнительная диагностическая сверка: передаются только публичные ID онлайн-исполнителей (до 16). Не отправляет дизлайки и не блокирует треки. Предварительная сверка (отдельная галочка) — до 4 исполнителей ближайшего трека из окна аудиопредзагрузки. Подтверждённые совпадения сохраняются на диске на 24 часа."
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: root.controller && root.controller.aiTopStatus !== undefined ? root.controller.aiTopStatus : ""
                }
                Text {
                    width: parent.width
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: root.controller && root.controller.aiTopCacheStatus !== undefined ? root.controller.aiTopCacheStatus : ""
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    ModernButton {
                        text: "Очистить кэш iimuzyka.top"
                        enabled: !!root.controller && typeof root.controller.clearAiTopCache === "function"
                        onClicked: if (enabled) root.controller.clearAiTopCache()
                    }
                    ModernButton {
                        text: "Проверить исполнителей"
                        enabled: !!root.controller && !root.controller.currentTrackLocal && root.controller.currentTrackArtists && root.controller.currentTrackArtists.length > 0
                        onClicked: if (enabled) root.controller.checkAiTopArtist()
                    }
                    ModernButton {
                        text: "Открыть карточку первого исполнителя"
                        enabled: !!root.controller && !root.controller.currentTrackLocal && /^[1-9][0-9]{0,19}$/.test(root.controller.currentTrackArtistId)
                        onClicked: if (enabled) Qt.openUrlExternally("https://iimuzyka.top/" + root.controller.currentTrackArtistId)
                    }
                }
                ModernButton {
                    text: "Обновить базу AI"
                    glyph: "repeat"
                    onClicked: if (root.controller) root.controller.refreshAiDatabase()
                }
                Text {
                    width: parent.width
                    text: "Блокировка исполнителей вручную (ID через запятую)"
                    color: AppTheme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    width: parent.width
                    ModernTextField {
                        id: manualAiIds
                        Layout.fillWidth: true
                        text: root.controller ? root.controller.manualAiArtists : ""
                        placeholderText: "123456, 789012"
                        selectByMouse: true
                    }
                    ModernButton {
                        text: "Сохранить"
                        glyph: "check"
                        emphasized: true
                        onClicked: if (root.controller) {
                            root.controller.manualAiArtists = manualAiIds.text
                        }
                    }
                }
                Text { width: parent.width; color: AppTheme.textPrimary; wrapMode: Text.Wrap; text: qsTr("Ручные отметки треков (ID через запятую)") }
                RowLayout {
                    width: parent.width
                    ModernTextField {
                        id: manualAiTrackIds
                        Layout.fillWidth: true
                        text: root.controller ? root.controller.manualAiTracks : ""
                        placeholderText: "155578379"
                        selectByMouse: true
                    }
                    ModernButton {
                        text: qsTr("Сохранить")
                        glyph: "check"
                        onClicked: if (root.controller) {
                            root.controller.manualAiTracks = manualAiTrackIds.text
                        }
                    }
                }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: qsTr("Ручная отметка не подтверждает происхождение записи. Снятие отметки не удаляет совпадение Slopless и не отменяет отправленный дизлайк. Автопропуск и скрытие управляются отдельно.") }
                Connections {
                    target: root.controller
                    function onAiChanged() {
                        if (!manualAiIds.activeFocus) manualAiIds.text = root.controller.manualAiArtists
                        if (!manualAiTrackIds.activeFocus) manualAiTrackIds.text = root.controller.manualAiTracks
                    }
                }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.WrapAnywhere; text: root.controller ? "SHA-256 базы: " + (root.controller.aiFingerprint || "нет") : "" }
                ModernButton { text: qsTr("Безопасный самотест"); glyph: "check"; enabled: !!root.controller; onClicked: root.aiTestResult = root.controller.aiSelfTest() }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: root.aiTestResult }
                Text { width: parent.width; color: AppTheme.textSecondary; wrapMode: Text.Wrap; text: qsTr("Проверки включают кандидатов предзагрузки; пропуски считаются отдельно. Счётчики за текущий запуск.") }
                Flow {
                    width: parent.width
                    spacing: 8
                    ModernButton { text: root.showAiEvents ? qsTr("Скрыть журнал событий") : qsTr("Журнал событий (до 150)"); glyph: "aiControl"; onClicked: root.showAiEvents = !root.showAiEvents }
                    ModernButton { text: qsTr("Очистить журнал AI"); enabled: !!root.controller; onClicked: if (enabled) root.controller.clearAiEvents() }
                }
                Text { width: parent.width; visible: root.showAiEvents; color: AppTheme.textSecondary; wrapMode: Text.WrapAnywhere; text: root.controller ? root.controller.aiLogStatus : "" }
                Repeater {
                    model: root.showAiEvents && root.controller ? root.controller.aiEvents : []
                    delegate: Rectangle {
                        required property var modelData
                        width: parent.width; implicitHeight: eventBody.implicitHeight + 16; height: implicitHeight
                        radius: 8; color: AppTheme.backgroundSecondary
                        ColumnLayout {
                            id: eventBody
                            x: 8; y: 8; width: Math.max(0, parent.width - 16)
                            Text { text: modelData.event + " · " + modelData.time; color: AppTheme.textSecondary; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                            Text { text: (modelData.title || modelData.id) + " / " + (modelData.artist || "Неизвестный исполнитель"); color: AppTheme.textPrimary; font.bold: true; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                            Text { text: modelData.reason; color: AppTheme.textSecondary; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                        }
                    }
                }
            }
            Column {
                id: storageSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 4
                Text {
                    width: parent.width
                    text: qsTr("Скачивание музыки")
                    color: AppTheme.textPrimary
                    font.pixelSize: 16
                    font.bold: true
                }
                ModernComboBox {
                    width: parent.width
                    enabled: root.downloads !== null
                    model: [qsTr("Максимальное доступное (FLAC, затем MP3)"), qsTr("Только Lossless (FLAC)"), qsTr("MP3 (до 320 кбит/с)")]
                    currentIndex: !root.downloads ? 0 : root.downloads.quality === "lossless" ? 1 : root.downloads.quality === "mp3" ? 2 : 0
                    onActivated: if (root.downloads) root.downloads.quality = ["best", "lossless", "mp3"][currentIndex]
                }
                Text {
                    width: parent.width
                    text: root.downloads ? root.downloads.directory : ""
                    color: AppTheme.textSecondary
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: 12
                }
                Row {
                    spacing: 8
                    ModernButton { text: qsTr("Выбрать папку"); enabled: root.downloads !== null; onClicked: downloadFolderDialog.open() }
                    ModernButton { text: qsTr("Открыть папку"); enabled: root.downloads !== null; onClicked: root.downloads.openDirectory() }
                }
                ModernCheckBox {
                    width: parent.width
                    enabled: !!root.downloads
                    text: qsTr("Встраивать обложку")
                    checked: root.downloads ? root.downloads.embedCover : false
                    onClicked: if (root.downloads) root.downloads.embedCover = checked
                }
                ModernCheckBox {
                    width: parent.width
                    enabled: !!root.downloads
                    text: qsTr("Записывать метаданные (включая год, если известен)")
                    checked: root.downloads ? root.downloads.writeMetadata : false
                    onClicked: if (root.downloads) root.downloads.writeMetadata = checked
                }
                ModernCheckBox {
                    width: parent.width
                    enabled: !!root.downloads
                    text: qsTr("Проверять аудиофайл полным декодированием")
                    checked: root.downloads ? root.downloads.verifyAudio : false
                    onClicked: if (root.downloads) root.downloads.verifyAudio = checked
                }
                Text {
                    width: parent.width
                    text: qsTr("FLAC-MP4 сохраняется как обычный FLAC без перекодирования. Существующие файлы не перезаписываются.")
                    wrapMode: Text.Wrap
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                }
                ProgressBar {
                    width: parent.width
                    visible: root.downloads !== null && root.downloads.state === 1
                    value: root.downloads ? root.downloads.progress : 0
                }
                Text {
                    width: parent.width
                    text: root.downloads ? qsTr("В очереди: ") + root.downloads.queuedCount + "\n" + root.downloads.status : ""
                    wrapMode: Text.WrapAnywhere
                    color: AppTheme.textSecondary
                    font.pixelSize: 12
                }
                ModernButton {
                    text: qsTr("Очистить очередь (кроме текущего)")
                    glyph: "delete"
                    destructive: true
                    enabled: root.downloads !== null && root.downloads.queuedCount > 0
                    onClicked: root.downloads.clearQueue()
                }
                Text {
                    width: parent.width
                    text: "Предзагрузка"
                    color: AppTheme.textSecondary
                    font.pixelSize: 11
                    font.bold: true

                    horizontalAlignment: Text.AlignHCenter
                    anchors.topMargin: 6
                }

                ModernCheckBox {
                    width: parent.width
                    text: qsTr("Скачивать треки заранее")
                    enabled: !!root.preloadController
                    checked: root.preloadEnabled
                    onClicked: if (enabled) root.preloadController.enabled = checked
                }

                Text {
                    width: parent.width

                    text: root.preloadEnabled
                        ? [root.preloadReady, root.cacheUsage].filter(function(part) {
                            return part.length > 0
                        }).join(" · ")
                        : "Кэш скачанных треков не пополняется"

                    color: AppTheme.textMuted
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                }

                ModernButton {
                    width: parent.width
                    text: "Очистить кэш"
                    glyph: "delete"
                    visible: root.preloadController !== null && root.preloadController.usedMb > 0
                    destructive: true
                    onClicked: {
                        if (root.preloadController) {
                            root.preloadController.clearCache()
                        }
                    }
                }

                Text {
                    width: parent.width
                    visible: !!root.coverCache
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    text: !root.coverCache ? "" : root.coverCache.busy ? qsTr("Проверяем кэш обложек…")
                          : qsTr("Кэш обложек: %1 из %2 МБ").arg(root.coverCache.usedMb.toFixed(1)).arg(root.coverCache.limitMb)
                }
                ModernButton {
                    objectName: "clearCoverCache"
                    width: parent.width
                    text: qsTr("Очистить кэш обложек")
                    glyph: "delete"
                    visible: !!root.coverCache
                    enabled: visible && !root.coverCache.busy && root.coverCache.usedMb > 0
                    destructive: true
                    onClicked: root.coverCache.clear()
                }
                Text {
                    width: parent.width
                    visible: !!root.coverCache && root.coverCache.removalFailed
                    color: AppTheme.textSecondary
                    wrapMode: Text.Wrap
                    text: qsTr("Часть обложек не удалось удалить.")
                }

            }
            Column {
                id: aboutSettings
                width: parent.width; spacing: 8
                visible: root.settingsTab === 5
                ModernButton {
                    width: parent.width
                    text: root.crashReportLabel
                    glyph: "stats"
                    onClicked: {
                        root.crashReportsRequested()
                    }
                }

                Rectangle { width: parent.width; height: 1; color: AppTheme.borderSubtle }
                Text {
                    width: parent.width
                    text: qsTr("О программе")
                    font.pixelSize: 15
                    font.bold: true
                    color: AppTheme.textPrimary
                }
                Text {
                    width: parent.width
                    text: "YaMusic " + Qt.application.version + "\n" +
                        qsTr("Разработка этой версии: Привалов Олег и ChatGPT (OpenAI).") + "\n" +
                        qsTr("GPL-3.0 · Лицензия и сведения об авторах: AUTHORS.md / LICENSE.")
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                    color: AppTheme.textPrimary
                }

                ModernButton {
                    text: qsTr("Лицензия")
                    onClicked: root.showLicenseDetails = !root.showLicenseDetails
                }
                Text {
                    visible: root.showLicenseDetails
                    width: parent.width
                    text: qsTr("Исходный проект: andfriden/YaMusic и участники. GPL-3.0. Без гарантий. Распространение разрешено на условиях GPL-3.0. См. AUTHORS.md и LICENSE в папке приложения.")
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                    color: AppTheme.textSecondary
                }

                ModernButton {
                    width: parent.width
                    text: "Выйти из аккаунта"
                    destructive: true
                    enabled: !!root.authController
                    onClicked: {
                        if (root.authController) {
                            root.authController.logout()
                        }
                    }
                }
            }
            HelpContent {
                width: parent.width
                visible: root.settingsTab === 6
            }
        }
    }

}
