import QtQuick
import QtQuick.Controls
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 420; height: 300
    ModernButton {
        id: action
        x: 30; y: 30; width: 180; height: 48
        text: "Action"; glyph: "check"
    }
    SignalSpy { id: clicks; target: action; signalName: "clicked" }
    Dialog {
        id: confirmation
        title: "Confirmation"
        // Keep the popup within the QuickTest window with a real content area.
        // Platform styles may otherwise choose a different popup window or
        // derive an unsuitable size from an empty dialog.
        parent: scene
        popupType: Popup.Item
        anchors.centerIn: parent
        width: 320
        modal: true
        focus: true
        contentItem: Label { text: "Confirm the operation?"; wrapMode: Text.WordWrap }
        standardButtons: Dialog.Ok | Dialog.Cancel
        footer: DialogButtonBox { delegate: ModernButton {} }
    }
    SignalSpy { id: accepted; target: confirmation; signalName: "accepted" }
    SignalSpy { id: rejected; target: confirmation; signalName: "rejected" }
    SignalSpy { id: dialogClicks; signalName: "clicked" }
    TestCase {
        name: "ModernButtonRuntime"
        when: windowShown
        function init() {
            action.enabled = true
            action.emphasized = false
            action.destructive = false
            action.checkable = false
            action.checked = false
            AppTheme.dark = false
            clicks.clear(); accepted.clear(); rejected.clear()
            mouseMove(action.parent, 390, 260)
        }
        function test_states_data() { return [{tag:"light",dark:false},{tag:"dark",dark:true}] }
        function test_states(data) {
            AppTheme.dark = data.dark
            compare(action.foreground, AppTheme.textPrimary)
            compare(action.background.radius, 12)
            verify(action.implicitHeight >= 44)
            tryCompare(action.background, "color", AppTheme.panel)
            mouseMove(action, 15, 15)
            tryCompare(action, "hovered", true)
            tryCompare(action.background, "color", AppTheme.panelHover)
            mousePress(action, 15, 15, Qt.LeftButton)
            compare(action.down, true)
            tryCompare(action.background, "color", AppTheme.panelActive)
            mouseRelease(action, 15, 15, Qt.LeftButton)
            compare(clicks.count, 1)
            action.enabled = false
            compare(action.foreground, AppTheme.textSecondary)
            tryCompare(action.background, "color", AppTheme.surface)
            mouseClick(action, 15, 15, Qt.LeftButton)
            compare(clicks.count, 1)
        }
        function test_keyboard_checkable() {
            action.checkable = true
            action.forceActiveFocus(Qt.TabFocusReason)
            tryCompare(action, "activeFocus", true)
            tryCompare(action, "visualFocus", true)
            compare(action.background.border.width, 2)
            keyClick(Qt.Key_Space)
            compare(clicks.count, 1)
            compare(action.checked, true)
            compare(action.accentState, true)
            keyClick(Qt.Key_Space)
            compare(clicks.count, 2)
            compare(action.checked, false)
        }
        function cleanup() {
            // A failed assertion must not leave the modal popup over the next test.
            if (confirmation.visible) confirmation.close()
            tryCompare(confirmation, "visible", false)
            dialogClicks.target = null
        }
        function clickDialogButton(which) {
            let button = confirmation.standardButton(which)
            verify(button !== null, "Missing standard button: " + which)
            tryCompare(button, "visible", true)
            tryCompare(button, "enabled", true)
            verify(waitForPolish(confirmation.footer), "Dialog footer layout did not settle")
            verify(waitForPolish(confirmation.footer.contentItem), "Dialog button layout did not settle")
            // Convert the center to the actual test scene, not coordinates
            // local to a popup that may have been reparented to the overlay.
            let p = button.mapToItem(scene, button.width / 2, button.height / 2)
            let geometry = "button " + which + " size=" + button.width + "x" + button.height
                         + " scene center=" + p.x + "," + p.y
            verify(button.width > 0 && button.height > 0, geometry)
            verify(p.x >= 0 && p.y >= 0 && p.x < scene.width && p.y < scene.height, geometry)
            dialogClicks.target = button
            verify(dialogClicks.valid, "Could not observe clicked signal")
            dialogClicks.clear()
            mouseMove(scene, p.x, p.y)
            mousePress(scene, p.x, p.y, Qt.LeftButton)
            let wasDown = button.down
            // Always release the mouse, even if the press was not delivered.
            mouseRelease(scene, p.x, p.y, Qt.LeftButton)
            compare(wasDown, true, "Mouse press not delivered: " + geometry)
            tryCompare(dialogClicks, "count", 1, 2000, "Missing clicked: " + geometry)
        }
        function test_dialog_actions() {
            confirmation.open()
            tryCompare(confirmation, "opened", true)
            clickDialogButton(Dialog.Ok)
            tryCompare(accepted, "count", 1)
            compare(rejected.count, 0)
            tryCompare(confirmation, "visible", false)
            confirmation.open()
            tryCompare(confirmation, "opened", true)
            clickDialogButton(Dialog.Cancel)
            tryCompare(rejected, "count", 1)
            compare(accepted.count, 1)
            tryCompare(confirmation, "visible", false)
        }
    }
}
