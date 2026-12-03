import QtQuick
import QtQuick.Controls.Basic

TextArea {
    id: field
    color: enabled ? Theme.text : Theme.disabled
    placeholderTextColor: Theme.muted
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.pixelSize: 13
    selectByMouse: true
    TextActions { target: field }
    wrapMode: TextEdit.Wrap
    padding: 9
    hoverEnabled: true
    background: Rectangle {
        radius: Theme.controlRadius
        color: Theme.inset
        border.color: field.activeFocus ? Theme.focus : field.hovered ? Theme.strongLine : Theme.line
    }
}
