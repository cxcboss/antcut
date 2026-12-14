import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name:"NativeDouyinPixels"
        when:windowShown
        function item(name,parent=app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name)
            return findChild(parent,name)
        }
        function decoded(orientation,phase) {
            tryVerify(()=>gridFixture.nativeGrid(orientation,phase),10000,
                      "actual MediaEngine decoded known grid "+orientation+" phase "+phase)
        }
        function waitPos(test) {
            tryVerify(()=>{gridFixture.pumpNative();return test()},6000)
        }
        function showProject(orientation) {
            studio.newProject("Synthetic Douyin "+orientation)
            studio.importUrls([gridFixture.video(orientation)])
            tryVerify(()=>studio.project.clips.length===1&&!media.preparingTimeline&&media.durationMs>=3900,20000)
            const dim=orientation==="portrait"?[180,320]:[320,180]
            compare(studio.project.width,dim[0]);compare(studio.project.height,dim[1])
            const proof=gridFixture.protectedDoc(studio.project.id)
            verify(proof.length===64)
            mouseClick(item("douyinPreviewAction"))
            const dialog=item("douyinPreviewDialog",app)
            tryCompare(dialog,"visible",true)
            media.seek(400)
            waitPos(()=>media.positionMs===400)
            decoded(orientation,0)
            const phone=item("douyinPhone",dialog)
            if (Qt.platform.os === "windows") {
                const code=item("douyinPreviewTimecode",dialog), slider=gridFixture.progress(dialog)
                verify(!!slider)
                tryVerify(()=>code.frameMs===400&&!code.awaitingFrame,10000)
                const before=code.shownTime
                media.seek(2600)
                compare(media.positionMs,2600)
                compare(slider.value,2600)
                compare(code.frameMs,400)
                compare(code.shownTime,before)
                verify(code.text.endsWith("画面待更新"))
                tryVerify(()=>code.frameMs===2600&&!code.awaitingFrame,10000)
                compare(code.shownTime,"0:02")
                decoded(orientation,1)
                // Existing surface pixel oracle is distinct from the timecode/CPU checks.
                verify(gridFixture.captureGrid(phone,orientation,1,orientation+"-seek-phase1").ok)
                media.seek(400)
                tryVerify(()=>code.frameMs===400&&!code.awaitingFrame,10000)
                decoded(orientation,0)
            }
            return {dialog,phone,proof,pid:studio.project.id}
        }
        function assertProtected(state,orientation) {
            compare(studio.project.id,state.pid)
            compare(gridFixture.protectedDoc(state.pid),state.proof,"preview never modifies saved document")
            verify(gridFixture.sourceIntact(orientation))
        }
        function inspect(state,orientation,wide,phase,tag) {
            // A rotation changes the phone dimensions synchronously, while
            // QQuick layouts settle at the next polish before rendering.
            waitForPolish(app.contentItem);wait(25)
            const chromeOK=gridFixture.chrome(state.phone,wide)
            if(!chromeOK)gridFixture.captureGrid(state.phone,orientation,phase,tag+"-geometry-failure")
            verify(chromeOK,"true phone/top/bottom/rail geometry")
            decoded(orientation,phase)
            waitForPolish(app.contentItem);wait(25)
            const result=gridFixture.captureGrid(state.phone,orientation,phase,tag)
            verify(result.ok,JSON.stringify(result))
            compare(result.samples,25);compare(result.opaqueSamples,25)
            verify(result.bars>=2&&result.barsDarkOrTransparent,"preserved aspect and black/transparent letterbox")
            const safe=item("douyinSafeAreaToggle",state.dialog)
            if(safe.checked)mouseClick(safe)
            mouseClick(safe)
            tryCompare(item("douyinSafeArea",state.phone),"visible",true)
            waitForPolish(app.contentItem);wait(25)
            verify(gridFixture.safeOverlay(state.phone,wide,tag,tag+"-safe"),"actual visible guide pixels at safe geometry")
            mouseClick(safe);tryCompare(item("douyinSafeArea",state.phone),"visible",false)
            assertProtected(state,orientation)
        }
        function playSeek(state,orientation,tag) {
            const slider=gridFixture.progress(state.dialog)
            verify(!!slider&&slider.enabled,"actual Douyin progress control")
            mouseClick(slider,slider.width*.44,slider.height/2)
            waitPos(()=>media.positionMs>1450&&media.positionMs<2000)
            decoded(orientation,0)
            const play=item("douyinPlayback",state.dialog)
            mouseClick(play);tryCompare(media,"playing",true)
            waitPos(()=>media.positionMs>2200)
            decoded(orientation,1)
            mouseClick(play);tryCompare(media,"playing",false)
            const parked=media.positionMs
            mouseClick(slider,slider.width*.72,slider.height/2)
            waitPos(()=>media.positionMs>2450&&media.positionMs<3300)
            verify(media.positionMs!==parked)
            decoded(orientation,1)
            inspect(state,orientation,state.phone.width>state.phone.height,1,tag)
            assertProtected(state,orientation)
        }
        function test_actualPortraitAndLandscapeGrid() {
            let p=showProject("portrait")
            tryCompare(item("douyinLandscape",p.dialog),"visible",false)
            inspect(p,"portrait",false,0,"portrait-phone-phase0")
            playSeek(p,"portrait","portrait-phone-phase1")
            const portraitPark=media.positionMs
            mouseClick(item("douyinClose",p.dialog));tryCompare(p.dialog,"visible",false)
            compare(media.positionMs,portraitPark)
            assertProtected(p,"portrait")
            studio.goHome()

            let l=showProject("landscape")
            inspect(l,"landscape",false,0,"landscape-in-phone-phase0")
            mouseClick(item("douyinLandscape",l.dialog))
            tryVerify(()=>l.phone.width>l.phone.height)
            inspect(l,"landscape",true,0,"landscape-rotated-phase0")
            playSeek(l,"landscape","landscape-rotated-phase1")
            mouseClick(item("douyinPortrait",l.dialog))
            tryVerify(()=>l.phone.width<l.phone.height)
            inspect(l,"landscape",false,1,"landscape-in-phone-phase1")
            const landscapePark=media.positionMs
            mouseClick(item("douyinClose",l.dialog));tryCompare(l.dialog,"visible",false)
            compare(media.positionMs,landscapePark)
            assertProtected(l,"landscape")
            console.info("DOUYIN_REAL_PIXEL_LAYOUT_PLAY_SEEK_SAFE_PASS")
        }
    }
}
