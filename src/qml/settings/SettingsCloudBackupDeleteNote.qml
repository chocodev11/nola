pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zalos

ZText {
    objectName: "cloudDeleteNote"
    Layout.fillWidth: true
    visible: CloudBackup.lastSuccessTime > 0
    wrapMode: Text.Wrap
    text: I18n.t("Nếu trò chuyện đã có trong bản sao lưu, Tin Nhạn sẽ hỏi bạn có xóa cả trong đó hay không.",
                 "If it is already in your backup, Tin Nhạn will ask whether to remove it there too.")
}
