import QtQuick
import QtQuick.Controls.Basic
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 520; height: 380
    ModernTextField { id: field; x: 20; y: 20; width: 300; text: "Text" }
    ModernSlider { id: slider; x: 20; y: 80; width: 260; from: 0; to: 12; stepSize: 1; value: 4 }
    RenamePlaylistDialog { id: rename; parent: scene }
    ModernMenu { id: menu; parent: scene; ModernMenuItem { id: entry; text: "Open" } }
    SignalSpy { id: accepted; target: rename; signalName: "accepted" }
    TestCase {
        name: "UiAuditRuntime"
        when: windowShown
        function init() {
            AppTheme.dark = false
            field.enabled = true
            slider.enabled = true
            slider.value = 4
            accepted.clear()
        }
        function cleanup() {
            rename.close(); menu.close()
            tryCompare(rename, "visible", false)
            tryCompare(menu, "visible", false)
        }
        function test_theme_data() { return [{tag:"light",dark:false},{tag:"dark",dark:true}] }
        function test_theme(data) {
            AppTheme.dark = data.dark
            compare(field.color, AppTheme.textPrimary)
            compare(field.background.color, AppTheme.panel)
            compare(rename.background.color, AppTheme.panel)
            compare(rename.header.color, AppTheme.textPrimary)
            compare(menu.background.color, AppTheme.panel)
            compare(entry.contentItem.color, AppTheme.textPrimary)
            slider.forceActiveFocus(Qt.TabFocusReason)
            tryCompare(slider, "activeFocus", true)
            keyClick(Qt.Key_Right)
            compare(slider.value, 5)
            slider.enabled = false
            compare(slider.handle.color, AppTheme.textDisabled)
            field.enabled = false
            compare(field.color, AppTheme.textSecondary)
        }
        function test_rename_reset_and_submit() {
            rename.newName = "Old name"
            rename.open()
            tryCompare(rename, "opened", true)
            const edit = rename.contentItem
            tryCompare(edit, "text", "Old name")
            tryCompare(edit, "activeFocus", true)
            edit.text = "   "
            tryCompare(rename.standardButton(Dialog.Ok), "enabled", false)
            keyClick(Qt.Key_Return)
            compare(accepted.count, 0)
            edit.text = "  New name  "
            tryCompare(rename.standardButton(Dialog.Ok), "enabled", true)
            compare(rename.requestedName, "New name")
            keyClick(Qt.Key_Return)
            tryCompare(accepted, "count", 1)
            tryCompare(rename, "visible", false)
            rename.newName = "Another playlist"
            rename.open()
            tryCompare(rename, "opened", true)
            compare(edit.text, "Another playlist")
            edit.text = "Unsaved"
            rename.reject()
            tryCompare(rename, "visible", false)
            compare(accepted.count, 1)
            rename.open()
            tryCompare(rename, "opened", true)
            compare(edit.text, "Another playlist")
        }
    }
}
