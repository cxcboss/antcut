import QtQuick

// Local aggregate for explicitly enrolled competing popup owners. No
// global popup discovery: text-edit context menus and overlays belonging
// to the consent itself never enter this scope.
QtObject {
    id: root
    // Explicit opt-in for the installed chat composer, independent of the normal-role pilot.
    property bool watchBatchChoice: false
    property var heldFences: new Set()
    readonly property bool engaged: heldFences.size > 0

    function hold(fence, value) {
        if (!fence || heldFences.has(fence) === value) return
        const next = new Set(heldFences)
        if (value) next.add(fence)
        else next.delete(fence)
        heldFences = next
    }
}
