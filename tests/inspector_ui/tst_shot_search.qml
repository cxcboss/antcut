import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "ShotSearch"
        when: windowShown

        function cleanup() {
            const dialog = findChild(app, "shotSearchTool")
            if (dialog) dialog.close()
            studio.goHome()
        }
        function test_findBurnedInWordsPreviewAndAppend() {
            studio.newProject("查找画面文字")
            studio.importUrls([Qt.resolvedUrl("../fixtures/local-vision-captions.mp4")])
            tryVerify(() => studio.project.clips.length === 1, 12000)
            const source = studio.project.clips[0]
            // The fixture burns the word STUDIO into the frame itself.
            studio.perform("trim", {clipId: source.id, inMs: 250, durationMs: 1500})
            tryVerify(() => studio.project.clips[0].inMs === 250)
            app.requestActivate()
            const tools = findChild(app.contentItem, "editingToolsButton")
            mouseClick(tools)
            const menu = findChild(tools, "editingToolsMenu")
            tryCompare(menu, "visible", true)
            let action = null
            for (let i = 0; i < menu.count; ++i) {
                if (menu.itemAt(i).objectName === "shotSearchAction") action = menu.itemAt(i)
            }
            verify(!!action)
            mouseClick(action)
            const dialog = findChild(app, "shotSearchTool")
            tryCompare(dialog, "visible", true)
            const build = findChild(dialog.contentItem, "shotBuildIndex")
            tryCompare(build, "enabled", true, 6000)
            mouseClick(build)
            tryVerify(() => !studio.shotSearch.indexing && (studio.shotSearch.indexMessage || "").includes("已保存"), 60000)
            const query = findChild(dialog.contentItem, "shotSearchQuery")
            const hits = findChild(dialog.contentItem, "shotSearchResults")
            tryVerify(() => !studio.shotSearch.searching && hits.count === 1, 8000)
            query.text = "absent-word"
            query.forceActiveFocus()
            keyClick(Qt.Key_Return)
            tryVerify(() => !studio.shotSearch.searching && hits.count === 0, 8000)
            query.text = "studio"
            keyClick(Qt.Key_Return)
            tryVerify(() => !studio.shotSearch.searching && hits.count === 1, 8000)
            const row = hits.itemAtIndex(0)
            verify(!!row)
            verify(row.modelData.evidence.toLowerCase().includes("studio"))
            compare(row.modelData.inMs, 250)
            compare(row.modelData.outMs, 1750)
            mouseClick(row)
            tryVerify(() => dialog.chosen.id === row.modelData.id)
            tryVerify(() => dialog.player.positionMs >= 250 && dialog.player.positionMs <= 1750)
            compare(media.playing, false)
            if (nativePlaybackAvailable) {
                tryVerify(() => dialog.player.hasPreviewFrame, 5000)
                tryVerify(() => !dialog.player.playing, 6000)
                verify(dialog.player.positionMs >= 1700 && dialog.player.positionMs <= 1750)
            }
            mouseClick(findChild(dialog.contentItem, "appendSearchShot"))
            tryVerify(() => studio.project.clips.length === 2)
            const inserted = studio.project.clips.find(c => c.id !== source.id)
            compare(inserted.assetId, source.assetId)
            compare(inserted.startMs, 1500)
            compare(inserted.inMs, 250)
            compare(inserted.durationMs, 1500)
            studio.undo()
            tryVerify(() => studio.project.clips.length === 1 && studio.project.clips[0].id === source.id)
        }
    }
}
