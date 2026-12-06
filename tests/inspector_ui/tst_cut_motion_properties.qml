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
