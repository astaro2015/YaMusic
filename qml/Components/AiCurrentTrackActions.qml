import QtQuick
import YaMusic 1.0

Column {
    id: root
    property var controller
    spacing: 8
    readonly property bool validTrack: !!controller && !controller.currentTrackLocal && /^[1-9][0-9]{0,19}$/.test(controller.currentTrackId)
    readonly property bool validArtist: !!controller && !controller.currentTrackLocal && /^[1-9][0-9]{0,19}$/.test(controller.currentTrackArtistId)
    // Invokable C++ methods do not advertise their data dependencies to QML.
    // The revision is deliberately read even when the track ID stays unchanged.
    readonly property bool trackMarked: {
        if (!validTrack) return false
        controller.aiRevision
        return controller.isManualAiEntry(controller.currentTrackId, false)
    }
    readonly property bool artistMarked: {
        if (!validArtist) return false
        controller.aiRevision
        return controller.isManualAiEntry(controller.currentTrackArtistId, true)
    }
    Text {
        width: parent.width
        color: AppTheme.textPrimary
        font.weight: Font.DemiBold
        text: qsTr("Текущий онлайн-трек")
    }
    Text {
        width: parent.width
        color: AppTheme.textSecondary
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: root.controller && root.controller.currentTrackId.length > 0
            ? root.controller.currentTrackTitle + " / " + root.controller.currentTrackArtist
            : qsTr("Трек не выбран")
    }
    Text {
        width: parent.width
        color: AppTheme.textSecondary
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        objectName: "aiCurrentReason"
        text: {
            if (!root.controller) return ""
            root.controller.aiRevision
            root.controller.currentTrackId
            root.controller.currentTrackArtistId
            root.controller.currentTrackLocal
            return root.controller.currentAiReason()
        }
    }
    Flow {
        width: parent.width
        spacing: 8
        ModernButton {
            objectName: "aiMarkTrack"
            text: qsTr("Отметить текущий трек")
            enabled: root.validTrack && !root.trackMarked
            onClicked: if (enabled) root.controller.setManualAiEntry(root.controller.currentTrackId, false, true)
        }
        ModernButton {
            objectName: "aiUnmarkTrack"
            text: qsTr("Снять отметку трека")
            enabled: root.validTrack && root.trackMarked
            onClicked: if (enabled) root.controller.setManualAiEntry(root.controller.currentTrackId, false, false)
        }
        ModernButton {
            objectName: "aiMarkArtist"
            text: qsTr("Отметить основного исполнителя")
            enabled: root.validArtist && !root.artistMarked
            onClicked: if (enabled) root.controller.setManualAiEntry(root.controller.currentTrackArtistId, true, true)
        }
        ModernButton {
            objectName: "aiUnmarkArtist"
            text: qsTr("Снять отметку исполнителя")
            enabled: root.validArtist && root.artistMarked
            onClicked: if (enabled) root.controller.setManualAiEntry(root.controller.currentTrackArtistId, true, false)
        }
    }

}
