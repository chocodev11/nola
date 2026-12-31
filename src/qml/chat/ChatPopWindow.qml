pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Zalos

T.ApplicationWindow {
    id: popWindow
    objectName: "chatPopWindow"
    required property ChatWindow chatWindow
    readonly property list<var> noMemberAvatars: []
    property bool placed: false

    transientParent: null
    title: popWindow.chatWindow.name
    width: popWindow.chatWindow.savedWidth > 0 ? popWindow.chatWindow.savedWidth : Theme.dp(420)
    height: popWindow.chatWindow.savedHeight > 0 ? popWindow.chatWindow.savedHeight : Theme.dp(640)
    minimumWidth: Theme.dp(340)
    minimumHeight: Theme.dp(420)
    visible: popWindow.placed && !ZaloClient.appLock.locked
    color: ThemeManager.chatBackgroundColor
    font.family: Theme.fontFamily
    flags: ZaloClient.customWindowFrameActive ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window

    function cascade(): void {
        const main = UiWindow.windowItem;
        const step = Theme.dp(28) * popWindow.chatWindow.slot;
        const left = main ? main.x + (main.width - popWindow.width) / 2 : 0;
        const top = main ? main.y : 0;
        popWindow.x = Math.max(Screen.virtualX, Math.min(left + step, Screen.virtualX + Screen.width - popWindow.width));
        popWindow.y = Math.max(Screen.virtualY, Math.min(top + step, Screen.virtualY + Screen.desktopAvailableHeight - popWindow.height));
    }

    Component.onCompleted: {
        popWindow.chatWindow.attach(popWindow);
        popWindow.cascade();
        popWindow.placed = true;
    }
    Component.onDestruction: {
        if (ImageViewerState.open && ImageViewerState.host === popWindow.chatWindow.conversationId) ImageViewerState.close();
    }
    onWidthChanged: if (popWindow.placed) sizeTimer.restart()
    onHeightChanged: if (popWindow.placed) sizeTimer.restart()

    header: WindowTitleBar {
        window: popWindow
        visible: ZaloClient.customWindowFrameActive && popWindow.visibility !== Window.FullScreen
        height: visible ? implicitHeight : 0
    }

    WindowResizeFrame {
        parent: T.Overlay.overlay
        window: popWindow
        visible: ZaloClient.customWindowFrameActive
    }

    Timer {
        id: sizeTimer
        interval: 500
        onTriggered: if (popWindow.visibility === Window.Windowed) popWindow.chatWindow.saveSize(popWindow.width, popWindow.height)
    }

    Connections {
        target: popWindow.chatWindow
        function onRaiseRequested(): void {
            if (popWindow.visibility === Window.Minimized) popWindow.showNormal();
            popWindow.raise();
            popWindow.requestActivate();
        }
    }

    Connections {
        target: ZaloClient
        function onNotice(message: string): void {
            if (!popWindow.active) return;
            noticeText.text = message;
            noticeBox.visible = true;
            noticeTimer.restart();
        }
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("privacy.antiPeeking")
        enabled: !ZaloClient.appLock.locked
        onActivated: ZaloClient.setAntiPeeking(!ZaloClient.antiPeeking)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.lock")
        enabled: ZaloClient.appLock.hasPasscode && !ZaloClient.appLock.locked
        onActivated: ZaloClient.appLock.lock()
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.hide")
        onActivated: popWindow.showMinimized()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            objectName: "popHeader"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.dp(56)
            color: ThemeManager.chatChromeColor

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.dp(12)
                anchors.rightMargin: Theme.dp(10)
                spacing: Theme.dp(10)

                ZAvatar {
                    size: 36
                    avatarUrl: popWindow.chatWindow.avatar
                    name: popWindow.chatWindow.name
                    isOnline: popWindow.chatWindow.online
                    isGroup: popWindow.chatWindow.isGroup
                    isVerified: popWindow.chatWindow.isOfficial || popWindow.chatWindow.isCloud
                    memberCount: popWindow.chatWindow.memberCount
                    memberAvatars: popWindow.chatWindow.isGroup
                        ? ZaloClient.groupComposite(popWindow.chatWindow.conversationId, popWindow.chatWindow.memberCount)
                        : popWindow.noMemberAvatars
                    showStatusDot: !popWindow.chatWindow.isGroup && !popWindow.chatWindow.isOfficial && !popWindow.chatWindow.isCloud
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    ZText {
                        objectName: "popTitle"
                        Layout.fillWidth: true
                        text: popWindow.chatWindow.name
                        elide: Text.ElideRight
                        font.pixelSize: Theme.fontSubtitle
                        font.weight: Font.DemiBold
                    }
                    ZText {
                        objectName: "popSubtitle"
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: popWindow.chatWindow.subtitle
                        elide: Text.ElideRight
                        font.pixelSize: Theme.fontSmall
                        color: ThemeManager.secondaryTextColor
                    }
                }

                ZIconButton {
                    objectName: "popOpenInMain"
                    iconName: "open_external"
                    iconSize: 18
                    tooltip: I18n.t("Mở trong cửa sổ chính", "Open in the main window")
                    onClicked: popWindow.chatWindow.openInMain()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: ThemeManager.borderColor
            }
        }

        ChatAntiPeekingBar {}

        ChatPopMessages {
            id: messages
            Layout.fillWidth: true
            Layout.fillHeight: true
            chatWindow: popWindow.chatWindow
            input: composer.input
        }

        ChatPopComposer {
            id: composer
            Layout.fillWidth: true
            chatWindow: popWindow.chatWindow
            areaHeight: popWindow.height
            onJumpRequested: function(msgId: string): void { messages.jumpTo(msgId, ""); }
        }
    }

    ChatDropArea {
        enabled: !composer.locked
        onFilesDropped: function(urls: var): void { composer.addFiles(urls); }
        onTextDropped: function(content: string): void { composer.insertText(content); }
    }

    ChatUndoRecallBar {
        visible: ZaloClient.pendingRecallConversation === popWindow.chatWindow.conversationId
        areaWidth: popWindow.width
        z: 60
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.dp(110)
    }

    ZSurface {
        id: noticeBox
        visible: false
        z: 61
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.dp(164)
        width: Math.min(popWindow.width - Theme.dp(32), noticeText.implicitWidth + Theme.dp(32))
        height: noticeText.implicitHeight + Theme.dp(20)
        radius: Theme.corner(8)

        ZText {
            id: noticeText
            objectName: "popNoticeText"
            anchors.centerIn: parent
            width: Math.min(implicitWidth, noticeBox.width - Theme.dp(32))
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.fontSmall
        }
        Timer {
            id: noticeTimer
            interval: 4000
            onTriggered: noticeBox.visible = false
        }
    }

    Loader {
        anchors.fill: parent
        z: 1500
        active: ImageViewerState.open && ImageViewerState.host === popWindow.chatWindow.conversationId
        source: active ? Qt.resolvedUrl("ImageViewer.qml") : ""
    }
}
