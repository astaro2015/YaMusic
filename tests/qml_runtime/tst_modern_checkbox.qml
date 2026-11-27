import QtQuick
import QtTest
import YaMusic 1.0

Item {
    id: scene
    width: 420; height: 300
    property bool setting: false
    ModernCheckBox {
        id: option
        x: 20; y: 30; width: 360
        text: "A readable setting with a longer label"
        checked: scene.setting
        onClicked: scene.setting = checked
    }
    SignalSpy { id: clicks; target: option; signalName: "clicked" }
    TestCase {
        name: "ModernCheckBoxRuntime"
        when: windowShown
        function init() {
            option.enabled = true
            scene.setting = false
            AppTheme.dark = false
            clicks.clear()
            mouseMove(scene, 410, 280)
        }
        function test_theme_data() { return [{tag:"light",dark:false},{tag:"dark",dark:true}] }
        function test_theme(data) {
            AppTheme.dark = data.dark
            compare(option.contentItem.color, AppTheme.textPrimary)
            compare(option.indicator.width, 20)
            compare(option.indicator.height, 20)
            compare(option.indicator.radius, 4)
            verify(option.contentItem.x + option.contentItem.width <= option.indicator.x)
            compare(option.indicator.color, AppTheme.panelSecondary)
            mouseClick(option, 12, option.height / 2)
            compare(clicks.count, 1)
            compare(scene.setting, true)
            compare(option.checked, true)
            compare(option.indicator.color, AppTheme.accent)
            mouseClick(option, option.indicator.x + 10, option.height / 2)
            compare(clicks.count, 2)
            compare(scene.setting, false)
            option.enabled = false
            compare(option.contentItem.color, AppTheme.textSecondary)
            mouseClick(option, 12, option.height / 2)
            compare(clicks.count, 2)
            compare(scene.setting, false)
            scene.setting = true
            compare(option.checked, true)
        }
        function test_keyboard() {
            option.forceActiveFocus(Qt.TabFocusReason)
            tryCompare(option, "activeFocus", true)
            tryCompare(option, "visualFocus", true)
            compare(option.indicator.border.width, 2)
            keyClick(Qt.Key_Space)
            compare(scene.setting, true)
            keyClick(Qt.Key_Space)
            compare(scene.setting, false)
            compare(clicks.count, 2)
        }
    }
}
