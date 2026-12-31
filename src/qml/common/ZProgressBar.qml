import QtQuick
import QtQuick.Templates as T
import Zalos

T.ProgressBar {
    id: control
    implicitWidth: Theme.dp(200)
    implicitHeight: Theme.dp(6)

    background: Rectangle {
        radius: height / 2
        color: ThemeManager.controlBorderColor
    }

    contentItem: Item {
        id: fillArea
        clip: control.indeterminate
        Rectangle {
            property real slide: 0
            x: control.indeterminate ? (slide * 1.3 - 0.3) * fillArea.width : 0
            width: (control.indeterminate ? 0.3 : control.visualPosition) * fillArea.width
            height: fillArea.height
            radius: height / 2
            color: ThemeManager.accentColor
            NumberAnimation on slide {
                from: 0
                to: 1
                duration: 1400
                loops: Animation.Infinite
                running: control.indeterminate && control.visible && UiWindow.showing
            }
        }
    }
}
