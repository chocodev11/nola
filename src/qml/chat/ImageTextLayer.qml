pragma ComponentBehavior: Bound
import QtQuick
import Zalos

Item {
    id: root
    objectName: "imageTextLayer"

    required property PictureText reader
    required property Item picture
    required property real paintedWidth
    required property real paintedHeight
    required property bool ready
    required property bool zoomed
    required property bool panning
    required property bool mode
    required property bool silent
    required property string url
    signal tableRequested()

    property bool copied: false
    property rect target

    readonly property string wanted: root.ready ? root.url : ""
    readonly property bool current: root.ready && root.reader.source === root.url
    readonly property bool hasText: root.current && root.reader.wordCount > 0
    readonly property bool hasSelection: root.hasText && root.reader.selectedText !== ""
    readonly property bool pillWanted: root.hasSelection && !selectArea.pressed && !root.panning
    readonly property string status: {
        if (!root.current || root.reader.busy) return I18n.t("Đang đọc chữ…", "Reading the text…");
        if (root.reader.error !== "") return root.errorText(root.reader.error);
        if (root.reader.wordCount === 0) return I18n.t("Không thấy chữ trong ảnh này", "No text in this picture");
        return root.reader.selectedText === "" ? I18n.t("Kéo để chọn chữ", "Drag to select text") : "";
    }

    function errorText(code: string): string {
        if (code === "no_runtime" || code === "no_model")
            return I18n.t("Thiếu phần đọc chữ. Hãy cài lại ứng dụng.", "The text reader is missing. Reinstall the app.");
        if (code === "bad_picture")
            return I18n.t("Chưa mở được ảnh này. Hãy lưu ảnh về máy rồi thử lại.", "Couldn't open this picture. Save it to your computer and try again.");
        return I18n.t("Không đọc được chữ. Hãy thử lại.", "Couldn't read the text. Try again.");
    }
    function start(): void {
        silentTimer.stop();
        if (root.wanted === "") return;
        if (root.mode) root.reader.read(root.wanted);
        else if (root.silent) silentTimer.restart();
    }
    function isOverWord(from: Item, x: real, y: real): bool {
        const p = surface.mapFromItem(from, x, y);
        return root.current && selectArea.wordUnder(p.x, p.y) >= 0;
    }
    function selectAll(): void {
        root.reader.select(0, root.reader.wordCount - 1);
    }
    function copy(everything: bool): void {
        if (!root.hasText) return;
        const chosen = everything ? "" : root.reader.selectedText;
        ZaloClient.copyText(chosen !== "" ? chosen : root.reader.textFor(0, root.reader.wordCount - 1));
        if (pill.visible) {
            root.copied = true;
            copiedTimer.restart();
        } else {
            ZaloClient.showNotice(I18n.t("Đã sao chép chữ", "Text copied"));
        }
    }
    function placePill(): void {
        const bounds = root.reader.selectionBounds;
        const ratio = surface.ratio;
        root.target = surface.mapToItem(root, bounds.x * ratio, bounds.y * ratio, bounds.width * ratio, bounds.height * ratio);
    }

    onWantedChanged: root.start()
    onModeChanged: root.start()
    onSilentChanged: root.start()
    onPaintedWidthChanged: settleTimer.restart()
    onWidthChanged: settleTimer.restart()
    onHeightChanged: settleTimer.restart()
    Component.onCompleted: {
        root.start();
        root.placePill();
    }

    Timer {
        id: silentTimer
        interval: 700
        onTriggered: root.reader.read(root.wanted)
    }
    Timer {
        id: settleTimer
        interval: 150
        onTriggered: root.placePill()
    }
    Timer {
        id: copiedTimer
        interval: 1200
        onTriggered: root.copied = false
    }
    Connections {
        target: root.reader
        function onSelectionChanged(): void {
            root.copied = false;
            root.placePill();
        }
    }
    Connections {
        target: root.picture
        function onXChanged(): void { settleTimer.restart(); }
        function onYChanged(): void { settleTimer.restart(); }
        function onScaleChanged(): void { settleTimer.restart(); }
        function onRotationChanged(): void { settleTimer.restart(); }
    }

    component PillButton: ZButton {
        id: action
        variant: "accent"
        focusPolicy: Qt.NoFocus
        background: Rectangle {
            radius: height / 2
            color: action.pressed ? "#40FFFFFF" : action.hovered ? "#26FFFFFF" : ThemeManager.hoverClearColor
        }
    }
    component PillDivider: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 1
        height: Theme.dp(18)
        color: "#33FFFFFF"
    }

    Item {
        id: surface
        objectName: "imageTextSurface"
        parent: root.picture
        anchors.centerIn: parent
        width: root.paintedWidth
        height: root.paintedHeight
        z: 3
        visible: root.current
        readonly property real ratio: root.reader.pictureSize.width > 0 ? surface.width / root.reader.pictureSize.width : 0

        MouseArea {
            id: selectArea
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            hoverEnabled: true
            preventStealing: true
            property int anchorWord: -1
            property int pickedWord: -1
            property double pickedAt: 0
            readonly property bool overWord: selectArea.containsMouse && selectArea.wordUnder(selectArea.mouseX, selectArea.mouseY) >= 0
            property real pressX: 0
            property real pressY: 0
            cursorShape: root.panning ? Qt.ClosedHandCursor
                         : selectArea.overWord || (selectArea.pressed && selectArea.anchorWord >= 0)
                         ? Qt.IBeamCursor : root.zoomed ? Qt.OpenHandCursor : Qt.ArrowCursor

            function wordUnder(x: real, y: real): int {
                return surface.ratio > 0 ? root.reader.wordAt(x / surface.ratio, y / surface.ratio) : -1;
            }
            function wordNear(x: real, y: real): int {
                return root.reader.nearestWord(x / surface.ratio, y / surface.ratio);
            }

            onPressed: function(mouse: MouseEvent): void {
                selectArea.pressX = mouse.x;
                selectArea.pressY = mouse.y;
                if ((mouse.modifiers & Qt.ShiftModifier) && root.hasSelection) {
                    selectArea.anchorWord = root.reader.selectionStart;
                    root.reader.select(selectArea.anchorWord, selectArea.wordNear(mouse.x, mouse.y));
                    return;
                }
                selectArea.anchorWord = selectArea.wordUnder(mouse.x, mouse.y);
                if (selectArea.anchorWord < 0) {
                    mouse.accepted = false;
                    return;
                }
                if (selectArea.anchorWord === selectArea.pickedWord
                        && TextUtils.nowMs() - selectArea.pickedAt < Application.styleHints.mouseDoubleClickInterval)
                    root.reader.selectLine(selectArea.anchorWord);
                else
                    root.reader.select(-1, -1);
            }
            onPositionChanged: function(mouse: MouseEvent): void {
                if (!selectArea.pressed) return;
                if (Math.abs(mouse.x - selectArea.pressX) + Math.abs(mouse.y - selectArea.pressY) < 4) return;
                root.reader.select(selectArea.anchorWord, selectArea.wordNear(mouse.x, mouse.y));
            }
            onDoubleClicked: function(mouse: MouseEvent): void {
                if (mouse.modifiers & Qt.ShiftModifier) return;
                root.reader.select(selectArea.anchorWord, selectArea.anchorWord);
                selectArea.pickedWord = selectArea.anchorWord;
                selectArea.pickedAt = TextUtils.nowMs();
            }
        }

        Item {
            anchors.fill: parent
            visible: root.mode && root.hasText

            Repeater {
                model: root.reader.lineBoxes
                Rectangle {
                    required property pictureBox modelData
                    objectName: "imageTextHighlight"
                    x: (modelData.x - modelData.width / 2) * surface.ratio - Theme.dp(2)
                    y: (modelData.y - modelData.height / 2) * surface.ratio - Theme.dp(2)
                    width: modelData.width * surface.ratio + Theme.dp(4)
                    height: modelData.height * surface.ratio + Theme.dp(4)
                    rotation: modelData.angle
                    radius: Theme.dp(5)
                    color: "transparent"
                    border.color: ThemeManager.accentColor
                    border.width: 1
                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.dp(5)
                        color: ThemeManager.accentColor
                        opacity: 0.14
                    }
                }
            }
        }

        Repeater {
            model: root.reader.selection
            Rectangle {
                required property pictureBox modelData
                x: (modelData.x - modelData.width / 2) * surface.ratio
                y: (modelData.y - modelData.height / 2) * surface.ratio
                width: modelData.width * surface.ratio
                height: modelData.height * surface.ratio
                rotation: modelData.angle
                radius: Theme.dp(3)
                color: ThemeManager.accentColor
                opacity: 0.35
            }
        }
    }

    Rectangle {
        id: statusBar
        objectName: "imageTextBar"
        visible: root.mode
        anchors.bottom: parent.top
        anchors.bottomMargin: Theme.dp(8)
        anchors.horizontalCenter: parent.horizontalCenter
        width: bar.implicitWidth + Theme.dp(28)
        height: Theme.dp(46)
        radius: height / 2
        color: "#D9000000"
        MouseArea { anchors.fill: parent }

        Row {
            id: bar
            anchors.centerIn: parent
            spacing: Theme.dp(8)

            ZBusyIndicator {
                anchors.verticalCenter: bar.verticalCenter
                visible: !root.current || root.reader.busy
                running: visible && UiWindow.showing
            }
            ZText {
                objectName: "imageTextStatus"
                anchors.verticalCenter: bar.verticalCenter
                visible: root.status !== ""
                text: root.status
                color: "#FFFFFF"
            }
            ZButton {
                anchors.verticalCenter: bar.verticalCenter
                visible: root.current && root.reader.error !== ""
                focusPolicy: Qt.NoFocus
                text: I18n.t("Thử lại", "Retry")
                onClicked: root.reader.read(root.url)
            }
            ZButton {
                objectName: "imageTextCopyAll"
                anchors.verticalCenter: bar.verticalCenter
                visible: root.hasText
                focusPolicy: Qt.NoFocus
                text: I18n.t("Chép tất cả", "Copy all")
                onClicked: root.copy(true)
            }
            ZButton {
                objectName: "imageTextCopyTable"
                anchors.verticalCenter: bar.verticalCenter
                visible: root.current && root.reader.tableCount > 0
                focusPolicy: Qt.NoFocus
                text: I18n.t("Chép bảng", "Copy table")
                onClicked: root.tableRequested()
            }
        }
    }

    Rectangle {
        id: pill
        objectName: "imageTextPill"
        readonly property real gap: Theme.dp(8)
        readonly property real above: root.target.y - pill.height - pill.gap
        visible: root.pillWanted && !settleTimer.running
        width: pillRow.implicitWidth + Theme.dp(10)
        height: Theme.dp(42)
        x: Math.max(pill.gap, Math.min(root.width - pill.width - pill.gap, root.target.x + (root.target.width - pill.width) / 2))
        y: Math.max(pill.gap, Math.min(root.height - pill.height - pill.gap,
                                       pill.above >= pill.gap ? pill.above : root.target.y + root.target.height + pill.gap))
        radius: height / 2
        color: "#F0141414"
        border.color: "#33FFFFFF"
        border.width: 1
        MouseArea { anchors.fill: parent }

        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: Theme.dp(2)

            PillButton {
                objectName: "imageTextCopy"
                width: Theme.dp(100)
                iconName: root.copied ? "check" : ""
                text: root.copied ? I18n.t("Đã chép", "Copied") : I18n.t("Chép", "Copy")
                onClicked: root.copy(false)
            }
            PillDivider {}
            PillButton {
                objectName: "imageTextPillCopyAll"
                text: I18n.t("Chép tất cả", "Copy all")
                onClicked: root.copy(true)
            }
            PillDivider { visible: root.reader.tableCount > 0 }
            PillButton {
                objectName: "imageTextPillCopyTable"
                visible: root.reader.tableCount > 0
                text: I18n.t("Chép bảng", "Copy table")
                onClicked: root.tableRequested()
            }
        }
    }
}
