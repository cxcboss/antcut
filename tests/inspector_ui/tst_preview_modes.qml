import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "PreviewModes"
        when: windowShown
        SignalSpy { id: binChanges; signalName: "filteredIdsChanged" }

        function item(name) {
            const dialog = findChild(app, "douyinPreviewDialog")
            const found = findChild(app.contentItem, name) || (dialog ? findChild(dialog, name) : null)
            verify(!!found, name)
            return found
        }
        function capture(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        function init() {
            studio.newProject("预览回归")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => media.durationMs > 1000, 10000)
            media.seek(400)
            app.requestActivate()
            waitForPolish(app.contentItem)
            wait(25)
            if (nativePlaybackAvailable) tryVerify(() => inspectorFixture.previewWidth() > 0, 5000)
        }
        function cleanup() { studio.goHome() }

        function test_importedMaterialCategories() {
            const bin = item("assetBin")
            const files = [fixtureFiles[2], fixtureFiles[3], inspectorFixture.referenceFixture(false)]
            studio.importBinUrls(files)
            tryCompare(bin, "count", 4, 10000)
            const recording = Object.assign({}, studio.assets.find(a => a.kind === "audio"))
            studio.undo()
            tryCompare(bin, "count", 1)

            studio.perform("voiceClip", {asset: recording, startMs: 0, durationMs: 800, caption: true, text: "配音回归"})
            verify(studio.project.clips.some(c => c.track === "voice"), studio.error)
            verify(studio.project.clips.some(c => c.track === "subtitle" && c.text === "配音回归"))
            compare(studio.assets.length, 2)
            compare(studio.assetCount, 1)
            const binTab = name => item("assetCategory-" + name)
            inspectorFixture.startLogFolderCheck()
            try {
                mouseClick(binTab("audio"))
                tryCompare(bin, "count", 0)
                verify(inspectorFixture.projectLogContains("media.bin_category_changed", "category", "audio"))
            } finally { inspectorFixture.stopLogFolderCheck() }
            studio.importBinUrls(files)
            tryCompare(bin, "count", 1, 10000)
            compare(bin.model.get(0).assetKey, recording.id)
            compare(studio.assetCount, 4)
            compare(studio.assets.length, 4)
            compare(studio.project.clips.length, 3)
            for (const kind of ["image", "video"]) {
                mouseClick(binTab(kind))
                tryCompare(bin, "count", 1)
                compare(studio.assetById(bin.model.get(0).assetKey).kind, kind)
            }
            const search = item("assetBinSearch")
            search.text = recording.name
            tryCompare(bin, "count", 0)
            mouseClick(binTab("audio"))
            tryCompare(bin, "count", 1)
            search.clear()
            mouseClick(binTab("all"))
            tryCompare(bin, "count", 4)
            const projectId = studio.project.id
            studio.goHome()
            studio.openProject(projectId)
            tryCompare(item("assetBin"), "count", 4)
            studio.undo()
            tryCompare(item("assetBin"), "count", 1)
            verify(studio.project.clips.some(c => c.track === "voice" && c.assetId === recording.id))
            studio.redo()
            tryCompare(item("assetBin"), "count", 4)
        }

        function test_batchImportKeepsBinScrollable() {
            const total = 48
            studio.importBinUrls(inspectorFixture.binImages(total))
            const bin = item("assetBin")
            tryCompare(bin, "count", total + 1, 16000)
            compare(studio.project.clips.length, 1)
            const firstId = bin.model.get(0).assetKey
            bin.positionViewAtEnd()
            const last = item("assetTile-" + studio.assets[studio.assets.length - 1].id)
            tryVerify(() => last.mapToItem(bin, 0, 0).y < bin.height)
            let materialized = 0
            for (let i = 0; i < bin.count; ++i) {
                verify(bin.model.get(i).assetPayload === undefined)
                if (bin.itemAtIndex(i)) ++materialized
            }
            verify(materialized < total / 2, "只为视口及附近的素材创建卡片")
            mouseClick(last, last.width / 2, 20)
            tryCompare(item("playerPane"), "sourceAssetId", studio.assets[studio.assets.length - 1].id)
            tryCompare(item("assetSkimFrame"), "decodedPositionMs", 0)
            binChanges.target = bin
            binChanges.clear()
            const revision = studio.project.revision
            const y = bin.contentY
            studio.perform("addMarker", {atMs: 400})
            verify(studio.project.revision > revision)
            compare(binChanges.count, 0)
            compare(bin.contentY, y)
            compare(item("editingWorkspace").snapshots, null)
            binChanges.target = null
            const search = item("assetBinSearch")
            search.text = "素材-17"
            tryCompare(bin, "count", 1)
            tryVerify(() => bin.itemAtIndex(0)?.modelData.name === "批量素材-17.png")
            search.clear()
            tryCompare(bin, "count", total + 1)
            compare(bin.model.get(0).assetKey, firstId)
            bin.positionViewAtBeginning()
            tryCompare(bin, "atYBeginning", true)
            compare(media.positionMs, 400)
        }

        function test_binSkimsAndPinsWithoutMovingPlayhead() {
            studio.importBinUrls([fixtureFiles[1]])
            tryVerify(() => studio.assets.length === 2, 8000)
            const asset = studio.assets.find(a => a.name !== studio.assets[0].name)
            compare(studio.project.clips.length, 1)
            const tile = item("assetTile-" + asset.id)
            const stage = item("playerPane")
            mouseMove(tile, tile.width * .25, 20)
            tryCompare(stage, "sourceAssetId", asset.id)
            const first = stage.sourcePositionMs
            mouseMove(tile, tile.width * .80, 20)
            tryVerify(() => stage.sourcePositionMs > first + 500)
            const skim = item("assetSkimFrame")
            tryVerify(() => skim.decodedPositionMs > first + 500, 5000)
            mouseMove(stage, 10, 10)
            tryCompare(stage, "sourceAssetId", "")
            mouseClick(tile, tile.width / 2, 20)
            mouseMove(stage, 10, 10)
            tryCompare(stage, "sourceAssetId", asset.id)
            mouseDoubleClickSequence(item("playerPreviewCanvas"), 35, 35)
            verify(!item("fullscreenPreview").visible)
            compare(stage.sourceAssetId, asset.id)
            mouseClick(item("returnToTimelinePreview"))
            compare(stage.sourceAssetId, "")
            compare(media.positionMs, 400)
            compare(studio.project.clips.length, 1)
        }

        function test_doubleClickPreview() {
            const canvas = item("playerPreviewCanvas")
            const full = item("fullscreenPreview")
            inspectorFixture.startLogFolderCheck()
            try {
                mouseDoubleClickSequence(canvas, 30, 30)
                tryCompare(full, "visible", true)
                verify(inspectorFixture.projectLogContains("editor.preview_mode", "result", "fullscreen"))
                mouseDoubleClickSequence(full, 30, 30)
                tryCompare(full, "visible", false)
                verify(inspectorFixture.projectLogContains("editor.preview_mode", "result", "workspace"))
                compare(media.positionMs, 400)
                verify(canvas.visible)
            } finally {
                inspectorFixture.stopLogFolderCheck()
            }
        }
        function test_fullscreenControlsAndExit() {
            mouseClick(item("playerFullscreen"))
            const stage = item("fullscreenPreview")
            const bar = item("fullscreenControls")
            compare(bar.visible, false)
            mouseClick(stage, 28, 28)
            tryCompare(bar, "visible", true)
            const slider = item("fullscreenProgress")
            mousePress(slider, slider.width / 2, slider.height / 2)
            wait(900)
            compare(bar.visible, true)
            mouseRelease(slider, slider.width / 2, slider.height / 2)
            mouseClick(slider, slider.width * .6, slider.height / 2)
            verify(media.positionMs > 400)
            const position = media.positionMs
            capture("全屏-悬浮控件")
            mouseMove(stage, 28, 28)
            tryCompare(bar, "visible", false, 1300)
            capture("全屏-隐藏控件")
            mouseDoubleClickSequence(stage, 28, 28)
            tryCompare(stage, "visible", false)
            compare(media.positionMs, position)
            mouseClick(item("playerFullscreen"))
            keyClick(Qt.Key_Escape)
            tryCompare(stage, "visible", false)
        }

        function test_phoneLayoutAndLocalInteractions() {
            mouseClick(item("douyinPreviewAction"))
            const phone = item("douyinPhone")
            tryCompare(phone, "visible", true)
            verify(Math.abs(phone.width / phone.height - 9 / 19.5) < .01)
            const landscape = item("douyinLandscape")
            tryCompare(landscape, "visible", true)
            mouseClick(landscape)
            verify(phone.width > phone.height)
            capture("抖音预览-横屏观看")
            mouseClick(item("douyinPortrait"))
            verify(phone.width < phone.height)
            const rail = item("douyinActionRail")
            const actions = ["douyinFollow", "douyinLike", "douyinComment", "douyinSave", "douyinShare"].map(item)
            verify(actions.every(action => action.visible && action.parent === rail))
            tryVerify(() => actions[4].y > 0)
            for (let index = 1; index < actions.length; ++index) {
                verify(actions[index].y > actions[index - 1].y)
                compare(actions[index].width, actions[0].width)
            }
            const railX = rail.mapToItem(phone, rail.width / 2, 0).x / phone.width
            verify(railX > .88 && railX < .95)
            const backgroundId = app.showNotice("后台错误待查看", "error", 3300)
            verify(!app.notification.visible)
            const follow = item("douyinFollow")
            mouseClick(follow)
            compare(follow.checked, true)
            compare(follow.text, "已关注")
            mouseClick(follow)
            compare(follow.checked, false)
            compare(follow.text, "关注")
            const rating = item("douyinLike")
            mouseClick(rating)
            compare(rating.active, true)
            mouseClick(rating)
            compare(rating.active, false)
            const save = item("douyinSave")
            mouseClick(save)
            compare(save.active, true)
            mouseClick(item("douyinShare"))
            tryCompare(app.notification, "visible", true)
            compare(app.notification.message, "转发预览")
            compare(app.notification.objectName, "douyinActionNotification")
            compare(app.workspaceNotification.message,"后台错误待查看")
            compare(app.workspaceNotification.visible,false)
            const feedback = app.notification
            const close = item("douyinClose")
            const closeX = close.mapToItem(null,0,0).x
            verify(feedback.mapToItem(null,0,0).x+feedback.width <= closeX)
            capture("抖音-局部分享反馈")
            tryCompare(app.notification, "visible", false, 2200)
            // The paused workspace error has not been overwritten or shown.
            compare(app.notification.message,"后台错误待查看")
            mouseClick(item("douyinShare"))
            tryCompare(app.notification, "visible", true)
            mouseClick(findChild(app.notification.contentItem, "dismissNotification"))
            tryCompare(app.notification, "visible", false)
            verify(phone.visible)
            mouseClick(item("douyinComment"))
            tryCompare(app.notification,"visible",true)
            compare(app.notification.message,"评论预览")
            mouseClick(findChild(app.notification.contentItem,"dismissNotification"))
            tryCompare(app.notification,"visible",false)
            compare(app.notification.message,"后台错误待查看")
            mouseClick(item("douyinSafeAreaToggle"))
            tryCompare(item("douyinSafeArea"), "visible", true)
            capture("抖音预览-横屏素材")
            mouseClick(item("douyinClose"))
            tryCompare(app.notification,"visible",true)
            compare(app.notification.message,"后台错误待查看")
            app.dismissNotice(backgroundId)
            tryCompare(app.notification,"visible",false)
            studio.newProject("预览回归 · 竖屏")
            studio.importUrls([portraitPreviewFixture])
            tryCompare(studio.project, "width", 144, 8000)
            media.seek(400)
            if (nativePlaybackAvailable) tryVerify(() => inspectorFixture.previewWidth() > 0, 5000)
            mouseClick(item("douyinPreviewAction"))
            tryCompare(landscape, "visible", false)
            capture("抖音预览-竖屏素材")
            mouseClick(item("douyinClose"))
            compare(media.positionMs, 400)
        }
        function test_previewLocalFeedbackNarrow() {
            const oldW=app.width,oldH=app.height
            let backgroundId=0
            try {
                app.width=950;app.height=640
                tryCompare(app,"width",950)
                waitForPolish(app.contentItem);wait(50)
                mouseClick(item("douyinPreviewAction"))
                const phone=item("douyinPhone")
                tryCompare(phone,"visible",true)
                backgroundId=app.showNotice("窄窗后台错误","error",3300)
                compare(app.workspaceNotification.visible,false)
                const share=item("douyinShare")
                tryVerify(()=>share.visible&&share.y>0)
                mouseClick(share)
                tryCompare(app.notification,"visible",true)
                compare(app.notification.message,"转发预览")
                verify(app.notification.width>160)
                const local=app.notification
                const close=item("douyinClose")
                verify(local.mapToItem(null,0,0).x+local.width <= close.mapToItem(null,0,0).x)
                compare(app.workspaceNotification.message,"窄窗后台错误")
                compare(app.workspaceNotification.visible,false)
                capture("抖音-窄窗局部反馈")
                mouseClick(close)
                tryCompare(app.workspaceNotification,"visible",true)
                compare(app.workspaceNotification.message,"窄窗后台错误")
                app.dismissNotice(backgroundId)
            } finally {
                if(backgroundId)app.dismissNotice(backgroundId)
                app.width=oldW;app.height=oldH;waitForPolish(app.contentItem)
            }
        }
    }
}
