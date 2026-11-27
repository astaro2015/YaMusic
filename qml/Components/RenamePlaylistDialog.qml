import QtQuick
import QtQuick.Controls.Basic
import YaMusic 1.0

// One implementation for the card menu and the playlist page.
ModernDialog {
    id: root
    property string newName: ""
    readonly property string requestedName: nameField.text.trim()
    title: qsTr("Новое название")
    width: 360
    standardButtons: Dialog.Ok | Dialog.Cancel
    footer: DialogButtonBox { delegate: ModernButton {} }
    contentItem: ModernTextField {
        id: nameField
        objectName: "playlistNameField"
        placeholderText: qsTr("Название плейлиста")
        onAccepted: if (root.requestedName.length > 0) root.accept()
    }
    function refreshAcceptButton() {
        const button = root.standardButton(Dialog.Ok)
        if (button) button.enabled = root.requestedName.length > 0
    }
    onRequestedNameChanged: if (root.opened) refreshAcceptButton()
    onAboutToShow: nameField.text = root.newName
    onOpened: {
        nameField.forceActiveFocus()
        nameField.selectAll()
        refreshAcceptButton()
    }
}
