pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

ZSurface {
    id: typingIndicatorPill
    objectName: "typingPill"
    property ChatWindow chatWindow: null
    readonly property bool isPartnerTyping: typingIndicatorPill.chatWindow ? typingIndicatorPill.chatWindow.typing
                                                                          : ZaloClient.currentConversationIsTyping
    readonly property string statusText: typingIndicatorPill.chatWindow ? typingIndicatorPill.chatWindow.status
                                                                       : ZaloClient.currentConversationStatus
    implicitWidth: typingRow.implicitWidth + 20
    width: implicitWidth
    height: Theme.dp(22)
    radius: Theme.dp(11)
    visible: opacity > 0
    opacity: typingIndicatorPill.isPartnerTyping ? 1.0 : 0.0
    Behavior on opacity { NumberAnimation { duration: 180 } }

    RowLayout {
        id: typingRow
        anchors.fill: typingIndicatorPill
        anchors.leftMargin: 9
        anchors.rightMargin: 10
        spacing: 5

        Row {
            spacing: 3
            Layout.alignment: Qt.AlignVCenter

            Repeater {
                model: 3
                Rectangle {
                    id: dot
                    required property int index
                    readonly property int dotIndex: dot.index
                    width: 4
                    height: 4
                    radius: 2
                    color: Theme.zaloBlue

                    SequentialAnimation on y {
                        running: typingIndicatorPill.isPartnerTyping && typingIndicatorPill.visible && UiWindow.showing
                        loops: Animation.Infinite
                        PauseAnimation { duration: dot.dotIndex * 140 }
                        NumberAnimation { from: 0; to: -3; duration: 240; easing.type: Easing.OutQuad }
                        NumberAnimation { from: -3; to: 0; duration: 240; easing.type: Easing.InQuad }
                        PauseAnimation { duration: (2 - dot.dotIndex) * 140 }
                    }
                }
            }
        }

        ZText {
            text: typingIndicatorPill.statusText !== "" ? typingIndicatorPill.statusText : I18n.t("Đang soạn tin...", "Typing...")
            font.pixelSize: Theme.fontCaption
            font.italic: true
            color: Theme.zaloBlue
        }
    }
}
