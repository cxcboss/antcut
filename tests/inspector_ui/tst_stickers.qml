import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "StickerEditing"
        when: windowShown

        function item(name) {
            const found = findChild(app.contentItem, name)
            verify(!!found, name)
            return found
        }
        function sticker(id) {
            return (studio.project.clips || []).find(clip => clip.track === "sticker" && (!id || clip.id === id))
        }
        function capture(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        function init() {
            studio.newProject("贴纸回归")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 15000)
            app.requestActivate()
        }
        function cleanup() { studio.goHome() }

        function enter(name, text) {
            const field = item(name)
            verify(field.visible, name)
            field.forceActiveFocus()
            field.text = text
            keyClick(Qt.Key_Return)
        }
        function pick(name, color) {
            const button = item(name)
            verify(button.visible, name)
            button.clicked()
            const dialog = Array.from(item("stickerInspector").data).find(o => o.objectName === "stickerColorDialog")
            verify(!!dialog)
            tryCompare(dialog, "visible", true)
            dialog.selectedColor = color
            dialog.accept()
        }

        function test_generatedChartsEditOneFieldAcrossSelection() {
            for (const [id, kind] of ["bar", "line"].entries())
                studio.perform("createGraphic", {startMs: id * 900, durationMs: 900,
                    graphic: {kind: kind, title: "标题" + id, unit: "项",
                        data: [{label: "起点" + id, value: id + 1}, {label: "终点" + id, value: id + 7}]}})
            const ids = studio.project.clips.filter(c => c.track === "sticker").map(c => c.id)
            compare(ids.length, 2)
            studio.setClipSelection(ids, ids[0])
            compare(item("graphicTitle").placeholderText, "多个值")
            enter("graphicLabel-1", "共同标签")
            for (let i = 0; i < 2; ++i) {
                const g = sticker(ids[i]).graphic
                compare(g.data[1].label, "共同标签")
                compare(g.data[1].value, i + 7)
                compare(g.data[0].label, "起点" + i)
                compare(g.title, "标题" + i)
                compare(g.kind, ["bar","line"][i])
            }
            studio.undo()
            compare(sticker(ids[0]).graphic.data[1].label, "终点0")
            compare(sticker(ids[1]).graphic.data[1].label, "终点1")
            studio.redo()
            enter("graphicTitle", "季度变化")
            enter("graphicUnit", "件")
            enter("graphicValue-0", "-2.75")
            pick("stickerTextColor", "#ff7621")
            pick("stickerBackgroundColor", "#254588")
            item("sticker-stickerBackgroundOpacity").edited(35)
            item("sticker-stickerTextOpacity").edited(75)
            const project = studio.project.id
            studio.goHome()
            studio.openProject(project)
            for (let i = 0; i < 2; ++i) {
                const clip = sticker(ids[i])
                compare(clip.graphic.title, "季度变化")
                compare(clip.graphic.unit, "件")
                compare(clip.graphic.data[0].value, -2.75)
                compare(clip.graphic.data[1].value, i + 7)
                compare(clip.graphic.data[1].label, "共同标签")
                compare(clip.stickerTextColor, "#ff7621")
                compare(clip.stickerBackgroundColor, "#254588")
                compare(clip.stickerBackgroundOpacity, .35)
                compare(clip.stickerTextOpacity, .75)
            }
        }

        function test_templateAndGeneratedTextShareControls() {
            studio.perform("addSticker", {stickerId: "banner", stickerColor: "#aa2200", startMs: 0, durationMs: 800})
            studio.perform("createGraphic", {startMs: 900, durationMs: 700,
                graphic: {kind: "label", title: "原标题", detail: "原说明"}})
            const clips = studio.project.clips.filter(c => c.track === "sticker")
            const banner = clips.find(c => c.stickerId === "banner").id
            const label = clips.find(c => c.stickerId === "generated").id
            studio.setClipSelection([banner, label], label)
            enter("sharedStickerText", "新标题")
            compare(sticker(banner).stickerText, "新标题")
            compare(sticker(label).graphic.title, "新标题")
            compare(sticker(label).graphic.detail, "原说明")
            item("sticker-stickerBackgroundOpacity").edited(0)
            compare(sticker(banner).stickerBackgroundOpacity, 0)
            compare(sticker(label).stickerBackgroundOpacity, 0)
            compare(sticker(banner).stickerColor, "#aa2200")
            compare(sticker(label).durationMs, 700)
            verify(!item("graphicDetail").visible)
            studio.setClipSelection([label], label)
            enter("graphicDetail", "新的说明")
            compare(sticker(label).graphic.detail, "新的说明")
            compare(sticker(label).stickerBackgroundOpacity, 0)
        }

        function test_libraryInspectorCanvasAndUndo() {
            mouseClick(item("binTab-贴纸"))
            const search = item("stickerSearch")
            search.text = "note"
            tryCompare(item("stickerGrid"), "count", 1)
            const card = item("stickerTemplate-tag-note")
            waitForPolish(item("stickerGrid"))
            wait(40)
            capture("贴纸-模板")
            mouseClick(card)
            tryVerify(() => !!sticker(), 2500, studio.error)
            const added = sticker()
            compare(studio.selectedClipId, added.id)
            let field = item("stickerText")
            field.forceActiveFocus()
            field.text = "稍后见"
            keyClick(Qt.Key_Return)
            tryCompare(sticker(added.id), "stickerText", "稍后见")
            verify(sticker(added.id).stickerAutoSize)
            item("sticker-stickerRadius").edited(12)
            item("sticker-stickerPadding").edited(18)
            compare(sticker(added.id).stickerRadius, 12)
            compare(sticker(added.id).stickerPadding, 18)
            item("stickerMotionChoice").activated(4)
            item("sticker-stickerMotionMs").edited(450)
            compare(sticker(added.id).stickerMotion, 4)
            compare(sticker(added.id).stickerMotionMs, 450)
            const handle = item("stickerMoveHandle")
            tryVerify(() => handle.visible)
            const stage = item("stickerCanvasOverlay")
            const center = handle.mapToItem(stage, handle.width / 2, handle.height / 2)
            const destination = Qt.point(center.x + Math.max(12, handle.width * .38),
                                         center.y - Math.max(8, handle.height * .22))
            mousePress(stage, center.x, center.y)
            studio.perform("addMarker", {atMs: 480})
            mouseMove(stage, destination.x, destination.y)
            mouseRelease(stage, destination.x, destination.y)
            tryVerify(() => sticker(added.id).stickerX > .5 && sticker(added.id).stickerY < .5)
            const moved = sticker(added.id)
            studio.undo()
            compare(sticker(added.id).stickerX, undefined)
            studio.redo()
            compare(sticker(added.id).stickerX, moved.stickerX)
            const scaleHandle = item("stickerScaleHandle")
            mouseDrag(scaleHandle, scaleHandle.width / 2, scaleHandle.height / 2, 12, 12, Qt.LeftButton)
            tryVerify(() => sticker(added.id).stickerScale > 1.15)
            const rotation = item("stickerRotationHandle")
            mouseDrag(rotation, rotation.width / 2, rotation.height / 2, 24, 8, Qt.LeftButton)
            tryVerify(() => Math.abs(sticker(added.id).stickerRotation) > 10)
            const duration = sticker(added.id).durationMs
            const trim = item("stickerTrim-" + added.id)
            mouseDrag(trim, trim.width / 2, trim.height / 2, -40, 0, Qt.LeftButton)
            tryVerify(() => sticker(added.id).durationMs < duration)
            studio.undo()
            compare(sticker(added.id).durationMs, duration)
            if (nativePlaybackAvailable) tryVerify(() => inspectorFixture.previewWidth() > 0, 5000)
            wait(250)
            capture("贴纸-编辑")
            const projectId = studio.project.id
            studio.goHome()
            studio.openProject(projectId)
            compare(sticker(added.id).stickerText, "稍后见")
            compare(sticker(added.id).stickerX, moved.stickerX)
            compare(sticker(added.id).stickerMotionMs, 450)
            compare(sticker(added.id).stickerPadding, 18)
        }

        function test_dragCreatesOneAnimatedClipAtDropPoint() {
            mouseClick(item("binTab-贴纸"))
            item("stickerSearch").text = "star"
            mouseClick(item("stickerAnimatedFilter"))
            tryCompare(item("stickerGrid"), "count", 1)
            const card = item("stickerTemplate-pop-star")
            const track = item("timelineMediaDrop")
            const target = track.mapToItem(card, track.width * .25, 67)
            const expectedMs = item("timelinePane").timeAt(track.width * .25)
            mouseDrag(card, card.width / 2, card.height / 2, target.x - card.width / 2,
                      target.y - card.height / 2, Qt.LeftButton, Qt.NoModifier, 40)
            tryVerify(() => !!sticker(), 3000)
            compare(studio.project.clips.filter(clip => clip.track === "sticker").length, 1)
            verify(Math.abs(sticker().startMs - expectedMs) < 30)
            compare(sticker().stickerId, "pop-star")
        }
    }
}
