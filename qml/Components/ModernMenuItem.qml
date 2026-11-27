import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

Basic.MenuItem {
    id: item
    implicitHeight: 36
    contentItem: Text {
        leftPadding: 10
        rightPadding: 10
        text: item.text
        textFormat: Text.PlainText
        font.pixelSize: 13
        color: item.enabled ? (item.highlighted ? AppTheme.accent : AppTheme.textPrimary) : AppTheme.textSecondary
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        implicitHeight: 36
        radius: 6
        color: item.highlighted ? AppTheme.panelHover : "transparent"
    }
}
