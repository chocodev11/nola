import QtQuick
import QtQuick.Layouts
import Zalos

Image {
    id: wordmark
    property real size: 46
    source: ThemeManager.isDarkMode ? "qrc:/Zalos/assets/brand/wordmark-dark.svg" : "qrc:/Zalos/assets/brand/wordmark.svg"
    sourceSize.width: Math.ceil(wordmark.size * 3.125 * Screen.devicePixelRatio)
    sourceSize.height: Math.ceil(wordmark.size * Screen.devicePixelRatio)
    Layout.preferredWidth: wordmark.size * 3.125
    Layout.preferredHeight: wordmark.size
    Accessible.role: Accessible.StaticText
    Accessible.name: "Ríu Rít"
}
