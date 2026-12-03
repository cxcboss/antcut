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
