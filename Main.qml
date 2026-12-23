import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0

import "Layout"
import "Home"
import "Components"
import "Pages"

ApplicationWindow {
    id: window

    width: 1440
    height: 900
    minimumWidth: 1100
    minimumHeight: 720
    visible: true
    title: "YaMusic " + Qt.application.version
    color: AppTheme.background

    // int вместо двух bool, чтобы исключить противоречивые
    // комбинации (открыты оба оверлея сразу)
    readonly property int overlayNone: 0
    readonly property int overlayNowPlaying: 1
    readonly property int overlayLyrics: 2

    property int activeOverlay: overlayNone

    Connections {
        target: appController.themeController

        function onDarkThemeChanged() {
            AppTheme.dark = appController.themeController.darkTheme
        }
    }

    Component.onCompleted: {
        AppTheme.dark = appController.themeController.darkTheme
        if (appController.updateController.updateAvailable) updateDialog.open()
    }

    UpdateDialog {
        id: updateDialog
        controller: appController
    }
    Connections {
        target: appController.updateController
        function onStateChanged() {
            if (appController.updateController.updateAvailable && !updateDialog.opened)
                updateDialog.open()
        }
    }

    Connections {
        target: appController

        function onStatusChanged(message) {
            statusBar.show(message)
        }
    }

    // Только когда не авторизован
    Loader {
        anchors.fill: parent

        active: !authController.authenticated && !authController.restoring
        source: active ? "Pages/LoginPage.qml" : ""
    }

    // A stored token with a pending or failed network check is not a logout.
    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width * 0.8, 520)
        spacing: 18
        visible: authController.restoring
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Восстановление входа в YaMusic"
            color: AppTheme.textPrimary
            font.pixelSize: 26
            font.bold: true
            wrapMode: Text.WordWrap
        }
        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            running: authController.restoring && authController.checking
            visible: running
        }
        Label {
            width: parent.width
            text: authController.statusMessage
            color: AppTheme.textSecondary
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
        ModernButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Повторить подключение"
            glyph: "repeat"
            emphasized: true
            enabled: !authController.checking
            onClicked: authController.retryAccount()
        }
        ModernButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Выйти из сохранённого аккаунта"
            destructive: true
            onClicked: authController.logout()
        }
    }

    Item {
        anchors.fill: parent
        clip: true

        visible: authController.authenticated &&
            window.activeOverlay === window.overlayNone

        MainLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: nowPlayingBar.top
            clip: true

            controller: appController
            authController: authController

            onCrashReportsRequested: crashReportsDialog.open()
        }

        NowPlayingBar {
            id: nowPlayingBar

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 124
            z: 1

            controller: appController

            onExpandedRequested: playerWindow.showPlayer()
            onLyricsRequested: {
                appController.lyricsController.loadLyrics()
                window.activeOverlay = window.overlayLyrics
            }
            onMiniPlayerRequested: {
                window.hide()
                miniPlayer.showPlayer()
            }
        }
    }

    // Тексты песен остаются оверлеем в основном окне
    LyricsView {
        anchors.fill: parent

        visible: authController.authenticated &&
            window.activeOverlay === window.overlayLyrics

        controller: appController

        onClosed: window.activeOverlay = window.overlayNone
    }

    // Мини-плеер как отдельное окно поверх других окон.
    MiniPlayer {
        id: miniPlayer

        controller: appController

        onExpandedRequested: {
            miniPlayer.hidePlayer()
            window.show()
        }
        onExpandRequested: {
            miniPlayer.hidePlayer()
            window.show()
        }
        onCloseRequested: {
            miniPlayer.hidePlayer()
            window.show()
            playerWindow.hidePlayer()
        }
    }

    PlayerWindow {
        id: playerWindow

        controller: appController
    }

    StatusBar {
        id: statusBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 8
        anchors.rightMargin: 8
    }

    // Отчёты о падениях: диалог живёт в окне, а не в топбаре, — тогда он
    // открывается после падения и до входа в аккаунт тоже.
    CrashReportsDialog {
        id: crashReportsDialog

        controller: appController
    }
}
