pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

ZConfirmDialog {
    objectName: "deleteEveryoneDialog"
    danger: true
    title: I18n.t("Xóa tin nhắn với mọi người?", "Delete for everyone?")
    okText: I18n.t("Xóa", "Delete")
    ZText {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: I18n.t("Tin nhắn sẽ bị xóa khỏi nhóm với tất cả thành viên.", "The message is removed from the group for every member.")
    }
}
