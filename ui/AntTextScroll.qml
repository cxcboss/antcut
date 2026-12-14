import QtQuick
import QtQuick.Controls.Basic

// Keep the actual editable TextArea, native text menu and IME, while
// making its viewport bounded and revealing the caret during keyboard edits.
ScrollView {
    id: viewport
    required property TextArea editor
    property real minimumEditorHeight: 64
    property real maximumEditorHeight: Theme.captionInputMaximum
    readonly property real contentY: contentItem?.contentY || 0
    implicitHeight: Math.min(Math.max(minimumEditorHeight, editor.contentHeight + editor.topPadding + editor.bottomPadding),
                             Math.max(minimumEditorHeight, maximumEditorHeight))
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.policy: ScrollBar.AsNeeded
    function revealCaret() {
        if (!editor.activeFocus || !contentItem) return
        const caret = editor.cursorRectangle
        const minY = Math.max(0, caret.y + caret.height + editor.bottomPadding - availableHeight)
        const maxY = Math.max(0, caret.y - editor.topPadding)
        const endY = Math.max(0, contentHeight - availableHeight)
        contentItem.contentY = Math.min(endY, Math.max(minY, Math.min(maxY, contentItem.contentY)))
    }
    onHeightChanged: Qt.callLater(revealCaret)
    Connections {
        target: viewport.editor
        function onCursorRectangleChanged() { Qt.callLater(viewport.revealCaret) }
        function onActiveFocusChanged() { if (viewport.editor.activeFocus) Qt.callLater(viewport.revealCaret) }
    }
    Binding {
        target: viewport.contentItem
        property: "boundsBehavior"
        value: Flickable.StopAtBounds
        when: !!viewport.contentItem
    }
}
