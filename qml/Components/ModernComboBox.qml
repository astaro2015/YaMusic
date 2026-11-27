import QtQuick
import QtQuick.Controls.Basic as Basic
import YaMusic 1.0

// Keep ComboBox model, keyboard navigation and selection semantics in Qt.
Basic.ComboBox {
    id: control
    implicitHeight: 44
    leftPadding: 14
    rightPadding: 38
    topPadding: 8
    bottomPadding: 8
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    font.pixelSize: 14
    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    indicator: Icon {
        x: control.mirrored ? 12 : control.width - width - 12
        y: (control.height - height) / 2
        glyph: "chevronDown"
        size: 16
        color: control.enabled ? AppTheme.textPrimary : AppTheme.textDisabled
    }
    contentItem: Text {
        text: control.displayText
        textFormat: Text.PlainText
        font: control.font
        color: control.enabled ? AppTheme.textPrimary : AppTheme.textDisabled
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 12
        color: !control.enabled ? AppTheme.panelSecondary
            : control.down ? AppTheme.panelActive
            : control.hovered ? AppTheme.panelHover : AppTheme.panel
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? AppTheme.accent : AppTheme.borderSubtle
    }
    delegate: Basic.ItemDelegate {
        id: option
        required property int index
        width: ListView.view ? ListView.view.width : control.width
        height: 40
        text: control.textAt(index)
        font: control.font
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: control.textAt(index)
            textFormat: Text.PlainText
            color: AppTheme.textPrimary
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 6
            color: option.highlighted || option.hovered ? AppTheme.panelHover
                : index === control.currentIndex ? AppTheme.panelActive : "transparent"
        }
    }
    popup: Basic.Popup {
        popupType: Basic.Popup.Item
        y: control.height + 2
        width: control.width
        padding: 5
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 300)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            Basic.ScrollBar.vertical: Basic.ScrollBar { policy: Basic.ScrollBar.AsNeeded }
        }
        background: Rectangle {
            radius: 12
            color: AppTheme.panel
            border.color: AppTheme.border
        }
    }
}
