pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

Rectangle {
    id: card
    objectName: "cloudBackupCard"
    readonly property int backupState: CloudBackup.state
    readonly property bool configured: CloudBackup.bucket !== ""
    readonly property bool running: card.backupState === CloudBackup.BackingUp || card.backupState === CloudBackup.Restoring
    readonly property bool working: card.running || card.backupState === CloudBackup.Working
    readonly property bool failing: CloudBackup.lastError !== "" && card.backupState === CloudBackup.Ready
    readonly property bool asking: CloudBackup.waitingDeletedChats > 0 && SettingsCloudBackupUi.unlocked
    readonly property bool healthy: card.backupState === CloudBackup.Ready && !card.failing && !card.asking
                                    && CloudBackup.lastSuccessTime > 0
    readonly property string primaryAction: {
        switch (card.backupState) {
        case CloudBackup.NotConfigured: return I18n.t("Thiết lập sao lưu…", "Set up backup…");
        case CloudBackup.NeedsCredentials: return I18n.t("Nhập lại khóa…", "Enter the key again…");
        case CloudBackup.NeedsPassphrase: return I18n.t("Tạo cụm mật khẩu…", "Create a passphrase…");
        case CloudBackup.Locked: return I18n.t("Mở khóa…", "Unlock…");
        case CloudBackup.NeedsConfirmation: return I18n.t("Xem và quyết định…", "Review and decide…");
        case CloudBackup.Ready:
            return card.asking ? I18n.t("Trả lời…", "Answer…") : I18n.t("Sao lưu ngay", "Back up now");
        case CloudBackup.BackingUp:
        case CloudBackup.Restoring: return I18n.t("Hủy", "Cancel");
        }
        return "";
    }

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + Theme.dp(28)
    radius: Theme.radiusMedium
    color: ThemeManager.cardBackgroundColor

    function headline(): string {
        switch (card.backupState) {
        case CloudBackup.Detached: return I18n.t("Sao lưu chưa hoạt động", "Backup is not running");
        case CloudBackup.Unsupported: return I18n.t("Máy này chưa sao lưu được", "This computer cannot back up");
        case CloudBackup.NotConfigured: return I18n.t("Sao lưu đang tắt", "Backup is off");
        case CloudBackup.DatabaseUnavailable: return I18n.t("Chưa sao lưu được", "Cannot back up right now");
        case CloudBackup.NeedsPassphrase: return I18n.t("Chưa bật xong sao lưu", "Backup setup is not finished");
        case CloudBackup.NeedsCredentials:
        case CloudBackup.Locked:
        case CloudBackup.Offline: return I18n.t("Sao lưu đang tạm dừng", "Backup is paused");
        case CloudBackup.WaitingForChats: return I18n.t("Đang chờ, chưa sao lưu", "Waiting, not backing up yet");
        case CloudBackup.NeedsConfirmation: return I18n.t("Sao lưu đã dừng, cần bạn xem", "Backup stopped and needs you");
        case CloudBackup.Working: return I18n.t("Đang xử lý…", "Working…");
        case CloudBackup.BackingUp: return I18n.t("Đang sao lưu…", "Backing up…");
        case CloudBackup.Restoring: return I18n.t("Đang khôi phục…", "Restoring…");
        }
        if (card.failing) return I18n.t("Sao lưu đang gặp lỗi", "Backup is failing");
        if (card.asking) return I18n.t("Sao lưu chờ bạn trả lời", "Backup is waiting for your answer");
        if (CloudBackup.lastSuccessTime <= 0) return I18n.t("Chưa có bản sao lưu nào từ máy này", "Nothing backed up from this computer yet");
        return I18n.t("Sao lưu đang bật", "Backup is on");
    }

    function detail(): string {
        switch (card.backupState) {
        case CloudBackup.Detached: return I18n.t("Đăng nhập Zalo để dùng sao lưu.", "Sign in to Zalo to use backup.");
        case CloudBackup.Unsupported:
            return I18n.t("Phần mềm mạng của máy quá cũ. Hãy cập nhật hệ điều hành rồi mở lại Tin Nhạn.",
                          "This computer's network software is too old. Update the system, then reopen Tin Nhạn.");
        case CloudBackup.NotConfigured:
            return I18n.t("Tin nhắn chưa được sao lưu. Bạn cần một kho lưu trữ loại S3 của riêng mình.",
                          "Your messages are not backed up. You need your own S3-type storage.");
        case CloudBackup.DatabaseUnavailable:
            return I18n.t("Không mở được tin nhắn trên máy trong lần chạy này. Hãy thoát hẳn Tin Nhạn rồi mở lại.",
                          "The messages on this computer could not be opened this time. Quit Tin Nhạn completely and reopen it.");
        case CloudBackup.NeedsCredentials:
            return CloudBackup.keyringAvailable
                ? I18n.t("Không đọc được khóa bí mật của kho đã lưu trên máy. Hãy nhập lại để sao lưu tiếp.",
                         "The saved secret key of your storage could not be read. Enter it again to continue.")
                : I18n.t("Máy này không có nơi cất mật khẩu an toàn, nên mỗi lần mở Tin Nhạn bạn cần nhập lại.",
                         "This computer has no safe place for passwords, so you need to enter them each time Tin Nhạn starts.");
        case CloudBackup.NeedsPassphrase:
            return I18n.t("Đã kết nối được kho. Chưa có gì được sao lưu cho tới khi bạn tạo cụm mật khẩu.",
                          "The storage is connected. Nothing is backed up until you create a passphrase.");
        case CloudBackup.Locked:
            return I18n.t("Nhập cụm mật khẩu hoặc khóa khôi phục để sao lưu tiếp.",
                          "Enter your passphrase or recovery key to continue backing up.");
        case CloudBackup.WaitingForChats:
            return I18n.t("Đang chờ Zalo gửi danh sách trò chuyện ẩn, để không đưa nhầm chúng lên kho. Nếu chờ lâu, hãy thoát hẳn Tin Nhạn rồi mở lại.",
                          "Waiting for Zalo to send the list of hidden chats, so none is uploaded by mistake. If this takes long, quit Tin Nhạn and reopen it.");
        case CloudBackup.Offline:
            return I18n.t("Chưa kết nối được với Zalo. Sao lưu sẽ tự tiếp tục khi có kết nối.",
                          "Not connected to Zalo. Backup continues by itself once connected.");
        case CloudBackup.NeedsConfirmation:
            return I18n.t("Số tin trên máy giảm nhiều bất thường, nên bản sao lưu chưa bị ghi đè.",
                          "Far fewer messages are on this computer than before, so the backup was not overwritten.");
        case CloudBackup.Working: return I18n.t("Vui lòng đợi một chút.", "Please wait a moment.");
        case CloudBackup.BackingUp:
        case CloudBackup.Restoring:
            return I18n.t("Bạn có thể đóng cửa sổ này, việc đang làm vẫn tiếp tục.", "You can close this window, it keeps going.");
        }
        if (card.failing) return I18n.t("Tin mới có thể chưa có trong bản sao lưu. Tin Nhạn sẽ tự thử lại.",
                                        "New messages may be missing from the backup. Tin Nhạn will try again.");
        if (card.asking)
            return I18n.t("Bạn đã xóa %1 trò chuyện có trong bản sao lưu. Một phần tin mới chưa được sao lưu cho tới khi bạn trả lời.",
                          "You deleted %1 chats that are in the backup. Some new messages are not backed up until you answer.")
                .arg(CloudBackup.waitingDeletedChats);
        if (CloudBackup.lastSuccessTime <= 0)
            return I18n.t("Lần đầu sẽ tự chạy sau vài phút. Bạn cũng có thể sao lưu ngay.",
                          "The first run starts by itself in a few minutes. You can also start it now.");
        return I18n.t("Tin mới được tự sao lưu sau vài phút khi Tin Nhạn đang chạy.",
                      "New messages are backed up after a few minutes while Tin Nhạn is running.");
    }

    function runPrimary(): void {
        switch (card.backupState) {
        case CloudBackup.NotConfigured: SettingsCloudBackupUi.setupRequested("store"); break;
        case CloudBackup.NeedsCredentials: SettingsCloudBackupUi.setupRequested("secret"); break;
        case CloudBackup.NeedsPassphrase: SettingsCloudBackupUi.setupRequested("create"); break;
        case CloudBackup.Locked: SettingsCloudBackupUi.setupRequested("unlock"); break;
        case CloudBackup.NeedsConfirmation: SettingsCloudBackupUi.lossRequested(); break;
        case CloudBackup.Ready:
            if (card.asking) SettingsCloudBackupUi.deletedChatsRequested();
            else CloudBackup.backUpNow();
            break;
        case CloudBackup.BackingUp:
        case CloudBackup.Restoring: CloudBackup.cancel(); break;
        }
    }

    ColumnLayout {
        id: column
        anchors.left: card.left
        anchors.right: card.right
        anchors.verticalCenter: card.verticalCenter
        anchors.leftMargin: Theme.dp(16)
        anchors.rightMargin: Theme.dp(12)
        spacing: Theme.dp(10)

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.dp(12)

            Rectangle {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: Theme.dp(36)
                Layout.preferredHeight: Theme.dp(36)
                radius: width / 2
                color: card.healthy ? Theme.onlineGreen
                     : (card.failing || card.backupState === CloudBackup.NeedsConfirmation ? Theme.badgeRed
                        : (card.working ? Theme.zaloBlue
                           : (card.backupState === CloudBackup.NotConfigured || card.backupState === CloudBackup.Detached
                              ? ThemeManager.secondaryTextColor : Theme.warningColor)))

                ZIcon {
                    anchors.centerIn: parent
                    name: card.healthy ? "check" : (card.working ? "refresh"
                        : (card.backupState === CloudBackup.NotConfigured || card.backupState === CloudBackup.Detached ? "cloud" : "priority_high"))
                    size: 20
                    color: Theme.textOnColor
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.dp(2)
                ZText {
                    objectName: "cloudHeadline"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    text: card.headline()
                }
                ZText {
                    objectName: "cloudDetail"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontSmall
                    color: ThemeManager.secondaryTextColor
                    textFormat: Text.PlainText
                    text: card.detail()
                }
            }
        }

        ZProgressBar {
            objectName: "cloudProgress"
            visible: card.running
            Layout.fillWidth: true
            value: CloudBackup.progress
        }

        SettingsCloudBackupNotice {
            objectName: "cloudError"
            visible: CloudBackup.lastError !== "" && card.configured && !card.working
            iconName: "priority_high"
            tone: Theme.badgeRed
            text: CloudBackup.lastError
        }

        ZText {
            objectName: "cloudLastSuccess"
            Layout.fillWidth: true
            visible: card.configured
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontSmall
            textFormat: Text.PlainText
            text: CloudBackup.lastSuccessTime > 0
                ? I18n.t("Sao lưu thành công lần cuối: %1 · %2 tin nhắn", "Last successful backup: %1 · %2 messages")
                      .arg(SettingsCloudBackupUi.timeText(CloudBackup.lastSuccessTime)).arg(CloudBackup.messageCount)
                : I18n.t("Sao lưu thành công lần cuối: chưa có", "Last successful backup: never")
        }

        ZText {
            objectName: "cloudPending"
            Layout.fillWidth: true
            visible: card.configured && !card.working && CloudBackup.pendingChanges
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontSmall
            text: I18n.t("Có thay đổi mới chưa được sao lưu.", "There are new changes that are not backed up yet.")
        }

        SettingsCloudBackupNotice {
            objectName: "cloudDamaged"
            visible: CloudBackup.damagedCount > 0 && card.configured
            text: I18n.t("%1 phần của bản sao lưu bị hỏng và không đọc được.", "%1 parts of the backup are damaged and unreadable.")
                .arg(CloudBackup.damagedCount)
        }

        SettingsCloudBackupNotice {
            objectName: "cloudSkippedMedia"
            visible: CloudBackup.skippedMediaCount > 0 && card.configured
            text: I18n.t("%1 tệp lớn hơn 1 GB không được sao lưu.", "%1 files larger than 1 GB are not backed up.")
                .arg(CloudBackup.skippedMediaCount)
        }

        SettingsCloudBackupNotice {
            objectName: "cloudVersioning"
            visible: CloudBackup.versioningEnabled && card.configured
            text: I18n.t("Kho đang giữ phiên bản cũ của tệp (Versioning), nên tin đã thu hồi hoặc xóa vẫn còn trên đó. Hãy tắt trong trang quản lý kho.",
                         "The storage keeps old file versions (Versioning), so recalled or deleted messages stay there. Turn it off in your storage console.")
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.dp(8)

            ZButton {
                objectName: "cloudPrimaryButton"
                visible: card.primaryAction !== ""
                variant: card.running ? "secondary" : "accent"
                text: card.primaryAction
                onClicked: card.runPrimary()
            }
            ZButton {
                objectName: "cloudRestoreButton"
                visible: SettingsCloudBackupUi.restorable
                variant: "secondary"
                text: I18n.t("Khôi phục…", "Restore…")
                onClicked: SettingsCloudBackupUi.restoreRequested()
            }
            ZButton {
                objectName: "cloudPassphraseButton"
                visible: SettingsCloudBackupUi.unlocked
                variant: "secondary"
                text: I18n.t("Đổi cụm mật khẩu…", "Change passphrase…")
                onClicked: SettingsCloudBackupUi.passphraseChangeRequested()
            }
            ZButton {
                objectName: "cloudStoreButton"
                visible: card.configured && !card.working && card.backupState !== CloudBackup.NeedsCredentials
                         && card.backupState !== CloudBackup.Unsupported
                variant: "secondary"
                text: I18n.t("Sửa thông tin kho…", "Edit storage…")
                onClicked: SettingsCloudBackupUi.setupRequested("store")
            }
            ZButton {
                objectName: "cloudDisconnectButton"
                visible: card.configured && !card.working
                variant: "secondary"
                text: I18n.t("Tắt sao lưu…", "Turn backup off…")
                onClicked: SettingsCloudBackupUi.disconnectRequested()
            }
            ZButton {
                objectName: "cloudDeleteButton"
                visible: SettingsCloudBackupUi.unlocked
                variant: "danger"
                text: I18n.t("Xóa dữ liệu trên kho…", "Delete data in storage…")
                onClicked: SettingsCloudBackupUi.deleteRequested()
            }
        }
    }
}
