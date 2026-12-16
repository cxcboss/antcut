import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "CommittedEditMotion"
        when: windowShown
        SignalSpy { id: edits; target: studio; signalName: "timelineEditCommitted" }
        function item(name) {
            const found = findChild(app.contentItem, name)
            verify(!!found, name)
            return found
        }
        function clip(id) { return (studio.project.clips || []).find(c => c.id === id) }
        function capture(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        function init() {
            studio.newProject("动作回归")
            studio.saveStyle({id:"plain", voicePreset:"system"})
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 15000)
            edits.clear()
            app.requestActivate()
            waitForPolish(app.contentItem)
        }
        function cleanup() { studio.goHome() }
        function verifyLanding(flight, block) {
            compare(flight.destination, block)
            waitForPolish(app.contentItem)
            const target = flight.bounds(block)
            verify(!!target)
            verify(Math.abs(flight.landing.x - target.x - target.width / 2) < 2)
            tryVerify(() => Math.abs(flight.landing.y - target.y - target.height / 2) < 2, 300)
        }
        function test_scrubTimelineAndPreview() {
            const viewport = item("timelineTrackScroll")
            const timeline = item("timelinePane")
            const from = Math.round(media.durationMs * 0.20 * timeline.scale)
            const to = Math.round(media.durationMs * 0.70 * timeline.scale)
            mousePress(viewport, from, 14)
            verify(media.scrubbing, "按下标尺后应进入拖动预览")
            mouseMove(viewport, to, 14, 25, Qt.LeftButton)
            verify(Math.abs(media.positionMs - to / timeline.scale) < 5)
            if (nativePlaybackAvailable) tryVerify(() => media.hoverPositionMs > 0)
            mouseRelease(viewport, to, 14)
            verify(!media.scrubbing)
            verify(Math.abs(media.positionMs - to / timeline.scale) < 5)

            const progress = item("previewProgress")
            mousePress(progress, progress.width * 0.7, progress.height / 2)
            verify(media.scrubbing, "按下预览进度条后应进入拖动预览")
            mouseMove(progress, progress.width * 0.3, progress.height / 2, 25, Qt.LeftButton)
            verify(Math.abs(media.positionMs / media.durationMs - 0.3) < 0.07)
            mouseRelease(progress, progress.width * 0.3, progress.height / 2)
            verify(!media.scrubbing)
            verify(Math.abs(media.positionMs / media.durationMs - 0.3) < 0.07)
        }
        function test_anchoredZoomAndEndSnap() {
            const timeline = item("timelinePane")
            const viewport = item("timelineTrackScroll")
            const first = studio.project.clips[0]
            const wasSnapping = timeline.snapping
            const wasMagnetic = timeline.magnetic
            try {
                timeline.magnetic = false
                timeline.snapping = true
                media.seek(400)
                const at = media.positionMs * timeline.scale - viewport.contentX
                mouseClick(item("zoomTimelineIn"))
                tryCompare(timeline, "zoom", 1.5)
                verify(Math.abs(media.positionMs * timeline.scale - viewport.contentX - at) < 1)
                timeline.changeZoom(1)
                const target = first.durationMs + 320
                studio.perform("addClip", {assetId: first.assetId, startMs: target + 500})
                studio.perform("addMarker", {atMs: target})
                waitForPolish(app.contentItem)
                const grip = item("timelineGrip-" + first.id)
                const guide = item("snapGuide-" + first.id)
                const pos = grip.mapToItem(viewport, 12, grip.height / 2)
                const x = pos.x + 320 * timeline.scale + 3
                mousePress(viewport, pos.x, pos.y)
                mouseMove(viewport, x, pos.y, 24, Qt.LeftButton)
                verify(guide.visible)
                verify(Math.abs(guide.x + 1 - target * timeline.scale) < 1)
                verify(Math.abs(grip.parent.x - 320 * timeline.scale) < 1)
                timeline.snapping = false
                verify(!guide.visible)
                timeline.snapping = true
                mouseRelease(viewport, x, pos.y)
                tryCompare(clip(first.id), "startMs", 320)
                verify(!guide.visible)
                studio.undo()
                compare(clip(first.id).startMs, 0)
            } finally {
                timeline.snapping = wasSnapping
                timeline.magnetic = wasMagnetic
            }
        }
        function test_dragCreateTrackAndMarkExport() {
            const first = studio.project.clips[0]
            const viewport = item("timelineTrackScroll")
            const timeline = item("timelinePane")
            timeline.magnetic = true
            compare(item("timelineLane-video").height, viewport.height - 24)
            studio.perform("addClip", {assetId: first.assetId, startMs: first.durationMs + 700})
            const second = studio.project.clips.find(c => c.id !== first.id)
            waitForPolish(app.contentItem)
            const grip = item("timelineGrip-" + first.id)
            const start = grip.mapToItem(viewport, 14, grip.height / 2)
            mousePress(viewport, start.x, start.y)
            mouseMove(viewport, start.x + 20, 19, 35, Qt.LeftButton)
            mouseRelease(viewport, start.x + 20, 19)
            tryVerify(() => !!clip(first.id).videoLane)
            compare(clip(second.id).startMs, 0)
            compare(viewport.contentX, 0)
            verify(item("timelineLane-video-" + clip(first.id).videoLane).y < item("timelineLane-video").y)

            const primary = item("timelineGrip-" + second.id)
            tryVerify(() => Math.abs(primary.mapToItem(viewport, 0, 0).x) < 1)
            const origin = primary.mapToItem(viewport, 14, primary.height / 2)
            mousePress(viewport, origin.x, origin.y, Qt.LeftButton, Qt.ShiftModifier)
            verify(timeline.rangeFrom >= 0, "按住 Shift 时没有开始框选")
            mouseMove(viewport, origin.x + 34, origin.y, 35, Qt.LeftButton)
            verify(timeline.rangeTo > timeline.rangeFrom, "框选没有跟随鼠标")
            mouseRelease(viewport, origin.x + 34, origin.y, Qt.LeftButton, Qt.ShiftModifier)
            tryVerify(() => studio.project.workRange?.outMs > studio.project.workRange?.inMs)
            mouseClick(viewport, origin.x + 15, origin.y, Qt.RightButton)
            const rangeMenu = timeline.exportRangeMenu
            tryCompare(rangeMenu, "opened", true)
            mouseClick(rangeMenu.itemAt(0))
            tryVerify(() => studio.project.exportSegments?.length === 1)
            compare(clip(second.id).startMs, 0)
            const exportButton = item("exportAction")
            mouseClick(exportButton)
            tryCompare(exportButton.segmentsMenu, "opened", true)
            keyClick(Qt.Key_Escape)

            studio.perform("addClip", {assetId: first.assetId, track: "audio", startMs: 0})
            const audio = studio.project.clips.find(c => c.track === "audio")
            const audioGrip = item("timelineGrip-" + audio.id)
            waitForPolish(app.contentItem)
            const audioStart = audioGrip.mapToItem(viewport, 13, audioGrip.height / 2)
            mousePress(viewport, audioStart.x, audioStart.y)
            mouseMove(viewport, audioStart.x + 8, 19, 35, Qt.LeftButton)
            mouseRelease(viewport, audioStart.x + 8, 19)
            tryVerify(() => clip(audio.id).track === "audio" && !!clip(audio.id).videoLane)
        }
        function test_addReadReplaceUndo() {
            studio.panel = "字幕"
            const insert = item("insertCaption")
            mouseClick(insert)
            const caption = clip(studio.selectedClipId)
            const captionFlight = item("captionResultFlight")
            verifyLanding(captionFlight, item("timelineClip-" + caption.id))
            compare(captionFlight.caption, "添加字幕")
            const readingTab = item("inspectorTab-朗读")
            waitForRendering(readingTab)
            mouseClick(readingTab)
            tryCompare(item("inspectorPane"),"activeTab","朗读")
            waitForPolish(app.contentItem)
            const generate = item("captionSpeechGenerate"), voiceFlight = item("voiceResultFlight")
            mouseClick(generate)
            compare(voiceFlight.destination, null)
            tryVerify(() => studio.project.clips.some(c => c.track === "voice"), 18000)
            const voice = studio.project.clips.find(c => c.track === "voice")
            const voiceId = String(voice.id), firstAsset = String(voice.assetId)
            const block = item("timelineClip-" + voice.id)
            verifyLanding(voiceFlight, block)
            compare(voiceFlight.caption, "生成配音")
            const source = voiceFlight.bounds(generate)
            if (source && voiceFlight.travelling) {
                verify(Math.abs(voiceFlight.origin.x - source.x - source.width / 2) < 2)
                verify(Math.abs(voiceFlight.origin.y - source.y - source.height / 2) < 2)
            }
            mouseClick(generate)
            tryVerify(() => clip(voiceId).assetId !== firstAsset, 18000, studio.error)
            verifyLanding(voiceFlight, block)
            compare(voiceFlight.caption, "替换配音")
            verify(item("timelinePane").resultText.includes("配音已替换"))
            studio.undo()
            compare(clip(voiceId).assetId, firstAsset)
            compare(voiceFlight.destination, null)
            compare(item("timelinePane").resultText, "")
        }
        function test_propertyMoveDelete() {
            const video = studio.project.clips[0]
            const block = item("timelineClip-" + video.id), timeline = item("timelinePane")
            mouseClick(block)
            const flight = item("clipPropertyFlight")
            item("scaleX").edited(125)
            compare(clip(video.id).scaleX, 1.25)
            compare(item("scaleXNumber").amount, 125)
            verifyLanding(flight, block)
            verify(timeline.resultText.includes("缩放 100% → 125%"), timeline.resultText)
            studio.undo()
            compare(flight.destination, null)
            compare(timeline.resultText, "")
            mouseClick(item("inspectorTab-音频"))
            item("volumeDb").edited(-6)
            verify(timeline.resultText.includes("音量 0 dB → -6 dB"), timeline.resultText)
            verify(Math.abs(item("volumeDbNumber").amount + 6) < .001)
            compare(flight.destination, block)
            const time = media.positionMs
            studio.perform("move", {clipId:video.id, startMs:500})
            compare(media.positionMs, time)
            compare(clip(video.id).startMs, 500)
            verify(timeline.resultText.includes("视频片段已移动"), timeline.resultText)
            tryCompare(block, "displayedStart", 500)
            timeline.remove()
            verify(!clip(video.id))
            verify(timeline.resultText.includes("视频片段已移除"), timeline.resultText)
            studio.undo()
            verify(!!clip(video.id))
            compare(timeline.resultText, "")
            studio.addCaption("字幕属性", 480)
            const caption = clip(studio.selectedClipId)
            item("captionFontSize").edited(24)
            verify(timeline.resultText.includes("字号") && timeline.resultText.includes("24px"), timeline.resultText)
            compare(clip(caption.id).fontSize, 24)
            const count = edits.count
            item("captionFontSize").edited(24)
            compare(edits.count, count)
            studio.perform("subtitle", {clipId:caption.id, fontSize:801})
            compare(edits.count, count)
            compare(clip(caption.id).fontSize, 24)
            studio.clearError()
            item("captionLayout").clicked()
            item("captionItalic").clicked()
            verify(clip(caption.id).italic && timeline.resultText.includes("斜体 关 → 开"), timeline.resultText)
            item("caption-letterSpacing").edited(3)
            compare(clip(caption.id).letterSpacing, 3)
            verify(timeline.resultText.includes("字间距 0px → 3px"), timeline.resultText)
            const original = "这是一条很长的字幕，需要看见具体改变的是最后几个字。"
            studio.perform("subtitle", {clipId:caption.id, text:original})
            studio.perform("subtitle", {clipId:caption.id, text:original.slice(0, -3) + "词。"})
            verify(timeline.resultText.includes("字幕文字") && timeline.resultText.includes("词"), timeline.resultText)
        }
        function test_offscreenAndDialog() {
            studio.addCaption("屏外字幕", 10000)
            const caption = clip(studio.selectedClipId), timeline = item("timelinePane")
            timeline.changeZoom(16)
            item("timelineTrackScroll").contentX = 0
            studio.perform("subtitle", {clipId:caption.id, fontSize:19})
            const flight = item("clipPropertyFlight")
            compare(flight.destination, timeline.trackHeading("subtitle"))
            compare(flight.travelling, false)
            app.showManager("编辑历史")
            tryCompare(flight, "destination", null)
            studio.perform("subtitle", {clipId:caption.id, fontSize:20})
            compare(flight.destination, null)
            app.closeManager()
        }
        function test_speechCompletesInAnotherProject() {
            const firstProject = String(studio.project.id)
            studio.addCaption("切换项目后将声音保存在原草稿。", 200)
            mouseClick(item("inspectorTab-朗读"))
            mouseClick(item("captionSpeechGenerate"))
            verify(studio.speakingClipIds.length > 0)
            studio.goHome()
            studio.newProject("另一个草稿")
            tryVerify(() => !studio.speakingClipIds.length, 18000)
            compare((studio.project.clips || []).length, 0)
            compare(item("voiceResultFlight").destination, null)
            compare(item("timelinePane").resultText, "")
            studio.openProject(firstProject)
            tryVerify(() => studio.project.clips.some(c => c.track === "voice"))
            compare(item("voiceResultFlight").destination, null)
        }
        function test_assistantStructureAndShield() {
            const shield = item("assistantEditShield"), timeline = item("timelinePane")
            const original = studio.project.clips[0].id
            studio.selectedClipId = original
            studio.send("在第1秒分割选中的视频")
            tryCompare(shield, "blocksInput", true)
            mouseClick(shield, 170, 150, Qt.RightButton)
            tryCompare(app.notification, "message", "AI 正在操作")
            const timelineBefore = media.positionMs
            const block = item("timelineClip-" + original)
            mouseClick(block, 12, 12)
            compare(media.positionMs, timelineBefore)
            tryVerify(() => edits.signalArguments.some(args => args[1] === "split" && args[3]), 5000)
            verify(item("timelineEditMark-video").visible)
            wait(75)
            capture("AI-分割与遮罩")
            compare(studio.project.clips.length, 2)
            const latter = studio.project.clips.find(c => c.startMs === 1000).id
            tryCompare(shield, "succeeded", true)
            capture("AI-操作成功完成")
            // The success badge can finish its animation while the user edits again.
            compare(shield.blocksInput, false)
            const restored = timeline.clipItem(original)
            mouseClick(restored, 12, restored.height / 2)
            compare(studio.selectedClipId, original)

            studio.selectedClipId = latter
            studio.send("将选中的视频移动到2秒")
            tryVerify(() => clip(latter).startMs === 2000, 5000)
            if (!Ant.Theme.reduceMotion) verify(item("timelineMoveOrigin-" + latter).visible)
            tryCompare(shield, "blocksInput", false, 5000)
            studio.send("删除选中的视频片段")
            tryVerify(() => !clip(latter), 5000)
            verify(item("timelineEditMark-video").visible)
            tryCompare(shield, "blocksInput", false, 5000)
            tryCompare(shield, "succeeded", false, 1600)
        }
        function test_cornerProgressAndInterruptConfirmation() {
            const pid = studio.project.id
            const jobId = "interrupt-shield-fixture"
            const shield = item("assistantEditShield")
            const fullscreen = item("playerFullscreen")
            const player = item("playerPane")
            const timeline = item("timelinePane")
            const beforePlayer = player.mapToItem(shield, 0, 0, player.width, player.height)
            const beforeTimeline = timeline.mapToItem(shield, 0, 0, timeline.width, timeline.height)
            mouseMove(fullscreen, fullscreen.width / 2, fullscreen.height / 2)
            tryCompare(fullscreen, "hovered", true)
            inspectorFixture.setEditJobStatus(jobId, pid, "running", .38)
            try {
                tryCompare(shield, "blocksInput", true)
                const panel = item("assistantEditStatus")
                verify(panel.width <= 310 && panel.height <= 42 && panel.y < 6)
                verify(panel.x + panel.width >= shield.width - 12)
                compare(player.mapToItem(shield, 0, 0, player.width, player.height), beforePlayer)
                compare(timeline.mapToItem(shield, 0, 0, timeline.width, timeline.height), beforeTimeline)
                const canvas = item("playerPreviewCanvas")
                verify(panel.y + panel.height <= canvas.mapToItem(shield, 0, 0).y + 1)
                const shade = item("assistantEditShade")
                tryVerify(() => shade.opacity > .20 && shade.opacity < .45)
                const title = item("assistantStageTitle")
                const before = media.positionMs
                inspectorFixture.setEditJobStatus(jobId, pid, "running", .23, "analyze")
                tryCompare(title, "text", "正在分析画面")
                verify(!findChild(shield, "visualAnalysisScan"))
                inspectorFixture.setEditJobStatus(jobId, pid, "running", .71, "expertReview")
                tryCompare(title, "text", "正在审片")
                compare(media.positionMs, before)
                mouseMove(fullscreen, fullscreen.width / 2 + 1, fullscreen.height / 2)
                tryCompare(fullscreen, "hovered", false)
                verify(!app.notification.visible || app.notification.message !== "AI 正在操作")
                mouseClick(fullscreen)
                tryCompare(app.notification, "message", "AI 正在操作")
                verify(app.notification.y > panel.mapToItem(app.contentItem, 0, panel.height).y)
                verify(!item("fullscreenPreview").visible)
                tryVerify(() => !app.notification.visible || app.notification.message !== "AI 正在操作", 2000)
                const stop = item("assistantInterrupt")
                const dialog = shield.interruptConfirmation
                verify(!!dialog)
                mouseClick(stop)
                tryCompare(dialog, "visible", true)
                verify(studio.busy, "打开提示时仍在运行")
                const cancel = findChild(dialog.footer, "assistantContinueEditing")
                verify(!!cancel)
                mouseClick(cancel)
                tryCompare(dialog, "visible", false)
                verify(studio.busy, "取消确认后仍在运行")
                mouseMove(shield, 130, 25)
                verify(!app.notification.visible || app.notification.message !== "AI 正在操作")
                capture("AI-右上角进度")
                mouseClick(stop)
                tryCompare(dialog, "visible", true)
                const confirm = findChild(dialog.footer, "confirmAssistantInterrupt")
                verify(!!confirm)
                mouseClick(confirm)
                tryCompare(dialog, "visible", false)
                tryVerify(() => !studio.busy)
                tryCompare(shield, "blocksInput", false)
                compare(player.mapToItem(shield, 0, 0, player.width, player.height), beforePlayer)
                compare(timeline.mapToItem(shield, 0, 0, timeline.width, timeline.height), beforeTimeline)
            } finally {
                inspectorFixture.setEditJobStatus(jobId, pid, "")
            }
        }
        function test_pinchPreviewAndMenu() {
            const timeline = item("timelinePane")
            const viewport = item("timelineTrackScroll")
            timeline.changeZoom(2)
            const zoom = timeline.zoom
            const x = viewport.width * .6
            const at = (viewport.contentX + x) / timeline.scale
            inspectorFixture.pinch(viewport, .35)
            tryVerify(() => timeline.zoom > zoom)
            verify(Math.abs((viewport.contentX + x) / timeline.scale - at) < 5)
            inspectorFixture.pinch(viewport, -.2)
            verify(timeline.zoom < zoom * 1.35)

            studio.perform("resize", {width:1920, height:1080, fps:25})
            const quality = item("previewQuality")
            quality.activated(0)
            compare(studio.previewQuality, "480")
            media.seek(480)
            if (nativePlaybackAvailable)
                tryVerify(() => inspectorFixture.previewWidth() === 854, 5000, studio.error)
            quality.activated(1)
            media.seek(480)
            compare(studio.previewQuality, "720")
            if (nativePlaybackAvailable)
                tryVerify(() => inspectorFixture.previewWidth() === 1280, 5000, studio.error)
            quality.activated(2)
            media.seek(480)
            compare(studio.previewQuality, "original")
            if (nativePlaybackAvailable)
                tryVerify(() => inspectorFixture.previewWidth() === 1920, 5000, studio.error)
            quality.activated(1)
            timeline.changeZoom(1)

            const original = studio.project.clips[0]
            const clipItem = item("timelineClip-" + original.id)
            mouseClick(clipItem, 15, 10, Qt.RightButton)
            const menu = findChild(app, "timelineClipMenu")
            verify(!!menu)
            tryCompare(menu, "visible", true)
            const vocals = Array.from({length: menu.count}, (_, index) => menu.itemAt(index))
                .find(action => action?.objectName === "keepVocalsItem")
            verify(!!vocals)
            verify(vocals.enabled)
            mouseMove(vocals, 30, 13)
            tryCompare(vocals, "hovered", true)
            capture("轨道右键人声分离")
            menu.close()
        }
        function test_captionStyleAll() {
            studio.addCaption("甲字幕", 0)
            const first = studio.selectedClipId
            studio.addCaption("乙字幕", 900)
            const second = studio.selectedClipId
            const prior = clip(second)
            studio.selectedClipId = first
            compare(prior.outlineEnabled, true)
            compare(prior.outlineColor, "#000000")
            compare(prior.color, "#ffffff")
            compare(prior.backplate, false)
            item("captionOutlineWidth").edited(5)
            item("captionOutlineJoin").activated(2)
            item("captionBackplate").clicked()
            item("captionBackplateOpacity").edited(34)
            studio.perform("subtitle", {clipId:first, outlineColor:"#ff00ff", backplateColor:"#112244"})
            item("captionApplyAll").clicked()
            media.seek(420)
            wait(180)
            capture("字幕描边与底板")
            compare(clip(second).outlineEnabled, true)
            compare(clip(second).outlineWidth, 5)
            compare(clip(second).outlineJoin, "bevel")
            compare(clip(second).outlineColor, "#ff00ff")
            compare(clip(second).backplateColor, "#112244")
            compare(clip(second).backplateOpacity, .34)
            compare(clip(second).text, prior.text)
            compare(clip(second).startMs, prior.startMs)
            compare(clip(second).durationMs, prior.durationMs)
            studio.undo()
            compare(clip(second).outlineWidth, prior.outlineWidth)
            compare(clip(second).outlineJoin, prior.outlineJoin)
            compare(clip(second).backplate, false)
        }
        function test_assistantNarrationAndCaption() {
            const pid = String(studio.project.id)
            studio.send("开头旁白说「请听这句话」，并添加对应字幕。")
            tryVerify(() => edits.count > 0 || studio.jobs.some(j => j.projectId === pid &&
                      ["failed", "completed", "paused"].includes(j.status)), 22000)
            const action = edits.signalArguments.find(args => args[1] === "voiceClip")
            verify(!!action, JSON.stringify(studio.jobs.map(j => [j.status, j.phase, j.error])) + " " + studio.error)
            compare(action[0], pid)
            compare(action[3], true)
            const voice = action[4].find(c => c.track === "voice"), caption = action[4].find(c => c.track === "subtitle")
            verify(!!voice && !!caption, "配音和同步字幕应来自同一次保存")
            compare(clip(voice.id).pairId, clip(caption.id).pairId)
            const timeline = item("timelinePane"), sound = item("voiceResultFlight"), text = item("captionResultFlight")
            verifyLanding(sound, timeline.clipItem(voice.id))
            tryCompare(text, "destination", timeline.clipItem(caption.id), 1300)
            compare(text.caption, "同步字幕")
            tryVerify(() => !studio.busy, 22000, studio.error)
            studio.undoRound()
            verify(!clip(voice.id) && !clip(caption.id))
            compare(text.destination, null)
        }
    }
}
