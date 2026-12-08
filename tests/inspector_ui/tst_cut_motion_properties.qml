import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "CutMotionProperties"
        when: windowShown
        function item(name) {
            const found = findChild(app.contentItem, name)
            verify(!!found, name)
            return found
        }
        function init() {
            studio.newProject("动效和转场")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 15000)
            app.requestActivate()
        }
        function cleanup() { studio.goHome() }
        function dragPreset(id, target, x, y) {
            const tile = item("transitionPreset-" + id)
            const point = target.mapToItem(tile, x, y)
            mouseDrag(tile, tile.width / 2, tile.height / 2, point.x - tile.width / 2,
                      point.y - tile.height / 2, Qt.LeftButton, Qt.NoModifier, 30)
        }
        function test_dragAndInspectTransition() {
            const clip = studio.project.clips[0]
            for (let i = 1; i <= 2; ++i)
                studio.perform("addClip", {assetId:clip.assetId, startMs:i * clip.durationMs})
            const [first, second] = studio.transitionCuts
            const timeline = item("timelinePane")
            const lane = item("timelineLane-video")
            const cutX = second.atMs * timeline.scale
            const y = lane.height / 2
            mouseClick(item("binTab-转场"))
            waitForPolish(app.contentItem)
            dragPreset("dissolve", lane, cutX, y)
            tryCompare(timeline, "selectedCut", studio.transitionCuts[1])
            compare(studio.transitionCuts[1].transitionId, "dissolve")
            verify(!studio.transitionCuts[0].transitionId)
            const afterDrop = studio.project.revision
            dragPreset("black-dip", lane, cutX / 4, y)
            dragPreset("black-dip", lane, cutX, -10)
            compare(studio.project.revision, afterDrop)
            dragPreset("black-dip", lane, cutX + 4, y)
            tryVerify(() => studio.transitionCuts[1].transitionId === "black-dip")
            compare(studio.project.revision, afterDrop + 1)
            studio.undo()
            compare(studio.transitionCuts[1].transitionId, "dissolve")
            studio.redo()
            compare(studio.transitionCuts[1].transitionId, "black-dip")
            // Another transition borders the same middle clip. Each badge must edit its own cut.
            dragPreset("white-flash", lane, first.atMs * timeline.scale, y)
            const badgeName = "timelineTransition-" + second.rightClipId
            mouseClick(item(badgeName))
            tryVerify(() => timeline.selectedCut?.rightClipId === second.rightClipId)
            compare(studio.selectedClipIds.length, 0)
            const combo = item("inspectorCutPreset")
            tryCompare(combo, "currentText", "淡黑")
            mouseClick(combo)
            const camera = combo.model.findIndex(p => p.id === "camera-move")
            combo.popup.contentItem.positionViewAtIndex(camera, ListView.Contain)
            tryVerify(() => !!combo.popup.contentItem.itemAtIndex(camera))
            mouseClick(combo.popup.contentItem.itemAtIndex(camera))
            tryCompare(combo, "currentText", "自定义运镜")
            tryVerify(() => !combo.popup.visible)
            waitForPolish(app.contentItem)
            const duration = item("inspectorCutDurationSlider")
            mouseClick(duration, Math.round(duration.width * .67), duration.height / 2)
            const changedMs = studio.transitionCuts[1].durationMs
            verify(changedMs !== 320)
            const xSlider = item("inspectorCut-xSlider")
            waitForRendering(xSlider, 250)
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/转场设置.png")
            mouseClick(xSlider, Math.round(xSlider.width * .3), xSlider.height / 2)
            const changedX = studio.transitionCuts[1].motion.x
            verify(changedX !== .12, JSON.stringify({position:xSlider.mapToItem(app.contentItem,0,0),width:xSlider.width,
                                                     value:xSlider.value, visible:xSlider.visible, error:studio.error}))
            compare(studio.transitionCuts[0].transitionId, "white-flash")
            mouseClick(item("inspectorCutRemove"))
            tryVerify(() => !studio.transitionCuts[1].transitionId)
            compare(studio.project.clips.length, 3)
            studio.undo()
            compare(studio.transitionCuts[1].durationMs, changedMs)
            compare(studio.transitionCuts[1].motion.x, changedX)
            const project = studio.project.id
            studio.goHome()
            tryVerify(() => !findChild(app.contentItem, badgeName))
            studio.openProject(project)
            tryVerify(() => !!findChild(app.contentItem, badgeName))
            waitForRendering(item(badgeName), 250)
            mouseClick(item(badgeName))
            tryCompare(item("inspectorCutPreset"), "currentText", "自定义运镜")
            keyClick(Qt.Key_Delete)
            tryVerify(() => !studio.transitionCuts[1].transitionId)
            compare(studio.project.clips.length, 3)
        }
        function test_shortTransitionDrop() {
            const clip = studio.project.clips[0]
            studio.perform("addClip", {assetId:clip.assetId, startMs:clip.durationMs})
            const cut = studio.transitionCuts[0]
            studio.perform("trim", {clipId:cut.rightClipId, durationMs:120})
            const lane = item("timelineLane-video")
            const timeline = item("timelinePane")
            mouseClick(item("binTab-转场"))
            waitForRendering(lane, 250)
            inspectorFixture.startLogFolderCheck()
            try {
                dragPreset("white-flash", lane, cut.atMs * timeline.scale, lane.height / 2)
                compare(studio.transitionCuts[0].durationMs, 120)
                compare(item("inspectorCutDuration").maximum, .12)
                verify(inspectorFixture.projectLogContains("edit.saved", "command", "setTransition"))
                const revision = studio.project.revision
                dragPreset("dissolve", lane, cut.atMs * timeline.scale, lane.height / 2)
                tryVerify(() => studio.error.includes("镜头太短"))
                compare(studio.project.revision, revision)
                compare(studio.transitionCuts[0].transitionId, "white-flash")
                verify(inspectorFixture.projectLogContains("studio.failed", "reason", "transition_clips_too_short"))
                studio.clearError()
            } finally {
                inspectorFixture.stopLogFolderCheck()
            }
        }
        function test_scrolledCutAndOverlay() {
            const clip = studio.project.clips[0]
            studio.perform("addClip", {assetId:clip.assetId, startMs:clip.durationMs})
            studio.perform("addClip", {assetId:clip.assetId, startMs:0, newTrack:true})
            const overlay = studio.project.clips.find(c => !!c.videoLane)
            const cut = studio.transitionCuts[0]
            const lane = item("timelineLane-video")
            const timeline = item("timelinePane")
            mouseClick(item("binTab-转场"))
            const tile = item("transitionPreset-black-dip")
            mouseClick(tile)
            tryCompare(item("timelineTransition-" + cut.rightClipId), "visible", true)
            compare(studio.transitionCuts[0].transitionId, "black-dip")
            studio.undo()
            timeline.changeZoom(3, cut.atMs * timeline.scale)
            verify(item("timelineTrackScroll").contentX > 0)
            const x = cut.atMs * timeline.scale
            const revision = studio.project.revision
            dragPreset("white-flash", item("timelineLane-video-" + overlay.videoLane), x, lane.height / 2)
            compare(studio.project.revision, revision)
            dragPreset("white-flash", lane, x, lane.height / 2)
            compare(studio.transitionCuts[0].transitionId, "white-flash")
        }
        function test_editSelectedCuts() {
            const clip = studio.project.clips[0]
            for (let i = 1; i <= 3; ++i)
                studio.perform("addClip", {assetId:clip.assetId, startMs:i*clip.durationMs})
            const ids = studio.project.clips.slice(0,3).map(c => c.id)
            studio.setClipSelection(ids, ids[0])
            mouseClick(item("inspectorTab-转场"))
            const combo = item("inspectorCutPreset")
            compare(item("inspectorCutTarget").currentText, "全部所选切点")
            combo.activated(combo.model.findIndex(p => p.id === "camera-move"))
            tryVerify(() => studio.transitionCuts.slice(0,2).every(c => c.transitionId === "camera-move"))
            item("inspectorCutDuration").edited(.42)
            item("inspectorCut-x").edited(8)
            verify(studio.transitionCuts.slice(0,2).every(c => c.durationMs === 420 && c.motion.x === .08))
            verify(!studio.transitionCuts[2].transitionId)
            studio.undo()
            verify(studio.transitionCuts.slice(0,2).every(c => c.durationMs === 420 && c.motion.x !== .08))
            studio.redo()
            verify(studio.transitionCuts.slice(0,2).every(c => c.motion.x === .08))
        }
        function test_renderSelectedMotion() {
            if (!motionRuntimeAvailable) skip("需要动效渲染组件")
            inspectorFixture.insertMotionFixture(1)
            inspectorFixture.insertMotionFixture(2)
            const ids = studio.project.clips.filter(c => c.assetId.startsWith("test-motion-")).map(c => c.id)
            compare(ids.length,2)
            const design = id => studio.project.assets.find(a => a.id === studio.project.clips.find(c => c.id === id).assetId).motion
            const before = ids.map(design)
            studio.setClipSelection(ids, ids[0])
            const panel = item("inspectorPane")
            waitForPolish(app.contentItem)
            if (panel.activeTab !== "动效") mouseClick(item("inspectorTab-动效"))
            tryCompare(panel, "activeTab", "动效")
            tryVerify(() => !!findChild(app.contentItem,"motionTitle"), 2000, JSON.stringify(panel.selectionInfo))
            const title = item("motionTitle")
            tryCompare(title,"placeholderText","多个值")
            title.forceActiveFocus()
            inspectorFixture.enterText(title,"共同标题")
            const row = item("motionRowValue-0")
            row.forceActiveFocus()
            inspectorFixture.enterText(row,"12")
            const render = item("applyMotionDesign")
            verify(render.enabled)
            render.clicked()
            tryVerify(() => ids.every(id => design(id).title === "共同标题"), 120000)
            tryVerify(() => !studio.busy, 10000)
            ids.forEach((id,i) => {
                compare(design(id).items[0].value, 12)
                compare(design(id).items[1], before[i].items[1])
                compare(design(id).theme, before[i].theme)
            })
            studio.undo()
            ids.forEach((id,i) => compare(design(id).title,before[i].title))
            studio.redo()
            ids.forEach(id => compare(design(id).title,"共同标题"))
        }
    }
}
