pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Zalos

ColumnLayout {
    id: history
    objectName: "searchHistory"
    property alias listFocused: historyList.activeFocus
    signal chatPicked()
    signal textPicked(string query)
    signal closeRequested()

    spacing: 0

    function focusList(): void {
        historyList.currentIndex = 0;
        historyList.forceActiveFocus();
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.dp(16)
        Layout.rightMargin: Theme.dp(16)
        Layout.preferredHeight: Theme.dp(36)

        ZText {
            Layout.fillWidth: true
            text: I18n.t("Tìm gần đây", "Recent searches")
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        ZText {
            objectName: "searchHistoryClear"
            text: I18n.t("Xóa tất cả", "Clear all")
            font.pixelSize: Theme.fontSmall
            color: Theme.linkColor
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: ZaloClient.searchHistory.clear() }
        }
    }

    ZKeyList {
        id: historyList
        objectName: "searchHistoryList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        T.ScrollBar.vertical: ZScrollBar { policy: T.ScrollBar.AsNeeded }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: false
        model: ZaloClient.searchHistory
        onActivated: function(index: int): void {
            const row = historyList.itemAtIndex(index) as HistoryRow;
            if (row) row.open();
        }
        Keys.onEscapePressed: history.closeRequested()
        delegate: HistoryRow {}
    }

    component HistoryRow: Rectangle {
        id: row
        required property int index
        required property string convId
        required property string title
        required property string avatar
        required property bool isGroup
        width: ListView.view ? ListView.view.width : 0
        height: Theme.dp(52)
        color: rowHover.hovered || (historyList.activeFocus && historyList.currentIndex === row.index)
               ? ThemeManager.hoverColor : ThemeManager.hoverClearColor

        function open(): void {
            if (row.convId === "") {
                history.textPicked(row.title);
                return;
            }
            ZaloClient.openSearchResult(row.convId, row.title, row.avatar, row.isGroup);
            history.chatPicked();
        }

        HoverHandler { id: rowHover }
        TapHandler { onTapped: row.open() }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.dp(16)
            anchors.rightMargin: Theme.dp(12)
            spacing: Theme.dp(10)

            ZAvatar {
                visible: row.convId !== ""
                size: 36
                avatarUrl: row.avatar
                name: row.title
                isGroup: row.isGroup
            }
            Rectangle {
                visible: row.convId === ""
                Layout.preferredWidth: Theme.dp(36)
                Layout.preferredHeight: Theme.dp(36)
                radius: width / 2
                color: ThemeManager.inputFillColor
                ZIcon {
                    anchors.centerIn: parent
                    name: "search"
                    size: 16
                    color: ThemeManager.secondaryTextColor
                }
            }
            ZText {
                Layout.fillWidth: true
                text: row.title
                elide: Text.ElideRight
            }
            Item {
                objectName: "searchHistoryRemove"
                Layout.preferredWidth: Theme.dp(28)
                Layout.preferredHeight: Theme.dp(28)
                opacity: rowHover.hovered ? 1 : 0
                ZIcon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 14
                    color: ThemeManager.secondaryTextColor
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ZaloClient.searchHistory.remove(row.index)
                }
            }
        }
    }
}
