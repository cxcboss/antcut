import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    palette: Theme.controlsPalette
    padding: 4
    overlap: 0
    margins: 6
    implicitWidth: Math.max(150, contentWidth + leftPadding + rightPadding)
    background: Rectangle {
        color: Theme.raised
        radius: Theme.controlRadius + 2
        border.color: Theme.strongLine
    }
}
