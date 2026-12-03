import QtQuick
import QtQuick.Controls.Basic

ProgressBar {
    id: bar
    implicitHeight: 5
    implicitWidth: 100
    padding: 0
    background: Rectangle { radius: 2; color: Theme.line }
    contentItem: Item {
        clip: true
        Rectangle {
            width: (bar.indeterminate ? .32 : bar.visualPosition) * parent.width
            x: bar.indeterminate ? phase * (parent.width - width) : 0
            property real phase: .5
            SequentialAnimation on phase {
                running: bar.visible && bar.indeterminate && !Theme.reduceMotion
                loops: Animation.Infinite
                NumberAnimation { from: 0; to: 1; duration: 660; easing.type: Easing.InOutSine }
                NumberAnimation { from: 1; to: 0; duration: 660; easing.type: Easing.InOutSine }
            }
            height: parent.height
            radius: 2
            color: Theme.secondary
        }
    }
}
