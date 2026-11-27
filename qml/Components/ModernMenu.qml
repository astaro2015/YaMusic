import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

Basic.Menu {
    padding: 6
    closePolicy: Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutside
    background: Rectangle {
        implicitWidth: 250
        implicitHeight: 6
        radius: 10
        color: AppTheme.panel
        border.width: 1
        border.color: AppTheme.border
    }
}
