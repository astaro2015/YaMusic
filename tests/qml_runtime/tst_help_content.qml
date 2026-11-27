import QtQuick
import QtTest
import YaMusic 1.0
Item {
    width: 420; height: 360
    HelpContent { id: help; width: 380 }
    TestCase {
        name: "HelpContentRuntime"
        when: windowShown
        function test_topics_and_layout() {
            compare(help.topics.length, 12)
            for (let i = 0; i < help.topics.length; ++i) {
                verify(help.topics[i].title.length > 0)
                verify(help.topics[i].body.length > 100)
            }
            for (let dark of [false, true]) {
                AppTheme.dark = dark
                tryVerify(function() { return help.implicitHeight > 360 })
                compare(help.children[0].color, AppTheme.textPrimary)
            }
        }
        function cleanup() { AppTheme.dark = false }
    }
}
