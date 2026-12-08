import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "TimelineMultiSelection"
        when: windowShown
        property var captions: []
        property string videoId
        function item(name) {
            const result = findChild(app.contentItem, name)
            verify(!!result, name)
            return result
        }
        function block(id) { return item("timelineClip-" + id) }
        function selected(ids) { compare(Array.from(studio.selectedClipIds).sort().join(","), ids.slice().sort().join(",")) }
        function init() {
            studio.newProject("时间线多选验收")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 15000)
            videoId = String(studio.project.clips[0].id)
            for (const at of [150, 1050, 1950])
                studio.perform("subtitle", {text: "字幕" + at, startMs: at, durationMs: 500})
            captions = studio.project.clips.filter(c => c.track === "subtitle").map(c => String(c.id))
            compare(captions.length, 3)
            app.requestActivate()
            waitForPolish(app.contentItem)
        }
        function cleanup() { studio.goHome() }
        function test_keyboardAndSelectionLifetime() {
            const [a,b,c] = captions
            mouseClick(block(a))
            mouseClick(block(c), 7, 10, Qt.LeftButton, Qt.ShiftModifier)
            selected([a,b,c]); compare(studio.selectedClipId, c)
            mouseClick(block(b), 7, 10, Qt.LeftButton, Qt.ControlModifier)
            selected([a,c]); compare(studio.selectedClipId, c)
            mouseClick(block(videoId), 8, 10, Qt.LeftButton, Qt.ControlModifier)
            selected([a,c,videoId]); compare(studio.selectedClipId, videoId)
            verify(block(a).marked && !block(b).marked && block(videoId).marked)
            studio.perform("subtitle", {clipId: a, text: "更新"})
            selected([a,c,videoId])
            studio.perform("remove", {clipId: videoId, ripple: false})
            selected([a,c]); compare(studio.selectedClipId, c)
            studio.undo()
            selected([a,c])
            keyClick(Qt.Key_A, Qt.ControlModifier)
            selected([a,b,c,videoId])
            keyClick(Qt.Key_Escape)
            selected([])
            mouseClick(block(a))
            const projectId = studio.project.id
            studio.goHome()
            selected([])
            studio.openProject(projectId)
            selected([])
        }
        function test_deleteSeveralTimelineClipsAndUndo() {
            const [a,b,c] = captions
            mouseClick(block(a))
            mouseClick(block(c), 7, 10, Qt.LeftButton, Qt.ControlModifier)
            selected([a,c])
            keyClick(Qt.Key_Delete)
            tryVerify(() => studio.project.clips.length === 2)
            verify(studio.project.clips.some(clip => clip.id === b))
            verify(studio.project.clips.some(clip => clip.id === videoId))
            selected([])
            keyClick(Qt.Key_Z, Qt.ControlModifier)
            tryVerify(() => studio.project.clips.length === 4)
            verify(studio.project.clips.some(clip => clip.id === a))
            verify(studio.project.clips.some(clip => clip.id === c))
        }
        function test_deleteSeveralBinItemsAndKeepTimelineUse() {
            studio.panel = "素材"
            studio.importBinUrls(inspectorFixture.binImages(2))
            tryCompare(studio, "assetCount", 3)
            const assets = Array.from(studio.assets)
            const used = studio.project.clips.find(clip => clip.id === videoId).assetId
            const images = assets.filter(asset => asset.id !== used)
            tryVerify(() => !!findChild(app.contentItem, "assetTile-" + used)
                && !!findChild(app.contentItem, "assetTile-" + images[0].id))
            const first = item("assetTile-" + used), second = item("assetTile-" + images[0].id)
            mouseClick(first, 20, 20)
            tryVerify(() => first.chosen, 1000, "已放在时间线的素材应当可在素材库中选中")
            mouseClick(second, 20, 20, Qt.LeftButton, Qt.ControlModifier)
            tryVerify(() => first.chosen && second.chosen, 1000, "组合点击应当保留两个选中的素材")
            keyClick(Qt.Key_Backspace)
            tryCompare(studio, "assetCount", 1)
            compare(Array.from(item("assetBin").filteredIds).join(","), images[1].id)
            verify(studio.assetById(used).path.length > 0)
            verify(studio.project.clips.some(clip => clip.id === videoId && clip.assetId === used))
            keyClick(Qt.Key_Z, Qt.ControlModifier)
            tryCompare(studio, "assetCount", 3)
            compare(studio.project.clips.length, 4)
        }
        function test_marqueeAndExportRange() {
            const [a,b,c] = captions
            const viewport = item("timelineTrackScroll")
            const source = block(b), video = block(videoId)
            const start = source.mapToItem(viewport, source.width + 8, source.height / 2)
            const end = video.mapToItem(viewport, start.x - source.width * .75, video.height / 2)
            mousePress(viewport, start.x, start.y)
            mouseMove(viewport, end.x, end.y, 30, Qt.LeftButton)
            verify(item("timelineClipMarquee").visible)
            mouseRelease(viewport, end.x, end.y)
            selected([b,videoId])
            verify(!studio.project.workRange?.outMs)
            const p = block(c).mapToItem(viewport, 8, 10)
            mousePress(viewport, p.x, p.y, Qt.LeftButton, Qt.ControlModifier)
            mouseMove(viewport, p.x + 10, p.y + 3, 30, Qt.LeftButton)
            mouseRelease(viewport, p.x + 10, p.y + 3, Qt.LeftButton, Qt.ControlModifier)
            selected([b,c,videoId])
            mousePress(viewport, start.x, start.y, Qt.LeftButton, Qt.AltModifier)
            mouseMove(viewport, end.x, start.y, 30, Qt.LeftButton)
            mouseRelease(viewport, end.x, start.y, Qt.LeftButton, Qt.AltModifier)
            verify(studio.project.workRange.outMs > studio.project.workRange.inMs)
            selected([b,c,videoId])
        }
        function test_zoomedSingleLaneAndTextFocus() {
            const id = captions[1]
            const viewport = item("timelineTrackScroll"), timeline = item("timelinePane")
            timeline.changeZoom(2, 0)
            const clip = block(id)
            viewport.contentX = clip.x - 35
            verify(viewport.contentX > 0)
            waitForPolish(app.contentItem)
            const start = clip.mapToItem(viewport, -8, clip.height / 2)
            mousePress(viewport, start.x, start.y)
            mouseMove(viewport, start.x + 18, start.y, 30, Qt.LeftButton)
            mouseRelease(viewport, start.x + 18, start.y)
            selected([id])
            const input = item("captionInlineText")
            mouseClick(input)
            input.forceActiveFocus()
            keyClick(Qt.Key_A, Qt.ControlModifier)
            compare(input.selectedText, input.text)
            selected([id])
        }
    }
}
