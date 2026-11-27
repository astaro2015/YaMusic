import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

Basic.TextField {
    id: control
    implicitHeight: 40
    leftPadding: 12
    rightPadding: 12
    topPadding: 8
    bottomPadding: 8
    font.pixelSize: 14
    selectByMouse: true
    color: enabled ? AppTheme.textPrimary : AppTheme.textSecondary
    placeholderTextColor: AppTheme.textSecondary
    selectionColor: AppTheme.accent
    selectedTextColor: AppTheme.dark ? AppTheme.macchiatoCrust : AppTheme.accentOn
    background: Rectangle {
        radius: 10
        color: control.enabled ? AppTheme.panel : AppTheme.surface
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? AppTheme.accent : AppTheme.border
    }
}
