import QtQuick
import QtQuick.Controls.impl

// Qt Quick Controls' icon image tints the source alpha without a live shader layer per icon.
IconImage {
    color: Theme.secondary
    fillMode: Image.PreserveAspectFit
}
