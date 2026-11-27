import QtQuick
import QtTest
import YaMusic 1.0
Item {
    width: 420; height: 360
    ModernComboBox {
        id: selector
        x: 20; y: 30; width: 360
        textRole: "title"; valueRole: "value"
        model: [{title:"Event-driven",value:0},{title:"Polling",value:1}]
    }
    SignalSpy { id: activated; target: selector; signalName: "activated" }
    TestCase {
        name: "ModernComboBoxRuntime"
        when: windowShown
        function init() {
            selector.enabled = true
            selector.currentIndex = 0
            AppTheme.dark = false
            activated.clear()
        }
        function cleanup() { selector.popup.close(); tryCompare(selector.popup,"visible",false) }
        function test_theme_data() { return [{tag:"light",dark:false},{tag:"dark",dark:true}] }
        function test_theme(data) {
            AppTheme.dark = data.dark
            compare(selector.contentItem.color, AppTheme.textPrimary)
            compare(selector.background.radius,12)
            compare(selector.currentValue,0)
            selector.forceActiveFocus(Qt.TabFocusReason)
            tryCompare(selector,"activeFocus",true)
            keyClick(Qt.Key_Down)
            compare(selector.currentValue,1)
            compare(activated.count,1)
            selector.enabled = false
            compare(selector.contentItem.color,AppTheme.textDisabled)
            mouseClick(selector,30,20)
            verify(!selector.popup.visible)
        }
        function test_popup_selection() {
            mouseClick(selector,30,20)
            tryCompare(selector.popup,"visible",true)
            const view = selector.popup.contentItem
            tryCompare(view,"count",2)
            tryVerify(function() { return view.itemAtIndex(1) !== null })
            const row = view.itemAtIndex(1)
            tryVerify(function() { return row.visible && row.height > 0 && row.width > 0 })
            compare(row.contentItem.color,AppTheme.textPrimary)
            mouseClick(row,row.width/2,row.height/2)
            tryCompare(selector,"currentValue",1)
            tryCompare(selector.popup,"visible",false)
            compare(activated.count,1)
        }
    }
}
