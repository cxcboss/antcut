import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "PreviewModes"
        when: windowShown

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
            const rating = item("douyinLike")
            mouseClick(rating)
            compare(rating.active, true)
            mouseClick(rating)
            compare(rating.active, false)
            const save = item("douyinSave")
            mouseClick(save)
            compare(save.active, true)
            mouseClick(item("douyinShare"))
            tryCompare(item("douyinSimulationNotice"), "visible", true)
            tryCompare(item("douyinSimulationNotice"), "visible", false, 2000)
            mouseClick(item("douyinSafeAreaToggle"))
            tryCompare(item("douyinSafeArea"), "visible", true)
            capture("抖音预览-横屏素材")
            mouseClick(item("douyinClose"))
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
    }
}
