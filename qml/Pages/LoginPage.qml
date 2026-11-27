import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import YaMusic 1.0

Item {
    id: root

    Flickable {
        id: loginViewport
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: Math.max(height, loginForm.implicitHeight + 32)
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: loginForm
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(16, (loginViewport.height - height) / 2)
            height: implicitHeight

            width: Math.min(loginViewport.width * 0.8, 500)
            spacing: 20

            Label {
                Layout.alignment: Qt.AlignHCenter

                text: "Вход в YaMusic"
                font.pixelSize: 28
                font.bold: true
                color: AppTheme.textPrimary
            }

            Label {
                Layout.fillWidth: true

                text: "Войдите через Яндекс и скопируйте адрес страницы после авторизации."
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: AppTheme.textSecondary
            }

            ModernButton {
                Layout.alignment: Qt.AlignHCenter

                text: "Войти через Яндекс"
                emphasized: true

                onClicked: {
                    Qt.openUrlExternally(
                        "https://oauth.yandex.ru/authorize" +
                        "?response_type=token" +
                        "&client_id=23cabbbdc6cd418abb4b39c32c41195d"
                    )
                }
            }

            Label {
                Layout.fillWidth: true

                text: "После входа скопируйте всю строку из адресной строки браузера и вставьте её сюда."
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: AppTheme.textSecondary
            }

            ModernTextField {
                id: tokenField

                Layout.fillWidth: true

                placeholderText: "Вставьте токен или URL целиком"

                onTextChanged: {
                    errorLabel.text = ""
                }
            }

            ModernButton {
                Layout.alignment: Qt.AlignHCenter

                text: "Продолжить"
                glyph: "chevronRight"
                emphasized: true
                enabled: tokenField.text.trim().length > 0

                onClicked: {
                    authController.loginWithToken(tokenField.text)
                }
            }

            Label {
                id: errorLabel

                Layout.fillWidth: true

                text: authController.statusMessage
                visible: text.length > 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: AppTheme.textSecondary
            }
        }
    }

    Connections {
        target: authController

        function onErrorOccurred(message) {
            errorLabel.text = message
        }
    }
}