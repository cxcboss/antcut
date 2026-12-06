import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }

    TestCase {
        name: "TimelineTranscription"
        when: windowShown

        function init() {
            studio.newProject("片段生成字幕回归")
            app.requestActivate()
        }

        function cleanup() {
            studio.goHome()
            studio.clearError()
        }

        function clipOn(track, hasAudio) {
            return studio.project.clips.find(clip => clip.track === track && studio.assets.some(asset =>
                asset.id === clip.assetId && asset.hasAudio === hasAudio))
        }

        function menuFor(clip) {
            const findClip = () => findChild(app.contentItem, "timelineClip-" + clip.id)
            tryVerify(() => !!findClip() && findClip().visible)
            const block = findClip()
            waitForPolish(app.contentItem)
            mouseClick(block, Math.min(block.width / 2, 18), block.height / 2, Qt.RightButton)
            tryCompare(studio, "selectedClipId", clip.id)
            const menu = findChild(app, "timelineClipMenu")
            verify(!!menu)
            tryCompare(menu, "visible", true)
            const action = Array.from({length: menu.count}, (_, index) => menu.itemAt(index))
                .find(entry => entry?.objectName === "generateCaptionsItem")
            verify(!!action && action.visible)
            return {menu, action}
        }

        function capture(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }

        function test_clipContextMenus() {
            studio.importUrls([fixtureFiles[0], fixtureFiles[1], fixtureFiles[3]])
            tryVerify(() => studio.project.clips.length === 3, 10000)
            const withSound = menuFor(clipOn("video", true))
            compare(withSound.action.enabled, true)
            capture("片段生成字幕-视频右键菜单")
            withSound.menu.close()
            tryCompare(withSound.menu, "visible", false)

            const withoutSound = menuFor(clipOn("video", false))
            compare(withoutSound.action.enabled, false)
            withoutSound.menu.close()
            tryCompare(withoutSound.menu, "visible", false)

            const audio = clipOn("audio", true)
            const audioMenu = menuFor(audio)
            compare(audioMenu.action.enabled, true)
            mouseClick(audioMenu.action)
            tryVerify(() => !!studio.transcriptionTasks[audio.id])
            const state = studio.transcriptionTasks[audio.id].state
            verify(["running", "failed"].includes(state))
            if (state === "running") {
                const cancel = findChild(app.contentItem, "cancelCaptionRecognition")
                tryCompare(cancel, "visible", true)
                mouseClick(cancel)
                tryVerify(() => studio.transcriptionTasks[audio.id].state === "cancelled")
            }
        }

        function test_oneClickVideoAndNarration() {
            if (!String(spokenVideoFixture)) skip("需要包含口播的语音样本")
            studio.importUrls([spokenVideoFixture])
            tryVerify(() => studio.project.clips.length === 1, 10000)
            const video = studio.project.clips[0]
            const voiceAt = video.durationMs + 1500
            studio.perform("addClip", {assetId: video.assetId, track: "voice", startMs: voiceAt,
                                      inMs: 0, durationMs: video.durationMs})
            const voice = studio.project.clips.find(c => c.track === "voice")
            verify(!!voice, studio.error)
            studio.selectedClipId = ""
            mouseClick(findChild(app.contentItem, "binTab-字幕"))
            const button = findChild(app.contentItem, "generateTimelineCaptions")
            tryCompare(button, "visible", true)
            mouseClick(button)
            tryVerify(() => !!studio.transcriptionTasks["@timeline"])
            tryVerify(() => studio.transcriptionTasks["@timeline"].state !== "running", 90000)
            const task = studio.transcriptionTasks["@timeline"]
            compare(task.state, "succeeded", task.message)
            for (const source of [video, voice]) {
                const captions = studio.project.clips.filter(c => c.transcribedFrom === source.id)
                verify(captions.length > 0, source.track)
                for (const c of captions) {
                    verify(c.text.trim().length > 0 && c.durationMs > 0)
                    verify(c.startMs >= source.startMs && c.startMs + c.durationMs <= source.startMs + source.durationMs)
                }
            }
            studio.undo()
            compare(studio.project.clips.length, 2)
            studio.redo()
            verify(studio.project.clips.length > 2)
        }

        function test_realWhisperFromContextMenu() {
            if (typeof asrPreviewFixture === "undefined" || !String(asrPreviewFixture))
                skip("Set ANTCUT_ASR_UI_SAMPLE to a local spoken-audio fixture for real-model verification")
            studio.importUrls([asrPreviewFixture])
            tryVerify(() => studio.project.clips.length === 1, 10000)
            const clip = studio.project.clips[0]
            const command = menuFor(clip)
            compare(command.action.enabled, true)
            mouseClick(command.action)
            tryVerify(() => !!studio.transcriptionTasks[clip.id])
            tryVerify(() => studio.transcriptionTasks[clip.id].state !== "running", 60000)
            const task = studio.transcriptionTasks[clip.id]
            compare(task.state, "succeeded", task.message)
            const caption = studio.project.clips.find(item => item.transcribedFrom === clip.id)
            verify(!!caption && caption.text.length > 0)
            media.seek(caption.startMs + Math.round(caption.durationMs / 2))
            studio.selectedClipId = caption.id
            capture("片段生成字幕-识别结果")
        }
    }
}
