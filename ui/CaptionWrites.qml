pragma Singleton
import QtQml

QtObject {
    id: root
    // The edited clip can belong to an editor window that has just closed.
    // Keep its final keystrokes until the current selection change has finished.
    readonly property var pending: new Map()
    readonly property Timer deferred: Timer {
        interval: 0
        onTriggered: root.flush()
    }
    function enqueue(projectId, clipId, text) {
        if (!projectId || !clipId || !text.trim()) return
        pending.set(projectId + "/" + clipId, {projectId: projectId, clipId: clipId, text: text})
        deferred.start()
    }
    function write(projectId, clipId, text) {
        pending.delete(projectId + "/" + clipId)
        if (!projectId || !clipId || !text.trim()) return
        if (studio.project.id === projectId) {
            const entry = (studio.project.clips || []).find(c => c.id === clipId && c.track === "subtitle")
            if (!entry || entry.text === text || studio.busy) return
        }
        studio.perform("subtitle", {projectId: projectId, clipId: clipId, text: text})
    }
    function flush() {
        const updates = Array.from(pending.values())
        for (const item of updates) write(item.projectId, item.clipId, item.text)
    }
}
