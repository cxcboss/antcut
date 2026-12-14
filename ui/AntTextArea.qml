import QtQuick
import QtQuick.Controls.Basic

TextArea {
    id: field
    property var popupOwner: null
    color: enabled ? Theme.text : Theme.disabled
    placeholderTextColor: Theme.muted
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.pixelSize: 13
    font.features: Theme.numericFontFeatures
    selectByMouse: true
    TextActions { target: field; popupOwner: field.popupOwner }
    wrapMode: TextEdit.Wrap
    padding: 9
    hoverEnabled: enabled
    background: Rectangle {
        radius: Theme.controlRadius
        color: Theme.inset
        border.color: field.activeFocus ? Theme.focus : field.hovered ? Theme.strongLine : Theme.line
    }
}
