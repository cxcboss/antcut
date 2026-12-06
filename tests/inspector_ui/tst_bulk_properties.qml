import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "BulkClipProperties"
        when: windowShown

        function clip(id) {
            return studio.project.clips.find(c => c.id === id)
        }
        function pane() {
            return findChild(app.contentItem, "inspectorPane")
        }
        function visibleControl(id) {
            const result = pane().visibleControl(id)
            verify(!!result, id)
            return result
        }
        function select(ids) {
            studio.setClipSelection(ids, ids[0])
            tryVerify(() => pane().items.length === ids.length)
        }
        function enterNumber(field, n) {
            app.requestActivate()
            waitForPolish(app.contentItem)
            wait(55)
            mouseClick(field.contentItem)
            field.contentItem.forceActiveFocus()
            field.contentItem.selectAll()
            inspectorFixture.enterText(field.contentItem, String(n))
            inspectorFixture.confirm(field.contentItem)
        }
        function test_media() {
            studio.newProject("批量音量")
            studio.importUrls(fixtureFiles)
            tryVerify(() => (studio.project.clips || []).length === 4, 16000)
            const idOf = name => studio.project.clips.find(c => c.assetId === studio.assets.find(a => a.name === name).id).id
            const video = idOf("有声.mp4"), audio = idOf("音频.wav"), still = idOf("图片.png")
            const gain = Math.pow(10, -.3)
            studio.perform("volume", {clipId: audio, volumeDb: -6})
            studio.perform("setAudioEffects", {clipId: video, audioEffects: ["echo"]})
            studio.perform("setAudioEffects", {clipId: audio, audioEffects: ["room"]})
            select([video, audio])
            compare(pane().tabs.join(","), "音频,变速,片段")
            const field = visibleControl("volumeDbNumber")
            verify(field.mixed)
            // Explicitly entering the primary clip's existing value still sets every selected clip.
            enterNumber(field, 0)
            tryVerify(() => !field.mixed && clip(audio).volume === 1)
            studio.undo()
            tryVerify(() => field.mixed && Math.abs(clip(audio).volume - gain) < .0001)
            enterNumber(field, -4)
            tryVerify(() => !field.mixed && Math.abs(clip(video).volume - Math.pow(10, -.2)) < .0001)
            compare(clip(video).volume, clip(audio).volume)
            pane().audioPage = "声音效果"
            const echo = visibleControl("audioPreset-echo")
            verify(echo.mixed)
            mouseClick(echo)
            tryVerify(() => !echo.mixed && echo.active)
            compare(clip(video).audioEffects.join(","), "echo")
            compare(clip(audio).audioEffects.join(","), "room,echo")
            studio.undo()
            compare(clip(audio).audioEffects.join(","), "room")
            compare(clip(video).audioEffects.join(","), "echo")
            const before = studio.project.revision
            studio.perform("batchClipProperties", {command:"volume", edits:[
                {clipId:video, volumeDb:-25}, {clipId:still, volumeDb:-25}]})
            verify(!!studio.error)
            compare(studio.project.revision, before)
            compare(clip(video).volume, clip(audio).volume)
            studio.clearError()
            select([still, audio])
            compare(pane().tabs.join(","), "片段")
            verify(!pane().visibleControl("volumeDbNumber"))
            mouseClick(visibleControl("bulkEnabled"))
            tryVerify(() => clip(still).disabled && clip(audio).disabled)
            verify(!clip(video).disabled)
            studio.undo()
            verify(!clip(still).disabled && !clip(audio).disabled)
            studio.perform("addSticker", {stickerId:"banner", startMs:0, durationMs:800, stickerRotation:45})
            const sticker = studio.project.clips.find(c => c.track === "sticker").id
            select([video, sticker])
            const rotation = visibleControl("bulkVisual-rotationNumber")
            verify(rotation.mixed)
            enterNumber(rotation, -15)
            tryVerify(() => clip(video).rotation === -15 && clip(sticker).stickerRotation === -15)
            studio.undo()
            compare(clip(sticker).stickerRotation, 45)
            compare(clip(video).rotation, undefined)
            studio.goHome()
        }
        function test_captions() {
            studio.newProject("批量字幕")
            studio.perform("subtitle", {text:"第一句", startMs:0, durationMs:1000, color:"#ffffff", bold:false})
            studio.perform("subtitle", {text:"第二句", startMs:1500, durationMs:800, color:"#ffe063", bold:true})
            const ids = studio.project.clips.map(c => c.id)
            const project = studio.project.id
            select(ids)
            const input = visibleControl("captionInlineText")
            compare(input.text, "")
            compare(input.placeholderText, "多种字幕文字")
            enterNumber(visibleControl("captionFontSize"), 72)
            tryVerify(() => ids.every(id => clip(id).fontSize === 72))
            compare(clip(ids[0]).color, "#ffffff")
            compare(clip(ids[1]).color, "#ffe063")
            compare(clip(ids[0]).text, "第一句")
            compare(clip(ids[1]).text, "第二句")
            studio.undo()
            verify(ids.every(id => clip(id).fontSize === undefined))
            const bold = visibleControl("captionBold")
            verify(bold.mixed)
            mouseClick(bold)
            tryVerify(() => ids.every(id => clip(id).bold))
            mouseClick(input)
            input.forceActiveFocus()
            inspectorFixture.enterText(input, "共同文字")
            studio.goHome()
            wait(50)
            studio.openProject(project)
            tryVerify(() => ids.every(id => clip(id)?.text === "共同文字"))
            studio.undo()
            compare(clip(ids[0]).text, "第一句")
            compare(clip(ids[1]).text, "第二句")
            studio.goHome()
        }
    }
}
