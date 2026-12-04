import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    palette: Theme.controlsPalette
    padding: 4
    overlap: 0
    margins: 6
    implicitWidth: {
        let width = 84
        for (let index = 0; index < count; ++index) {
            const entry = itemAt(index)
            if (entry && (!opened || entry.visible))
                width = Math.max(width, entry.implicitWidth)
        }
        return width + leftPadding + rightPadding
    }
    background: Rectangle {
        color: Theme.raised
        radius: Theme.controlRadius + 2
        border.color: Theme.strongLine
    }
}
