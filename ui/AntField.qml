import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    property string glyph: ""
    font.pixelSize: 12
    font.features: Theme.numericFontFeatures
    hoverEnabled: enabled
    selectByMouse: true
    TextActions { target: field }
    leftPadding: glyph ? 30 : 10
    rightPadding: 9
    color: Theme.text
    placeholderTextColor: Theme.muted
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    implicitHeight: Theme.controlSm
    ThemedIcon {
        visible: !!field.glyph
        source: visible ? "icons/" + field.glyph + ".svg" : ""
        width: 14
        height: 14
        x: 9
        anchors.verticalCenter: parent.verticalCenter
        fillMode: Image.PreserveAspectFit
    }
    background: Rectangle {
        radius: 6
        color: Theme.inset
        border.color: field.activeFocus ? Theme.focus : field.hovered ? Theme.strongLine : Theme.line
    }
}
