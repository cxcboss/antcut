import QtQuick
import QtQuick.Controls.Basic

// Actual selectable content, with a bounded viewport. The source value is never elided or rewritten.
Flickable {
    id: viewport
    property alias text: value.text
    property alias color: value.color
    property alias font: value.font
    readonly property alias textView: value
    property real maximumHeight: Theme.diagnosticMaximumHeight
    property real minimumHeight: 18
    implicitWidth: 160
    implicitHeight: Math.min(maximumHeight, Math.max(minimumHeight, value.contentHeight + 2))
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.VerticalFlick
    contentWidth: width
    contentHeight: Math.max(height, value.contentHeight + 2)
    interactive: contentHeight > height
    ScrollBar.vertical: ScrollBar {
        id: scroll
        policy: viewport.contentHeight > viewport.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
    }
    TextEdit {
        id: value
        objectName: "readonlyValue"
        width: Math.max(0, viewport.width - 10)
        height: Math.max(viewport.height, contentHeight + 2)
        readOnly: true
        selectByMouse: true
        textFormat: TextEdit.PlainText
        wrapMode: TextEdit.Wrap
        color: Theme.text
        font.pixelSize: 12
        font.features: Theme.numericFontFeatures
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        TextActions { target: value; pointerArea: viewport; copyWhole: true }
        onTextChanged: viewport.contentY = 0
        onCursorRectangleChanged: {
            if (!activeFocus) return
            const top = cursorRectangle.y
            const bottom = top + cursorRectangle.height
            if (top < viewport.contentY) viewport.contentY = Math.max(0, top)
            else if (bottom > viewport.contentY + viewport.height)
                viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, bottom - viewport.height))
        }
    }
}
