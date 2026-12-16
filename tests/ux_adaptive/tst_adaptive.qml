import QtQuick
import QtQuick.Controls.Basic
import QtTest
import QtCore
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width:1370; height:850; visible:true }
    Settings {
        id: savedLayout
        location: app.fileUrl(studio.dataPath + "/workspace-layout.ini")
        category: "Workspace"
    }
    TestCase {
        name:"AdaptiveWorkbench"
        when: windowShown
        property string fixtureA:""
        property string fixtureB:""
        Component {
            id: connectionRowFixture
            ListView {
                width: 240
                height: 140
                model: [{id:"nameless-fixture",kind:"api"},{kind:"api"}]
                delegate: Ant.ConnectionRow {}
            }
        }
        function item(name, parent=app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name)
            return findChild(parent,name)
        }
        function snap(pid){
            return JSON.stringify(inspectorFixture.journeySavedProject(pid).clips)
        }
        function capture(name) {
            if(captureDirectory) grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")
        }
        function sizeTo(w,h) {
            app.width=w;app.height=h
            tryVerify(()=>Math.abs(app.contentItem.width-w)<1&&Math.abs(app.contentItem.height-h)<1,5000)
            tryVerify(()=>item("editingWorkspace").width>0)
            waitForPolish(app.contentItem)
            tryVerify(()=>item("playerPane").visible && item("playerPane").width>0 && item("playerPane").height>0,5000)
        }
        function videos(){return studio.project.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs)}
        function choose(id){studio.openProject(id);tryVerify(()=>studio.project.id===id); waitForPolish(app.contentItem)}
        function init(){
            studio.activeConnectionId="local"
            studio.newProject("自适应验收 A");fixtureA=studio.project.id
            studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
            tryVerify(()=>videos().length===3,20000)
            tryVerify(()=>!media.preparingTimeline&&media.durationMs>0,12000)
            studio.newProject("自适应验收 B");fixtureB=studio.project.id
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(()=>videos().length===2,20000)
            choose(fixtureA)
            tryVerify(()=>!media.preparingTimeline&&media.durationMs>0,12000)
            app.requestActivate()
            sizeTo(1370,850)
        }
        function cleanup(){
            inspectorFixture.setEditJobStatus("adaptive-job",fixtureA,"")
            studio.goHome()
        }
        function test_responsiveAndPopupBoundaries(){
            const editor=item("editingWorkspace"),player=item("playerPane"),bin=item("mediaBinPane"),inspector=item("inspectorPane")
            if(!editor.assistantVisible) mouseClick(item("toggleAssistantDock"))
            const draft=item("assistantDraft"),send=item("assistantSend"),conversation=item("assistantConversation")
            const caption=studio.project.clips[0].id
            const selection=studio.selectedClipId
            const longDraft="中文・English・日本語・한국어\n"+"https://example.invalid/"+"a".repeat(3200)
            draft.text=longDraft
            if (captureDirectory) tryVerify(()=>!app.notification.visible,7000)
            for(const [w,h,compact] of [[950,640,true],[1100,700,true],[1370,850,false],[950,640,true]]) {
                sizeTo(w,h)
                tryCompare(editor,"compactWorkbench",compact)
                tryVerify(()=>player.width>=320,5000,"可用预览宽度 "+w)
                if(compact) {
                    mouseClick(item("compactMediaTab"))
                    tryCompare(bin,"visible",true);tryCompare(inspector,"visible",false)
                    mouseClick(item("compactInspectorTab"))
                    tryCompare(inspector,"visible",true);tryCompare(bin,"visible",false)
                    capture("adaptive-"+w+"-inspector")
                    mouseClick(item("compactMediaTab"))
                    capture("adaptive-"+w+"-media")
                } else {
                    verify(bin.visible&&inspector.visible)
                    capture("adaptive-"+w+"-wide")
                }
                for(const name of ["douyinPreviewAction","previewQuality","playerFullscreen","previewPrevFrame","previewPlayPause","previewNextFrame","previewProgress"]) {
                    const control=item(name,player)
                    tryVerify(()=>control.height>=32 && control.width>=32 && control.mapToItem(player,0,0).x>=0
                           && control.mapToItem(player,0,0).x+control.width<=player.width,3000,"可点热区 "+name)
                }
                tryVerify(()=>item("assistantDraftScroll").height<=(compact?132:200)+2,3000,"长文本上限")
                verify(conversation.height>=125&&send.mapToItem(app.contentItem,0,0).y+send.height<=h)
                compare(draft.text,longDraft)
                console.info("ADAPTIVE_GEOMETRY",w,h,player.width,conversation.height,item("assistantDraftScroll").height)
            }
            // Actual narrow selection brings the right property tool into the shared dock.
            const first=videos()[0].id
            const grip=item("timelineGrip-"+first)
            mouseClick(grip,Math.min(10,grip.width/2),grip.height/2)
            tryCompare(studio,"selectedClipId",first)
            tryCompare(editor,"compactPanel","inspector")
            verify(inspector.visible&&!bin.visible)
            mouseClick(item("compactMediaTab"))
            tryCompare(editor,"compactPanel","media")
            sizeTo(1370,850); sizeTo(950,640)
            tryCompare(editor,"compactPanel","media")
            verify(bin.visible && !inspector.visible)
            studio.selectedClipId=videos()[1].id
            tryCompare(editor,"compactPanel","inspector")
            studio.selectedClipId=first
            tryCompare(editor,"compactPanel","inspector")
            const beforeIme=snap(fixtureA), countBeforeIme=studio.messages.length
            draft.forceActiveFocus()
            inspectorFixture.journeyPreedit(draft,"合成测试输入法")
            tryCompare(draft,"inputMethodComposing",true)
            keyClick(Qt.Key_Escape)
            compare(studio.selectedClipId,first)
            compare(studio.messages.length,countBeforeIme)
            compare(snap(fixtureA),beforeIme)
            inspectorFixture.journeyPreedit(draft,"")
            tryCompare(draft,"inputMethodComposing",false)
            draft.text=longDraft
            console.info("ADAPTIVE_EXPLICIT_PANE_IME_ESCAPE",true)
            // Closing the assistant restores wide space; draft is retained and the setting is durable.
            mouseClick(item("toggleAssistantDock"))
            tryCompare(editor,"assistantVisible",false)
            tryVerify(()=>savedLayout.value("aiDock/visible",true)===false,3000)
            tryVerify(()=>player.width>=320)
            mouseClick(item("toggleAssistantDock"))
            tryCompare(editor,"assistantVisible",true)
            tryVerify(()=>savedLayout.value("aiDock/visible",false)===true,3000)
            compare(draft.text,longDraft)
            compare(studio.selectedClipId,first)
            // Portal combo menu stays inside overlay; outside click dismisses without touching timeline.
            const combo=item("previewQuality",player)
            mouseClick(combo)
            tryCompare(combo.popup,"visible",true)
            verify(combo.popup.x>=0&&combo.popup.y>=0&&combo.popup.x+combo.popup.width<=app.contentItem.width&&combo.popup.y+combo.popup.height<=app.contentItem.height)
            compare(combo.popup.parent,combo.Overlay.overlay)
            const second=item("timelineGrip-"+videos()[1].id)
            mouseClick(second,Math.min(10,second.width/2),second.height/2)
            tryCompare(combo.popup,"visible",false)
            compare(studio.selectedClipId,first)
            mouseClick(combo)
            tryCompare(combo.popup,"visible",true)
            keyClick(Qt.Key_Escape)
            tryCompare(combo.popup,"visible",false)
            compare(studio.selectedClipId,first)
            mouseClick(combo)
            tryCompare(combo.popup,"visible",true)
            sizeTo(1100,700)
            tryCompare(combo.popup,"visible",false)
            compare(studio.selectedClipId,first)
            // Restore the selected user layout across a responsive transition.
            editor.selectLayout("portraitRight",true)
            tryCompare(editor,"workspaceLayout","portraitRight")
            sizeTo(1370,850)
            tryCompare(editor,"compactWorkbench",false)
            compare(editor.workspaceLayout,"portraitRight")
            sizeTo(950,640)
            tryCompare(editor,"compactWorkbench",true)
            compare(editor.workspaceLayout,"portraitRight")
            verify(player.width>=320)
            choose(fixtureB)
            compare(editor.workspaceLayout,"portraitRight")
            choose(fixtureA)
            compare(editor.workspaceLayout,"portraitRight")
            studio.selectedClipId=first
            editor.selectLayout("default",true)
            console.info("ADAPTIVE_PORTAL_ESCAPE_AND_PERSISTENCE",true)
            // A nested chooser in the real settings dialog must close one layer at a time.
            const settingsButton=item("appSettingsButton")
            settingsButton.forceActiveFocus()
            mouseClick(settingsButton)
            const settingsDialog=item("applicationSettings",app)
            tryCompare(settingsDialog,"visible",true)
            const nested=item("speechProcessingMode",settingsDialog)
            verify(waitForRendering(nested))
            mouseClick(nested)
            tryCompare(nested.popup,"visible",true)
            keyClick(Qt.Key_Escape)
            tryCompare(nested.popup,"visible",false)
            verify(settingsDialog.visible)
            keyClick(Qt.Key_Escape)
            tryCompare(settingsDialog,"visible",false)
            tryCompare(settingsButton,"activeFocus",true)
            console.info("ADAPTIVE_MODAL_NESTED_ESCAPE_FOCUS",true)
            // Long real model connection menu anchored near the bottom/right. These are isolated
            // local metadata rows only; no request or authentication is made.
            for (let i=0;i<16;++i)
                verify(studio.saveConnection({id:"adaptive-fixture-"+i,name:"示例连接 "+i+" · "+("多语言SyntheticLanguage".repeat(16)),
                   kind:"api",model:"fixture",endpoint:"http://127.0.0.1:1/v1"}))
            const chooser=item("chatConnectionChoice",editor)
            tryVerify(()=>chooser.visible&&chooser.count>=16&&chooser.height>=32)
            mouseClick(chooser)
            tryCompare(chooser.popup,"visible",true)
            const anchor=chooser.mapToItem(chooser.popup.parent,0,0)
            verify(chooser.popup.y+chooser.popup.height<=anchor.y
                && chooser.popup.height<=320 && chooser.popup.x+chooser.popup.width<=app.contentItem.width)
            const apiList=chooser.popup.apiList
            tryVerify(()=>apiList.contentHeight>apiList.height)
            apiList.positionViewAtEnd()
            tryVerify(()=>apiList.contentY>0)
            keyClick(Qt.Key_Escape)
            tryCompare(chooser.popup,"visible",false)
            compare(studio.selectedClipId,first)
            console.info("ADAPTIVE_BOTTOM_LONG_CHOOSER_FLIP",true)
            const ownerConnection=studio.activeConnectionId
            mouseClick(chooser)
            tryCompare(chooser.popup,"visible",true)
            choose(fixtureB)
            tryCompare(chooser.popup,"visible",false)
            compare(studio.activeConnectionId,"local")
            choose(fixtureA)
            compare(studio.activeConnectionId,ownerConnection)
            studio.selectedClipId=first
            console.info("ADAPTIVE_CHOOSER_SCOPE_CLOSE",true)
            const rows=createTemporaryObject(connectionRowFixture,app.contentItem)
            tryVerify(()=>!!rows.itemAtIndex(0)&&!!rows.itemAtIndex(1))
            compare(item("connectionRowName",rows.itemAtIndex(0)).text,"nameless-fixture")
            compare(item("connectionRowName",rows.itemAtIndex(1)).text,"")
            rows.visible=false
            console.info("ADAPTIVE_MISSING_CONNECTION_NAME",true)
            // Preview dialogs are still usable at min size, no hidden buttons.
            const full=item("playerFullscreen",player)
            mouseClick(full)
            tryCompare(item("fullscreenPreview"),"visible",true)
            keyClick(Qt.Key_Escape)
            tryCompare(item("fullscreenPreview"),"visible",false)
            tryCompare(player,"visible",true)
            waitForPolish(app.contentItem)
            const phoneAction=item("douyinPreviewAction",player)
            tryVerify(()=>phoneAction.visible&&phoneAction.enabled&&phoneAction.width>=32)
            // Fullscreen exit changes visual parents in the next polish; let that frame settle.
            wait(60)
            mouseClick(phoneAction)
            const douyin=item("douyinPreviewDialog",app)
            tryCompare(douyin,"visible",true)
            const phone=item("douyinPhone",douyin)
            tryCompare(phone,"visible",true)
            compare(Math.round(phone.width/phone.height*100),46)
            const landscape=item("douyinLandscape",douyin)
            verify(waitForRendering(landscape));mouseClick(landscape)
            tryVerify(()=>phone.width>phone.height,3000)
            const portrait=item("douyinPortrait",douyin)
            verify(waitForRendering(portrait));mouseClick(portrait)
            tryVerify(()=>phone.width<phone.height,3000)
            keyClick(Qt.Key_Escape)
            tryCompare(phone,"visible",false)
            console.info("ADAPTIVE_FULLSCREEN_AND_DOUYIN",true)
        }
        function test_phaseScopedPreview(){
            sizeTo(950,640)
            const editor=item("editingWorkspace")
            const shield=item("assistantEditShield"),player=item("playerPane"),grip=item("timelineGrip-"+videos()[0].id)
            studio.selectedClipId=videos()[0].id
            const beforeA=snap(fixtureA)
            for(const stage of ["plan","analyze","review","expertReview"]) {
                inspectorFixture.setEditJobStatus("adaptive-job",fixtureA,"running",.35,stage)
                tryCompare(shield,"blocksInput",true)
                tryCompare(shield,"previewAvailable",true)
                const draft=item("assistantDraft")
                mouseMove(draft,15,15)
                mouseClick(draft)
                tryCompare(draft,"activeFocus",true)
                mouseMove(player,30,60)
                tryCompare(player,"activeFocus",true)
                media.seek(100);tryCompare(media,"positionMs",100)
                keyClick(Qt.Key_Right)
                tryVerify(()=>media.positionMs>100,3000,stage+" 键盘预览")
                media.seek(100);tryCompare(media,"positionMs",100)
                mouseClick(item("previewNextFrame",player))
                tryVerify(()=>media.positionMs>100,3000,stage+" 可读预览")
                mouseClick(grip,Math.min(5,grip.width/2),grip.height/2)
                keyClick(Qt.Key_Delete)
                compare(snap(fixtureA),beforeA,stage+" 写入保护")
                console.info("PHASE_READONLY",stage,true)
            }
            inspectorFixture.setEditJobStatus("adaptive-job",fixtureA,"running",.5,"execute")
            tryCompare(shield,"previewAvailable",false)
            const blocked=media.positionMs
            mouseClick(item("previewNextFrame",player))
            compare(media.positionMs,blocked,"提交阶段禁预览操作")
            compare(snap(fixtureA),beforeA)
            // Navigation by the dedicated project shortcut from neutral focus.
            app.contentItem.forceActiveFocus()
            keyClick(Qt.Key_Q,Qt.ControlModifier|Qt.AltModifier)
            tryVerify(()=>!studio.projectId,3000,"正在执行时安全回项目文件")
            choose(fixtureB)
            tryCompare(studio,"busy",false)
            tryCompare(shield,"blocksInput",false)
            const bid=videos()[0].id
            studio.selectedClipId=bid
            media.seek(200)
            item("timelinePane").forceActiveFocus()
            keyClick(Qt.Key_Q)
            tryVerify(()=>videos().find(c=>c.id===bid).inMs===200,3000)
            compare(snap(fixtureA),beforeA)
            const changedB=snap(fixtureB)
            choose(fixtureA)
            tryCompare(shield,"blocksInput",true)
            compare(snap(fixtureA),beforeA)
            inspectorFixture.setEditJobStatus("adaptive-job",fixtureA,"")
            tryCompare(shield,"blocksInput",false)
            choose(fixtureB)
            compare(snap(fixtureB),changedB)
            console.info("PHASE_BACKGROUND_PROJECT_SHORTCUT_ISOLATION",true)
            studio.newProject("自适应验收 空稿")
            const blank=studio.project.id
            tryVerify(()=>!media.preparingTimeline&&media.durationMs===0)
            inspectorFixture.setEditJobStatus("adaptive-job",blank,"running",.2,"analyze")
            tryCompare(shield,"blocksInput",true)
            tryCompare(shield,"previewAvailable",false)
            verify(!item("previewPlayPause",player).enabled)
            inspectorFixture.setEditJobStatus("adaptive-job",blank,"")
            console.info("PHASE_NO_READABLE_MEDIA_LOCK",true)
        }
    }
}
