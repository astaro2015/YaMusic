import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

Basic.Slider {
    id: control
    property color accentColor: AppTheme.accent
    implicitHeight: 30
    padding: 6
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    background: Rectangle {
        x: control.leftPadding + control.handle.width / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        width: Math.max(0, control.availableWidth - control.handle.width)
        height: 4
        radius: 2
        color: AppTheme.border
        Rectangle {
            width: parent.width * control.position
            x: control.mirrored ? parent.width - width : 0
            height: parent.height
            radius: 2
            color: control.enabled ? control.accentColor : AppTheme.textDisabled
        }
    }
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * Math.max(0, control.availableWidth - width)
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: 14
        implicitHeight: 14
        width: implicitWidth
        height: implicitHeight
        radius: 7
        color: !control.enabled ? AppTheme.textDisabled : control.pressed ? AppTheme.accentHover : control.accentColor
        border.width: control.visualFocus ? 2 : 0
        border.color: AppTheme.textPrimary
    }
}
