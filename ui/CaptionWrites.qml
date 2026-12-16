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
    function enqueue(projectId, ids, text) {
        if (!projectId || !ids.length || !text.trim()) return
        pending.set(JSON.stringify([projectId, ids]), {projectId: projectId, ids: ids, text: text})
        deferred.start()
    }
    function write(projectId, ids, text) {
        pending.delete(JSON.stringify([projectId, ids]))
        if (!projectId || !ids.length || !text.trim()) return
        if (studio.project.id === projectId) {
            const clips = studio.project.clips || []
            if (studio.editBlocked || ids.every(id => clips.some(c => c.id === id && c.text === text))) return
        }
        if (ids.length === 1)
            studio.perform("subtitle", {projectId: projectId, clipId: ids[0], text: text})
        else
            studio.perform("batchClipProperties", {projectId: projectId, command: "subtitle",
                edits: ids.map(id => ({clipId: id, text: text}))})
    }
    function flush() {
        const updates = Array.from(pending.values())
        for (const item of updates) write(item.projectId, item.ids, item.text)
    }
}
