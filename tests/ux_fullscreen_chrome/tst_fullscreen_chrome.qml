import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id:app; visible:true; width:1370; height:850 }
    TestCase {
        name:"FullscreenSharedChrome"
        when:windowShown
        Component {
            id: disabledProbe
            Item {
                anchors.fill:parent;z:100
                property alias probe: button
                // Own the fixture hit area, including disabled-button clicks;
                // do not let a test's disabled click reach the real workbench.
                MouseArea { anchors.fill:parent }
                Ant.ActionButton {
                    id:button
                    width:32;height:32;x:24;y:24
                    darkOverlay:true;plain:true;glyph:"editPlay"
                    enabled:false
                    property int actions:0
                    onClicked:actions++
                }
            }
        }
        function item(name,parent=app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name)
            return findChild(parent,name)
        }
        function snapshot(id){return JSON.stringify(inspectorFixture.journeySavedProject(id).clips)}
        function capture(name){if(captureDirectory)grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")}
        function test_editorPausedTimecodeContract() {
            if (Qt.platform.os !== "windows") skip("Windows paused composition contract")
            studio.newProject("Paused timecode synthetic")
            try {
                studio.importUrls([fixtureFiles[0]])
                tryVerify(()=>studio.project.clips.length===1&&media.durationMs>1800,15000)
                const code=item("previewTimecode"),slider=item("previewProgress")
                mouseMove(slider,slider.width*.75,slider.height/2)
                media.seek(400)
                tryVerify(()=>code.frameMs===400&&!code.awaitingFrame,10000)
                const previous=code.shownTime
                media.seek(1720) // No event turn: the latest decoder cannot have committed.
                compare(media.positionMs,1720)
                compare(slider.value,1720)
                compare(code.frameMs,400)
                compare(code.shownTime,previous)
                verify(code.awaitingFrame&&code.text.endsWith("画面待更新"))
                tryVerify(()=>code.frameMs===1720&&!code.awaitingFrame,10000)
                compare(code.shownTime,app.formatTimecode(1720))
                verify(!code.text.endsWith("画面待更新"))
            } finally {studio.goHome()}
        }
        function test_fullscreenActualInputAndSharedStates() {
            studio.newProject("Fullscreen synthetic chrome")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(()=>studio.project.clips.length===1&&!media.preparingTimeline&&media.durationMs>1000,15000)
            const pid=studio.project.id, before=snapshot(pid)
            // As in PreviewModes, activate the actual offscreen test window
            // before asserting keyboard focus on its toolbar control.
            app.requestActivate();waitForPolish(app.contentItem);wait(25)
            const action=item("playerFullscreen")
            action.forceActiveFocus()
            try {tryCompare(action,"activeFocus",true)} finally {if(!action.activeFocus)capture("fullscreen-initial-focus-failure")}
            mouseClick(action)
            const stage=item("fullscreenPreview"),bar=item("fullscreenControls"),play=item("fullscreenPlay")
            tryCompare(stage,"visible",true)
            compare(bar.visible,false,"controls are hidden on entering")
            verify(play.darkOverlay&&play.plain&&play.hint==="","shared overlay variant, no extra tooltip")
            compare(bar.height,48);compare(bar.radius,14)
            compare(play.width,32);verify(play.height>=32)
            compare(bar.color,Ant.Theme.previewFullscreenChrome)
            compare(bar.border.color,Ant.Theme.previewFullscreenBorder)
            verify(Math.abs(bar.x+(bar.width-stage.width)/2)<1,"controls bottom centered")
            verify(Math.abs(stage.height-bar.y-bar.height-24)<1,"bottom margin 24")
            // Move-only event must reveal; no direct invocation of revealControls.
            mouseMove(stage,48,48)
            tryCompare(bar,"visible",true)
            const originalMode=Ant.Theme.mode
            try {
                Ant.Theme.mode="light";waitForPolish(app.contentItem)
                compare(bar.color,Ant.Theme.previewFullscreenChrome)
                Ant.Theme.mode="dark";waitForPolish(app.contentItem)
                compare(bar.color,Ant.Theme.previewFullscreenChrome)
            } finally {Ant.Theme.mode=originalMode}
            mouseMove(play,play.width/2,play.height/2)
            tryCompare(play,"hovered",true)
            compare(play.background.color,Ant.Theme.previewControlHover)
            play.forceActiveFocus();tryCompare(play,"activeFocus",true)
            // Preserve actual Qt down/release input and shared hit rectangle.
            const bounds=[play.width,play.height]
            mousePress(play,play.width/2,play.height/2)
            tryCompare(play,"down",true)
            compare(play.background.color,Ant.Theme.previewControlPressed)
            const expected=studio.reduceMotion?1:.97
            tryVerify(()=>Math.abs(play.pressScale-expected)<.005,300,"shared press scale/reduced motion")
            compare(play.width,bounds[0]);compare(play.height,bounds[1])
            mouseRelease(play,play.width/2,play.height/2)
            tryCompare(play,"down",false);tryCompare(media,"playing",true)
            tryCompare(play,"glyph","editPause")
            tryVerify(()=>Math.abs(play.pressScale-1)<.005,300)
            mouseClick(play);tryCompare(media,"playing",false)
            tryCompare(play,"glyph","editPlay")
            console.info("FULLSCREEN_SHARED_ACTUAL_PLAY_PAUSE",true,"reducedMotion",studio.reduceMotion)
            // Keep bar present while interacting with playback progress.
            const slider=item("fullscreenProgress")
            if (Qt.platform.os === "windows") {
                const status=item("fullscreenFrameStatus")
                media.seek(400)
                tryVerify(()=>status.frameMs===400&&!status.awaitingFrame,10000)
                compare(status.opacity,0)
                const width=slider.width
                media.seek(1680)
                compare(slider.value,1680)
                compare(status.frameMs,400)
                compare(status.opacity,1)
                compare(status.text,"画面待更新")
                compare(slider.width,width)
                tryVerify(()=>status.frameMs===1680&&!status.awaitingFrame,10000)
                compare(status.opacity,0)
                compare(slider.width,width)
                mouseMove(stage,41,48)
                tryCompare(bar,"visible",true)
            }
            mousePress(slider,slider.width/2,slider.height/2)
            wait(900);compare(bar.visible,true)
            mouseRelease(slider,slider.width/2,slider.height/2)
            const parked=media.positionMs
            mouseMove(stage,48,48)
            wait(100);compare(bar.visible,true)
            tryCompare(bar,"visible",false,1400)
            capture("fullscreen-hidden-shared")
            mouseMove(stage,84,84);tryCompare(bar,"visible",true)
            capture("fullscreen-overlay-shared")
            mouseDoubleClickSequence(stage,84,84)
            tryCompare(stage,"visible",false);compare(media.positionMs,parked)
            compare(snapshot(pid),before)
            // Keyboard dismissal uses the existing FocusScope and restores
            // previously active action; no physical OS focus claim.
            action.forceActiveFocus();mouseClick(action);tryCompare(stage,"visible",true)
            keyClick(Qt.Key_Escape);tryCompare(stage,"visible",false)
            tryCompare(action,"activeFocus",true)
            compare(snapshot(pid),before)
            studio.goHome()
        }
        function test_disabledOverlayAndNormalSharedContract() {
            const overlay=createTemporaryObject(disabledProbe,app.contentItem)
            verify(!!overlay)
            const fixture=overlay.probe
            verify(!!fixture)
            compare(fixture.opacity,.42);compare(fixture.hoverEnabled,false)
            mouseMove(fixture,16,16);mouseClick(fixture,16,16)
            compare(fixture.actions,0);compare(fixture.pressScale,1);compare(fixture.down,false)
            fixture.enabled=true
            compare(fixture.opacity,1)
            mouseClick(fixture,16,16);compare(fixture.actions,1)
            // Existing shared buttons remain on default appearance.
            fixture.darkOverlay=false;fixture.plain=false
            mouseMove(app.contentItem,180,180)
            tryCompare(fixture,"hovered",false)
            compare(fixture.background.color,Ant.Theme.control)
            console.info("FULLSCREEN_SHARED_DISABLED_AND_DEFAULT_PASS",true)
        }
    }
}
