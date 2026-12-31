pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Zalos

ColumnLayout {
    id: root
    objectName: "popComposer"
    required property ChatWindow chatWindow
    required property real areaHeight
    readonly property ZTextArea input: msgInput
    readonly property RichComposer composer: root.chatWindow.composer
    readonly property bool locked: root.chatWindow.lockReason !== ""
    readonly property bool hasDraft: !TextUtils.isBlank(msgInput.text) || !TextUtils.isBlank(msgInput.preeditText) || draftAttachments.count > 0
    readonly property real maxTextHeight: composerMetrics.height * 5 + Theme.dp(10)
    property bool loadingDraft: false
    property int pickerTab: 0
    property int pendingCursor: 0
    readonly property list<var> noMentions: []
    property list<var> composeMentions: []
    signal jumpRequested(string msgId)
    spacing: 0

    function addFiles(urls: var): void {
        draftAttachments.addFiles(urls);
        msgInput.forceActiveFocus();
    }
    function insertText(text: string): void {
        msgInput.insert(msgInput.cursorPosition, text);
        msgInput.forceActiveFocus();
    }
    function composedText(): string {
        const t = msgInput.text;
        const pre = msgInput.preeditText;
        if (!pre || pre === "") return t;
        const pos = Math.max(0, Math.min(msgInput.cursorPosition, t.length));
        return TextUtils.substring(t, 0, pos) + pre + TextUtils.substring(t, pos, t.length);
    }
    function composedCursor(): int {
        return msgInput.cursorPosition + (msgInput.preeditText ? msgInput.preeditText.length : 0);
    }
    function updateSuggestions(): void {
        suggest.update(root.composedText(), root.composedCursor());
    }
    function acceptSuggestion(at: int): void {
        suggest.accept(at, root.composedText(), root.composedCursor());
    }
    function placeCursor(pos: int): void {
        msgInput.cursorPosition = pos;
    }
    function applySuggestionText(text: string, cursor: int): void {
        msgInput.text = text;
        if (cursor < 0) return;
        root.pendingCursor = cursor;
        cursorTimer.restart();
    }
    function send(): void {
        root.composer.flushPreedit();
        if (root.chatWindow.isGroup) root.composeMentions = root.composer.mentionsFor(msgInput.text);
        else root.composeMentions = root.noMentions;
        const attachmentUrls = draftAttachments.rows.urls();
        if (!root.chatWindow.send(msgInput.text, root.composeMentions, attachmentUrls)) return;
        if (draftAttachments.count > 0) draftAttachments.clear();
        msgInput.text = "";
        suggest.close();
    }
    function submit(): void {
        if (suggest.count > 0) {
            root.acceptSuggestion(suggest.index);
            return;
        }
        if (suggest.mode === "gif") return;
        root.send();
    }
    function handleReturn(event: KeyEvent): void {
        event.accepted = true;
        root.composer.flushPreedit();
        if (root.composer.sendsOnKey(event.key, event.modifiers)) {
            root.submit();
            return;
        }
        msgInput.insert(msgInput.cursorPosition, "\n");
    }
    function insertEmoji(emoji: string): void {
        const pos = msgInput.cursorPosition;
        let text = emoji;
        if (root.suggestSource.isPrintableToken(emoji)) {
            const before = pos > 0 ? msgInput.getText(pos - 1, pos) : "";
            const after = msgInput.getText(pos, pos + 1);
            if (before.length > 0 && !root.suggestSource.hasWhitespace(before)) text = " " + text;
            if (after.length === 0 || !root.suggestSource.hasWhitespace(after)) text = text + " ";
        }
        msgInput.insert(pos, text);
        msgInput.forceActiveFocus();
    }
    function openPicker(tab: int): void {
        root.pickerTab = tab;
        if (pickerPopup.opened && pickerLoader.item) {
            (pickerLoader.item as EmojiPickerPopup).tab = tab;
            root.preparePicker(tab);
            return;
        }
        pickerPopup.open();
    }
    function preparePicker(tab: int): void {
        if (tab === 1) ZaloClient.stickers.load();
        else if (tab === 2 && ZaloClient.gifResults.length === 0) ZaloClient.loadGifs("");
    }
    function closePicker(): void {
        pickerPopup.close();
        msgInput.forceActiveFocus();
    }

    component PopTool: ZIconButton {
        id: tool
        property bool active: false
        width: Theme.dp(28)
        height: Theme.dp(28)
        Layout.preferredWidth: Theme.dp(28)
        Layout.preferredHeight: Theme.dp(28)
        radius: Theme.corner(4)
        color: "transparent"
        pressedScale: 0.94
        iconColor: tool.active || tool.hovered ? Theme.zaloBlue : ThemeManager.secondaryTextColor
    }
    component PickerTool: PopTool {
        id: picker
        property int tab: 0
        property bool wasOpenOnPress: false
        active: pickerPopup.opened && root.pickerTab === picker.tab
        onPressStarted: picker.wasOpenOnPress = picker.active
        onClicked: if (!picker.wasOpenOnPress) root.openPicker(picker.tab)
    }

    FontMetrics { id: composerMetrics; font.family: Theme.fontFamily; font.pixelSize: Theme.fontComposer }
    Timer { id: cursorTimer; interval: 0; onTriggered: root.placeCursor(root.pendingCursor) }
    ChatDraftAttachments { id: draftAttachments }

    readonly property ChatComposerView suggestSource: ChatComposerView {
        client: ZaloClient
        groupId: root.chatWindow.conversationId
    }
    ChatSuggestController {
        id: suggest
        source: root.suggestSource
        composer: root.composer
        chatWindow: root.chatWindow
        isGroup: root.chatWindow.isGroup
        onTextReplaced: function(text: string, cursor: int): void { root.applySuggestionText(text, cursor); }
    }

    Connections {
        target: root.composer
        function onSubmitRequested(): void { root.submit(); }
    }
    Connections {
        target: root.chatWindow
        function onAttachmentsPasted(items: var): void { draftAttachments.addRows(items); }
        function onReplyTargetChanged(): void {
            if (root.chatWindow.replyTarget.id !== undefined) msgInput.forceActiveFocus();
        }
    }
    Connections {
        target: ImageViewerState
        function onDrawingReady(filePath: string): void {
            if (ImageViewerState.host !== root.chatWindow.conversationId) return;
            draftAttachments.addFile(filePath);
        }
    }

    ChatPendingSends {
        Layout.fillWidth: true
        conversationId: root.chatWindow.conversationId
        visible: ZaloClient.chatController.delay.count > 0
        onUndoRequested: function(batchId: int): void {
            root.chatWindow.undoSend(batchId, msgInput.textDocument, draftAttachments.rows);
            msgInput.cursorPosition = msgInput.length;
            msgInput.forceActiveFocus();
        }
    }

    ChatReplyBar {
        Layout.fillWidth: true
        visible: root.chatWindow.replyTarget.id !== undefined && !root.locked
        senderName: root.chatWindow.replyTarget.senderName || ""
        previewText: root.chatWindow.replyTarget.text || ""
        onJumpRequested: root.jumpRequested(root.chatWindow.replyTarget.id || "")
        onCancelRequested: root.chatWindow.clearReply()
    }

    ChatDraftAttachmentsBar {
        Layout.fillWidth: true
        visible: draftAttachments.count > 0 && !root.locked
        rows: draftAttachments.rows
        count: draftAttachments.count
        onRemoveRequested: function(index: int): void { draftAttachments.removeAt(index); }
        onClearRequested: draftAttachments.clear()
    }

    ChatBlockedBanner {
        id: blockedBanner
        visible: root.chatWindow.blocked && !root.locked
        Layout.fillWidth: true
        Layout.preferredHeight: blockedBanner.implicitHeight
        onUnblockRequested: ZaloClient.unblockUser(root.chatWindow.conversationId)
    }

    ChatComposerLockBar {
        visible: root.locked
        Layout.fillWidth: true
        Layout.preferredHeight: 64
        reason: root.chatWindow.lockReason
        deletable: false
    }

    Rectangle {
        id: composerBox
        objectName: "popComposerBox"
        visible: !root.locked
        Layout.fillWidth: true
        Layout.preferredHeight: composerCol.implicitHeight
        color: ThemeManager.chatChromeColor

        ColumnLayout {
            id: composerCol
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: ThemeManager.borderColor
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.dp(8)
                Layout.topMargin: Theme.dp(2)
                spacing: Theme.dp(6)

                PickerTool {
                    objectName: "popEmojiButton"
                    tab: 0
                    iconName: "sticker"
                    tooltip: I18n.t("Biểu tượng cảm xúc", "Emoji")
                }
                PickerTool {
                    objectName: "popStickerButton"
                    tab: 1
                    iconName: "sticker_square"
                    tooltip: I18n.t("Gửi sticker", "Send a sticker")
                }
                PickerTool {
                    objectName: "popGifButton"
                    tab: 2
                    iconName: "gif"
                    tooltip: I18n.t("Gửi ảnh GIF", "Send a GIF")
                }
                PopTool {
                    objectName: "popImageButton"
                    iconName: "image"
                    tooltip: I18n.t("Gửi hình ảnh", "Send image")
                    onClicked: imageDialog.open()
                }
                PopTool {
                    objectName: "popFileButton"
                    iconName: "clip"
                    tooltip: I18n.t("Đính kèm tệp", "Attach a file")
                    onClicked: documentDialog.open()
                }
                Item { Layout.fillWidth: true }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.dp(14)
                Layout.rightMargin: Theme.dp(12)
                Layout.topMargin: Theme.dp(4)
                Layout.bottomMargin: Theme.dp(10)
                spacing: Theme.dp(10)

                Flickable {
                    id: flick
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(Theme.dp(30), Math.min(root.maxTextHeight, msgInput.contentHeight + Theme.dp(10)))
                    contentWidth: width
                    contentHeight: msgInput.contentHeight + Theme.dp(10)
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }

                    ZTextArea {
                        id: msgInput
                        objectName: "popMsgInput"
                        width: flick.width
                        height: Math.max(flick.height, msgInput.contentHeight + Theme.dp(10))
                        padding: 0
                        topPadding: Theme.dp(5)
                        background: null
                        wrapMode: TextEdit.Wrap
                        color: ThemeManager.textColor
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontComposer
                        persistentSelection: true
                        placeholderText: I18n.t("Nhập tin nhắn", "Type a message")
                        placeholderTextColor: ThemeManager.placeholderColor

                        ZEditMenu {
                            id: editMenu
                            target: msgInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: function(point: QEventPoint): void { editMenu.openAt(point.position); }
                        }

                        Component.onCompleted: {
                            root.composer.attach(msgInput.textDocument, msgInput);
                            root.loadingDraft = true;
                            msgInput.text = root.chatWindow.draftText;
                            msgInput.cursorPosition = msgInput.length;
                            root.chatWindow.restoreMentions();
                            root.loadingDraft = false;
                            msgInput.forceActiveFocus();
                        }
                        onCursorRectangleChanged: {
                            const r = msgInput.cursorRectangle;
                            if (r.y < flick.contentY) flick.contentY = r.y;
                            else if (r.y + r.height > flick.contentY + flick.height) flick.contentY = r.y + r.height - flick.height;
                        }
                        onSelectionStartChanged: root.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
                        onSelectionEndChanged: root.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
                        onCursorPositionChanged: {
                            root.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd);
                            if (suggest.mode !== "") root.updateSuggestions();
                        }
                        onTextChanged: {
                            root.updateSuggestions();
                            if (root.loadingDraft) return;
                            root.chatWindow.draftText = msgInput.text;
                            if (msgInput.activeFocus && msgInput.text !== "") root.chatWindow.notifyTyping();
                        }
                        onPreeditTextChanged: {
                            root.updateSuggestions();
                            if (!root.loadingDraft && msgInput.activeFocus && msgInput.preeditText !== "") root.chatWindow.notifyTyping();
                        }
                        Keys.onPressed: function(event: KeyEvent): void {
                            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_V) {
                                if (root.chatWindow.pasteClipboard()) event.accepted = true;
                            } else if (event.key === Qt.Key_Escape && draftAttachments.count > 0) {
                                draftAttachments.removeAt(draftAttachments.count - 1);
                                event.accepted = true;
                            }
                        }
                        Keys.onUpPressed: function(event: KeyEvent): void {
                            if (suggest.count === 0) { event.accepted = false; return; }
                            suggest.index = (suggest.index + suggest.count - 1) % suggest.count;
                        }
                        Keys.onDownPressed: function(event: KeyEvent): void {
                            if (suggest.count === 0) { event.accepted = false; return; }
                            suggest.index = (suggest.index + 1) % suggest.count;
                        }
                        Keys.onTabPressed: function(event: KeyEvent): void {
                            if (suggest.count === 0) { event.accepted = false; return; }
                            root.acceptSuggestion(suggest.index);
                        }
                        Keys.onReturnPressed: function(event: KeyEvent): void { root.handleReturn(event); }
                        Keys.onEnterPressed: function(event: KeyEvent): void { root.handleReturn(event); }
                        Keys.onEscapePressed: function(event: KeyEvent): void {
                            if (suggest.count > 0) suggest.close();
                            else if (root.chatWindow.replyTarget.id !== undefined) root.chatWindow.clearReply();
                            else event.accepted = false;
                        }
                    }
                }

                ComposerSendButtons {
                    Layout.alignment: Qt.AlignBottom
                    chatWindow: root.chatWindow
                    hasDraft: root.hasDraft
                    onSendRequested: root.send()
                }
            }
        }

        ChatGifSuggestPopup {
            count: suggest.count
            mode: suggest.mode
            items: suggest.items
            index: suggest.index
            composerFocused: msgInput.activeFocus
            composerY: root.y + composerBox.y
            hostWidth: composerBox.width
            areaHeight: root.areaHeight
            onChosen: function(index: int): void { root.acceptSuggestion(index); }
        }

        ChatSuggestPopup {
            count: suggest.count
            mode: suggest.mode
            items: suggest.items
            index: suggest.index
            composerFocused: msgInput.activeFocus
            composerY: root.y + composerBox.y
            areaHeight: root.areaHeight
            onChosen: function(index: int): void { root.acceptSuggestion(index); }
        }

        ZPopup {
            id: pickerPopup
            x: Theme.menuGap
            y: -height - Theme.menuGap
            width: Math.min(Theme.dp(380), composerBox.width - Theme.menuGap * 2)
            height: Math.max(Theme.dp(200), Math.min(Theme.dp(380), root.areaHeight - composerBox.height - Theme.dp(72)))
            padding: 0
            closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
            background: Item {}
            contentItem: Loader {
                id: pickerLoader
                active: pickerPopup.visible
                source: active ? Qt.resolvedUrl("EmojiPickerPopup.qml") : ""
                onLoaded: {
                    (item as EmojiPickerPopup).tab = root.pickerTab;
                    root.preparePicker(root.pickerTab);
                }
            }
        }
    }

    Connections {
        target: pickerLoader.item
        ignoreUnknownSignals: true
        function onEmojiSelected(emoji: string): void { root.insertEmoji(emoji); }
        function onStickerSelected(sticker: var): void {
            root.chatWindow.sendSticker(sticker);
            root.closePicker();
        }
        function onGifSelected(url: string): void {
            root.chatWindow.sendGif(url);
            root.closePicker();
        }
    }

    ZFilePicker {
        id: imageDialog
        title: I18n.t("Chọn hình ảnh để gửi", "Select photo to send")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp)", "Images (*.png *.jpg *.jpeg *.gif *.webp)"), I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: draftAttachments.addFiles(selectedFiles)
    }

    ZFilePicker {
        id: documentDialog
        title: I18n.t("Chọn tệp tin đính kèm", "Select document to attach")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: [I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
        onAccepted: draftAttachments.addFiles(selectedFiles)
    }
}
