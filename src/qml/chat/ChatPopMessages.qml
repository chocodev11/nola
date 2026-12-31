pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Zalos

Item {
    id: root
    objectName: "popMessages"
    required property ChatWindow chatWindow
    required property ZTextArea input
    readonly property bool atEnd: list.distanceToEnd < Theme.dp(48)
    property string flashMsgId: ""
    property string touchActionMsgId: ""
    property string menuMessageId: ""
    property string menuMessageText: ""
    property bool menuMessageIsMine: false
    property string menuMessageType: ""
    property string menuMessageUrl: ""
    property string deleteEveryoneMsgId: ""
    property string mapLabel: ""
    property string mapFallbackHref: ""
    property real mapLat: 0
    property real mapLng: 0
    property string reactionMsgId: ""
    property string reactionTab: ""
    property ReactionDetailView reactionView: null
    property list<string> seenUids: []
    property list<var> viewerItems: []
    property ChatMessageMenu messageMenu: null
    property ZPopupMenu mapMenu: null
    property ZPopup reactionPopup: null
    property ZPopup seenPopup: null
    property ZConfirmDialog deleteDialog: null

    onAtEndChanged: root.chatWindow.setAtEnd(root.atEnd)

    function jumpTo(msgId: string, cliMsgId: string): void {
        let row = root.chatWindow.messageModel.rowOfMessage(msgId);
        if (row < 0 && cliMsgId !== "") row = root.chatWindow.messageModel.rowOfMessage(cliMsgId);
        if (row < 0) root.chatWindow.openInMain(msgId);
        else root.showRow(row);
    }

    function showRow(row: int): void {
        scrollPolicy.stopFollowing();
        list.positionViewAtIndex(row, ListView.Center);
        root.flashMsgId = root.chatWindow.messageModel.messageIdAt(row);
        flashTimer.restart();
    }

    function showFromRow(row: int): void {
        list.positionViewAtIndex(row, ListView.Beginning);
        list.forceLayout();
        if (root.atEnd) list.scrollToEnd();
    }

    function openViewer(msgId: string): void {
        root.viewerItems = root.chatWindow.messageModel.mediaItems();
        const start = Math.max(0, root.chatWindow.messageModel.mediaIndexOf(msgId));
        ImageViewerState.showIn(root.chatWindow.conversationId, root.chatWindow.name, root.viewerItems, start);
    }

    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        menuSource.source = msg;
        menuInfoSource.source = root.chatWindow.menuInfoFor(menuSource.messageId);
        if (!menuInfoSource.hasMenu) return;
        if (!root.messageMenu) root.messageMenu = messageMenuComponent.createObject(root, { parent: root }) as ChatMessageMenu;
        const menu = root.messageMenu;
        menu.fill(menuInfoSource);
        root.menuMessageId = menuSource.messageId;
        root.menuMessageText = menuSource.text;
        root.menuMessageIsMine = menuSource.isMine;
        root.menuMessageType = menuSource.messageType;
        root.menuMessageUrl = menuSource.url;
        menu.canModerate = root.chatWindow.canModerate();
        const p = root.mappedPoint(item, mx, my);
        root.placePopup(menu, p.x, p.y);
        menu.open();
    }

    function mappedPoint(item: Item, x: real, y: real): point {
        return root.mapFromItem(item, x, y);
    }

    function placePopup(menu: T.Popup, px: real, py: real): void {
        const height = Math.max(menu.height, menu.implicitHeight);
        menu.x = PopupPlacement.contextLeft(px, menu.width, root.width);
        menu.y = PopupPlacement.contextTop(py, height, root.height);
    }

    function openMapPicker(anchor: Item, lat: real, lng: real, label: string, fallbackHref: string): void {
        root.mapLat = lat;
        root.mapLng = lng;
        root.mapLabel = label;
        root.mapFallbackHref = fallbackHref;
        if (!root.mapMenu) root.mapMenu = mapMenuComponent.createObject(root, { parent: root }) as ZPopupMenu;
        const p = root.mappedPoint(anchor, 0, anchor.height + Theme.dp(4));
        root.placePopup(root.mapMenu, p.x, p.y);
        root.mapMenu.open();
    }

    function openReactionDetails(msgId: string): void {
        root.reactionMsgId = msgId;
        root.reactionTab = "";
        root.reactionView = root.chatWindow.reactionDetailView(msgId);
        if (!root.reactionPopup) root.reactionPopup = reactionComponent.createObject(root, { parent: root }) as ZPopup;
        root.reactionPopup.open();
    }

    function openSeenDetails(uids: list<string>): void {
        root.seenUids = uids || [];
        if (!root.seenPopup) root.seenPopup = seenComponent.createObject(root, { parent: root }) as ZPopup;
        root.seenPopup.open();
    }

    function confirmDeleteForEveryone(msgId: string): void {
        root.deleteEveryoneMsgId = msgId;
        if (!root.deleteDialog) root.deleteDialog = deleteComponent.createObject(root, { parent: root }) as ZConfirmDialog;
        root.deleteDialog.open();
    }

    function translate(msgId: string, text: string): void {
        if (ZaloClient.translator.mode !== "ask") ZaloClient.translator.translate(msgId, text);
        else root.chatWindow.openInMain(msgId);
    }

    MessageMenuMessageView { id: menuSource }
    MessageMenuInfoView { id: menuInfoSource }
    Binding { target: root.reactionView; property: "tab"; value: root.reactionTab }

    ChatScrollPolicy {
        id: scrollPolicy
        contentY: list.contentY
        originY: list.originY
        contentHeight: list.contentHeight
        topMargin: list.topMargin
        bottomMargin: list.bottomMargin
        viewHeight: list.height
        count: list.count
        moving: list.moving
        flicking: list.flicking
        atYBeginning: list.atYBeginning
        loadingHistory: root.chatWindow.loadingHistory
        historyExhausted: root.chatWindow.historyExhausted
        onLoadOlderRequested: root.chatWindow.loadOlder()
        onFollowEndRequested: function(deferred: bool): void {
            if (deferred) followTimer.restart();
            else list.scrollToEnd();
        }
    }
    Timer { id: followTimer; interval: 0; onTriggered: if (scrollPolicy.stickToBottom) list.scrollToEnd() }
    Timer { id: resettingClearTimer; interval: 0; onTriggered: scrollPolicy.endReset() }
    Timer { id: rowScrollTimer; property int row: 0; interval: 0; onTriggered: root.showFromRow(row) }
    Timer { id: flashTimer; interval: 1600; onTriggered: root.flashMsgId = "" }

    ListView {
        id: list
        objectName: "popMessageList"
        anchors.fill: parent
        clip: true
        model: root.chatWindow.messageModel
        reuseItems: false
        highlightFollowsCurrentItem: false
        cacheBuffer: Math.round(Math.max(Theme.dp(400), height * 0.75))
        boundsBehavior: Flickable.StopAtBounds
        topMargin: Theme.dp(12)
        bottomMargin: Theme.dp(14)
        readonly property real viewportY: Math.floor(contentY / 120) * 120
        readonly property real distanceToEnd: Math.max(0, originY + contentHeight + bottomMargin - height - contentY)
        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }

        function scrollToEnd(): void {
            scrollPolicy.beginAutoScroll();
            list.positionViewAtEnd();
            list.contentY = scrollPolicy.endTargetY(list.contentY);
            scrollPolicy.endAutoScroll();
        }

        Component.onCompleted: followTimer.restart()

        header: Item {
            width: list.width
            height: root.chatWindow.loadingHistory ? Theme.dp(36) : 0
            ZBusyIndicator {
                anchors.centerIn: parent
                width: Theme.dp(24)
                height: Theme.dp(24)
                visible: root.chatWindow.loadingHistory
                running: visible && UiWindow.showing
            }
        }

        delegate: ChatMessageRow {
            chatWindow: root.chatWindow
            listWidth: list.width
            listCount: list.count
            settling: root.chatWindow.loadingHistory
            viewportY: list.viewportY
            viewportHeight: list.height
            scrolling: list.moving || list.flicking
            searchFocusId: ""
            flashMsgId: root.flashMsgId
            touchActionMsgId: root.touchActionMsgId
            onTouchActionRequested: function(touchMsgId: string): void { root.touchActionMsgId = touchMsgId; }
            onFocusComposerRequested: root.input.forceActiveFocus()
            onOpenMessageMenuRequested: function(item: Item, msg: var, mx: real, my: real): void { root.openMessageMenu(item, msg, mx, my); }
            onOpenMapPickerRequested: function(anchor: Item, lat: real, lng: real, label: string, fallbackHref: string): void { root.openMapPicker(anchor, lat, lng, label, fallbackHref); }
            onOpenReactionDetailsRequested: function(msgId: string, anchor: Item): void { root.openReactionDetails(msgId); }
            onOpenSeenDetailsRequested: function(uids: var): void { root.openSeenDetails(uids); }
            onOpenViewerRequested: function(msgId: string): void { root.openViewer(msgId); }
            onJumpToMessageRequested: function(msgId: string, cliMsgId: string): void { root.jumpTo(msgId, cliMsgId); }
        }
    }

    Connections {
        target: root.chatWindow.messageModel
        function onIncomingAppended(count: int): void {
            scrollPolicy.noteIncoming(count);
        }
        function onUnreadMarkerChanged(row: int): void {
            const scrollRow = scrollPolicy.markerScrollRow(row);
            if (scrollRow < 0) return;
            rowScrollTimer.row = scrollRow;
            rowScrollTimer.restart();
        }
        function onModelAboutToBeReset(): void {
            scrollPolicy.beginReset();
        }
        function onModelReset(): void {
            resettingClearTimer.restart();
            if (scrollPolicy.stickToBottom) {
                followTimer.restart();
                return;
            }
            const added = scrollPolicy.rowAfterReset();
            if (added < 0) return;
            rowScrollTimer.row = added;
            rowScrollTimer.restart();
        }
    }

    ChatTypingPill {
        chatWindow: root.chatWindow
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.dp(12)
        anchors.bottomMargin: Theme.dp(3)
        z: 10
    }

    ChatJumpDownButton {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: Theme.dp(14)
        anchors.bottomMargin: Theme.dp(12)
        z: 10
        shown: list.distanceToEnd > Theme.dp(160)
        newCount: scrollPolicy.newBelow
        onClicked: {
            list.scrollToEnd();
            scrollPolicy.clearNewBelow();
        }
    }

    Component {
        id: messageMenuComponent
        ChatMessageMenu {
            chatWindow: root.chatWindow
            input: root.input
            messageId: root.menuMessageId
            messageText: root.menuMessageText
            messageIsMine: root.menuMessageIsMine
            messageType: root.menuMessageType
            messageUrl: root.menuMessageUrl
            onViewerRequested: function(msgId: string): void { root.openViewer(msgId); }
            onReadTextRequested: function(msgId: string): void {
                root.openViewer(msgId);
                ImageViewerState.readingText = true;
            }
            onTranslateRequested: function(msgId: string, text: string): void { root.translate(msgId, text); }
            onSaveImageRequested: saveImageDialog.open()
            onSaveFileRequested: saveFileDialog.open()
            onDeleteForEveryoneRequested: function(msgId: string): void { root.confirmDeleteForEveryone(msgId); }
        }
    }

    Component {
        id: deleteComponent
        ChatDeleteEveryoneDialog {
            onAccepted: root.chatWindow.deleteForEveryone(root.deleteEveryoneMsgId)
        }
    }

    Component {
        id: mapMenuComponent
        ChatMapPickerMenu {
            onProviderChosen: function(provider: string): void {
                ZaloClient.openLocationInMap(provider, root.mapLat, root.mapLng, root.mapLabel, root.mapFallbackHref);
            }
        }
    }

    Component {
        id: reactionComponent
        ReactionDetailsPopup {
            chatWindow: root.chatWindow
            messageId: root.reactionMsgId
            view: root.reactionView
            tab: root.reactionTab
            areaWidth: root.width
            areaHeight: root.height
            onTabSelected: function(emoji: string): void { root.reactionTab = emoji; }
        }
    }

    Component {
        id: seenComponent
        SeenByPopup {
            uids: root.seenUids
            areaWidth: root.width
            areaHeight: root.height
        }
    }

    ZFilePicker {
        id: saveImageDialog
        title: I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        currentFile: ZaloClient.suggestedPhotoSaveUrl(root.menuMessageUrl || "")
        onAccepted: ZaloClient.savePhotoTo(root.menuMessageUrl, "" + selectedFile)
    }

    ZFilePicker {
        id: saveFileDialog
        title: I18n.t("Lưu tệp", "Save file")
        fileMode: ZFilePicker.SaveFile
        currentFile: root.menuMessageType === "file" && root.menuMessageText !== ""
                     ? ZaloClient.downloadFileUrl(root.menuMessageText)
                     : ZaloClient.suggestedMediaSaveUrl(root.menuMessageUrl || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessageUrl, "" + selectedFile)
    }
}
