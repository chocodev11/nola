pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

ZSurface {
    id: undoRecallBar
    objectName: "undoRecallBar"
    property real areaWidth: 0
    property int secondsLeft: 3
    width: Math.min(undoRecallBar.areaWidth - Theme.dp(32), undoRecallRow.implicitWidth + Theme.dp(24))
    height: Theme.dp(44)
    radius: Theme.corner(8)

    Timer {
        interval: 1000
        repeat: true
        running: undoRecallBar.visible && undoRecallBar.secondsLeft > 1
        onTriggered: undoRecallBar.secondsLeft = undoRecallBar.secondsLeft - 1
    }
    Connections {
        target: ZaloClient
        function onPendingRecallChanged(): void { undoRecallBar.secondsLeft = 3; }
    }

    RowLayout {
        id: undoRecallRow
        anchors.fill: parent
        anchors.leftMargin: Theme.dp(16)
        anchors.rightMargin: Theme.dp(8)
        spacing: Theme.dp(12)
        ZText {
            Layout.fillWidth: true
            text: I18n.t("Tin nhắn sẽ được thu hồi sau %1 giây", "Message will be recalled in %1 s").arg(undoRecallBar.secondsLeft)
            elide: Text.ElideRight
        }
        ZButton {
            objectName: "undoRecallButton"
            variant: "tonal"
            text: I18n.t("Hoàn tác", "Undo")
            onClicked: ZaloClient.undoRecallMessage()
        }
    }
}
