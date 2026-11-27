import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

// Shared Concept A action button. Keep Qt's native Button input semantics.
Basic.Button {
    id: control
    property string glyph: ""
    property bool emphasized: false
    property bool destructive: false
    readonly property bool accentState: control.emphasized || (control.checkable && control.checked) || control.highlighted
    readonly property color foreground: !control.enabled
        ? AppTheme.textSecondary
        : control.accentState
            ? (AppTheme.dark ? AppTheme.macchiatoCrust : AppTheme.accentOn)
            : (control.destructive ? AppTheme.error : AppTheme.textPrimary)

    implicitWidth: Math.max(84, implicitContentWidth + leftPadding + rightPadding,
                            implicitBackgroundWidth + leftInset + rightInset)
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding,
                             implicitBackgroundHeight + topInset + bottomInset)
    leftPadding: 16
    rightPadding: 16
    topPadding: 10
    bottomPadding: 10
    spacing: 8
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    font.pixelSize: 14
    font.weight: Font.Medium

    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }

    contentItem: Item {
        clip: true
        implicitWidth: caption.implicitWidth + (symbol.visible ? symbol.implicitWidth + control.spacing : 0)
        implicitHeight: Math.max(caption.implicitHeight, symbol.visible ? symbol.implicitHeight : 0)
        Row {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.implicitWidth)
            spacing: symbol.visible ? control.spacing : 0
            Icon {
                id: symbol
                anchors.verticalCenter: parent.verticalCenter
                glyph: control.glyph
                visible: control.glyph.length > 0
                size: 16
                color: control.foreground
            }
            Text {
                id: caption
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - (symbol.visible ? symbol.width + parent.spacing : 0))
                text: control.text
                font: control.font
                color: control.foreground
                textFormat: Text.PlainText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    background: Rectangle {
        radius: 12
        color: !control.enabled ? AppTheme.surface
            : control.accentState
                ? (control.down ? Qt.darker(AppTheme.accent, 1.20)
                   : control.hovered ? (AppTheme.dark ? AppTheme.accentHover : Qt.darker(AppTheme.accent, 1.10)) : AppTheme.accent)
                : control.down ? AppTheme.panelActive
                : control.hovered ? AppTheme.panelHover : AppTheme.panel
        border.width: control.visualFocus ? 2 : (control.accentState && control.enabled ? 0 : 1)
        border.color: control.visualFocus ? AppTheme.accent : AppTheme.borderSubtle
        Behavior on color { ColorAnimation { duration: 100 } }
    }
}
