pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Zalos

Rectangle {
    id: root
    objectName: "welcomeArea"
    color: ThemeManager.chatBackgroundColor
    gradient: Gradient {
        GradientStop { position: 0; color: ThemeManager.chatBackdropTopColor }
        GradientStop { position: 0.45; color: ThemeManager.chatBackgroundColor }
        GradientStop { position: 1; color: ThemeManager.chatBackdropBottomColor }
    }

    property int currentSlide: 0
    readonly property int totalSlides: 5
    readonly property bool showChevrons: width >= Theme.dp(560)
    readonly property int sideMargin: showChevrons ? Theme.dp(76) : Theme.dp(16)
    readonly property string actionText: root.slideActionText()

    function keyHint(command: string): string {
        const keys = ZaloClient.shortcuts.primaryText(command);
        return keys !== "" ? " (" + keys + ")" : "";
    }

    function slidePicture(): string {
        switch (root.currentSlide) {
        case 0: return "windows";
        case 1: return "backup";
        case 2: return "text";
        case 3: return "accounts";
        default: return "lock";
        }
    }

    function slideTitle(): string {
        switch (root.currentSlide) {
        case 0: return I18n.t("Mỗi cuộc trò chuyện một cửa sổ", "A window for each chat");
        case 1: return I18n.t("Sao lưu lên Google Drive", "Back up to Google Drive");
        case 2: return I18n.t("Chép chữ và bảng từ ảnh", "Copy text and tables from pictures");
        case 3: return I18n.t("Nhiều tài khoản cùng lúc", "Several accounts at once");
        default: return I18n.t("Khóa Nola khi rời máy", "Lock Nola when you step away");
        }
    }

    function slideText(): string {
        switch (root.currentSlide) {
        case 0: return I18n.t("Nhấp chuột phải vào một cuộc trò chuyện rồi chọn Mở trong cửa sổ riêng.",
                              "Right-click a conversation and choose Open in a separate window.");
        case 1: return I18n.t("Tin nhắn, ảnh và tệp được mã hóa trên máy bạn trước khi tải lên.",
                              "Messages, photos and files are encrypted on your computer before they go up.");
        case 2: return I18n.t("Mở ảnh rồi kéo chuột qua chữ để chép. Bảng dán thẳng vào Excel.",
                              "Open a picture and drag over its text to copy it. Tables paste straight into Excel.");
        case 3: return I18n.t("Mỗi tài khoản có cửa sổ, màu và nút riêng trên thanh tác vụ.",
                              "Each account has its own window, colour and taskbar button.");
        default: return I18n.t("Đặt mật mã một lần, sau đó khóa bằng một phím tắt%1.",
                               "Set a passcode once, then lock with one shortcut%1.")
                        .arg(root.keyHint("app.lock"));
        }
    }

    function slideActionText(): string {
        switch (root.currentSlide) {
        case 1: return I18n.t("Thiết lập sao lưu", "Set up backup");
        case 3: return Accounts.canAdd ? I18n.t("Thêm tài khoản", "Add account") : "";
        case 4: return I18n.t("Đặt mật mã", "Set a passcode");
        default: return "";
        }
    }

    function runSlideAction(): void {
        switch (root.currentSlide) {
        case 1: ZaloClient.openSettings("data"); return;
        case 3: Accounts.add(); return;
        case 4: ZaloClient.openSettings("security"); return;
        default: return;
        }
    }

    function step(delta: int): void {
        root.currentSlide = (root.currentSlide + delta + root.totalSlides) % root.totalSlides;
    }

    onCurrentSlideChanged: fade.restart()

    NumberAnimation {
        id: fade
        target: slide
        property: "opacity"
        from: 0
        to: 1
        duration: 220
        easing.type: Easing.OutQuad
    }

    component StepButton: T.AbstractButton {
        id: stepButton
        property string iconName: ""
        visible: root.showChevrons
        implicitWidth: Theme.dp(40)
        implicitHeight: Theme.dp(40)
        hoverEnabled: true
        Accessible.name: stepButton.text
        HoverHandler { cursorShape: Qt.PointingHandCursor }

        background: Rectangle {
            radius: width / 2
            color: stepButton.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
            border.color: Theme.zaloBlue
            border.width: stepButton.visualFocus ? 1 : 0
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        contentItem: Item {
            ZIcon {
                anchors.centerIn: parent
                name: stepButton.iconName
                size: 24
                color: ThemeManager.secondaryTextColor
            }
        }
        ZTip {
            shown: stepButton.hovered
            text: stepButton.text
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, mainCol.implicitHeight + Theme.dp(40))
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height

        T.ScrollBar.vertical: ZScrollBar {
            policy: T.ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: mainCol
            width: Math.max(0, Math.min(flick.width - 2 * root.sideMargin, Theme.dp(640)))
            x: Math.floor((flick.width - width) / 2)
            y: Math.floor((flick.contentHeight - implicitHeight) / 2)
            spacing: Theme.dp(20)

            ZText {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: I18n.t("Chào mừng bạn đến với Nola", "Welcome to Nola")
                font.pixelSize: Theme.fontHero
                font.weight: Font.DemiBold
            }

            ColumnLayout {
                id: slide
                objectName: "welcomeSlide"
                Layout.fillWidth: true
                spacing: Theme.dp(6)

                Image {
                    id: picture
                    objectName: "welcomePicture"
                    readonly property real fitWidth: Math.max(Theme.dp(240), (flick.height - Theme.dp(270)) * 1.8)
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Math.min(mainCol.width, picture.fitWidth)
                    Layout.preferredHeight: Layout.preferredWidth / 1.8
                    Layout.bottomMargin: Theme.dp(14)
                    source: "qrc:/Zalos/assets/welcome/" + root.slidePicture() + (ThemeManager.isDarkMode ? "-dark.webp" : "-light.webp")
                    mipmap: true
                    Accessible.ignored: true
                }

                ZText {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: root.slideTitle()
                    font.pixelSize: Theme.fontTitleLarge
                    font.weight: Font.DemiBold
                    color: Theme.linkColor
                }

                ZText {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    Layout.minimumHeight: Math.ceil(Theme.fontBody * 2.9)
                    text: root.slideText()
                    color: ThemeManager.secondaryTextColor
                }
            }

            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.dp(8)

                Repeater {
                    model: root.totalSlides
                    delegate: Rectangle {
                        id: dot
                        required property int index
                        readonly property bool current: dot.index === root.currentSlide
                        width: dot.current ? Theme.dp(22) : Theme.dp(7)
                        height: Theme.dp(7)
                        radius: height / 2
                        color: dot.current ? Theme.zaloBlue : ThemeManager.dividerColor
                        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutQuad } }

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -Theme.dp(4)
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.currentSlide = dot.index
                        }
                    }
                }
            }

            ZButton {
                objectName: "welcomeAction"
                Layout.alignment: Qt.AlignHCenter
                variant: "tonal"
                text: root.actionText
                opacity: root.actionText !== "" ? 1 : 0
                enabled: root.actionText !== ""
                onClicked: root.runSlideAction()
            }
        }
    }

    StepButton {
        anchors.left: root.left
        anchors.leftMargin: Theme.dp(18)
        anchors.verticalCenter: root.verticalCenter
        iconName: "chevron_left"
        text: I18n.t("Trước", "Previous")
        onClicked: root.step(-1)
    }

    StepButton {
        objectName: "welcomeNext"
        anchors.right: root.right
        anchors.rightMargin: Theme.dp(18)
        anchors.verticalCenter: root.verticalCenter
        iconName: "chevron_right"
        text: I18n.t("Tiếp", "Next")
        onClicked: root.step(1)
    }
}
