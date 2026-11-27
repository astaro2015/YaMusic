import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

Basic.Dialog {
    id: control
    popupType: Basic.Popup.Item
    anchors.centerIn: Basic.Overlay.overlay
    modal: true
    closePolicy: Basic.Popup.CloseOnEscape
    focus: true
    padding: 16
    spacing: 12
    palette.window: AppTheme.panel
    palette.windowText: AppTheme.textPrimary
    palette.base: AppTheme.panelSecondary
    palette.text: AppTheme.textPrimary
    palette.button: AppTheme.panel
    palette.buttonText: AppTheme.textPrimary
    palette.highlight: AppTheme.accent
    palette.highlightedText: AppTheme.dark ? AppTheme.macchiatoCrust : AppTheme.accentOn
    header: Text {
        text: control.title
        textFormat: Text.PlainText
        color: AppTheme.textPrimary
        font.pixelSize: 17
        font.bold: true
        padding: 16
        wrapMode: Text.Wrap
        visible: text.length > 0
    }
    background: Rectangle {
        radius: 12
        color: AppTheme.panel
        border.color: AppTheme.border
        border.width: 1
    }
}
