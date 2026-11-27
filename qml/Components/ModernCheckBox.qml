import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

// Same compact rounded indicator as the original theme selector.
// Keep Qt's checkbox semantics (whole row, keyboard, accessibility).
Basic.CheckBox {
    id: control
    readonly property color foreground: enabled ? AppTheme.textPrimary : AppTheme.textSecondary
    implicitWidth: Math.max(implicitContentWidth + leftPadding + rightPadding,
                            implicitBackgroundWidth + leftInset + rightInset)
    implicitHeight: Math.max(30, implicitContentHeight + topPadding + bottomPadding,
                             indicator.implicitHeight + topPadding + bottomPadding)
    padding: 4
    rightPadding: indicator.width + spacing + 4
    spacing: 8
    font.pixelSize: 13
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    indicator: Rectangle {
        implicitWidth: 20; implicitHeight: 20
        width: implicitWidth; height: implicitHeight
        x: control.width - width - 4
        y: (control.height - height) / 2
        radius: 4
        color: !control.enabled ? AppTheme.surface
            : control.checked ? AppTheme.accent
            : control.down ? AppTheme.panelActive
            : control.hovered ? AppTheme.panelHover : AppTheme.panelSecondary
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? AppTheme.accent : AppTheme.border
        Icon {
            anchors.centerIn: parent
            glyph: "check"
            size: 12
            visible: control.checked
            color: !control.enabled ? AppTheme.textSecondary
                : AppTheme.dark ? AppTheme.macchiatoCrust : AppTheme.accentOn
        }
    }
    contentItem: Text {
        text: control.text
        font: control.font
        color: control.foreground
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        color: "transparent"
        radius: 4
        border.width: control.visualFocus ? 1 : 0
        border.color: AppTheme.accent
    }
}
