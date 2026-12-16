import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "NativeEditorJourneys"
        when: windowShown
        function item(name, parent = app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name)
            return findChild(parent,name)
        }
        function capture(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")
        }
        function videos(p = studio.project) { return p.clips.filter(c => c.track === "video").sort((a,b)=>a.startMs-b.startMs) }
        function snapshot(id) { const p=inspectorFixture.journeySavedProject(id);return JSON.stringify(p.clips) }
        function untilIdle(){tryVerify(()=>!studio.busy,30000,studio.error)}
        function choose(id){studio.openProject(id);tryVerify(()=>studio.project.id===id,10000);waitForPolish(app.contentItem)}
        function send(text){
            const draft=item("assistantDraft")
            draft.text=text
            item("assistantSend").clicked()
            tryVerify(()=>inspectorFixture.journeyPendingTicket()>0,20000,text+" · "+studio.error)
            return inspectorFixture.journeyPendingTicket()
        }
        function editPlan(ticket, commands) {
            verify(inspectorFixture.journeyReply(ticket, commands, false))
        }
        function test_multiProjectManualAndAssistant() {
            const conn=inspectorFixture.configureJourneyEndpoint()
            studio.newProject("旅程A-合成素材"); const a=studio.project.id
            studio.activeConnectionId=conn
            studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
            tryVerify(()=>videos().length===3,20000)
            // Additional original paths, not repeated copies on the same timeline.
            studio.importUrls(inspectorFixture.journeyMoreVideos(5))
            tryVerify(()=>videos().length>=8,20000,"多原片导入")
            console.info("JOURNEY_A_VIDEO_COUNT",videos().length)
            const aid=videos()[0].id
            studio.selectedClipId=aid
            studio.perform("trim",{clipId:aid,inMs:100,durationMs:1900})
            compare(videos().find(c=>c.id===aid).durationMs,1900)
            studio.perform("subtitle",{text:"A-人工字幕",startMs:100,durationMs:700})
            const cap=studio.project.clips.find(c=>c.track==="subtitle")
            verify(!!cap)
            // Real QML mouse drag of a caption, with the native selection grip.
            const grip=item("timelineGrip-"+cap.id)
            const timeline=item("timelinePane"), track=item("timelineTrackScroll")
            timeline.snapping=false
            track.contentY=Math.max(0,Math.min(track.contentHeight-track.height,
                track.contentY+grip.mapToItem(track,0,grip.height/2).y-track.height/2))
            waitForPolish(app.contentItem)
            const point=grip.mapToItem(track,Math.max(2,grip.width/2),grip.height/2)
            verify(point.y>0&&point.y<track.height,"字幕轨在视口内")
            app.requestActivate();verify(waitForRendering(grip))
            const oldStart=cap.startMs
            mousePress(track,point.x,point.y)
            verify(grip.pressed && studio.selectedClipId===cap.id,"字幕拖动命中")
            mouseMove(track,point.x+75,point.y,80,Qt.LeftButton)
            verify(grip.parent.shift>0 && !studio.busy,"拖动即时反馈")
            mouseRelease(track,point.x+75,point.y)
            console.info("JOURNEY_DRAG_RELEASE_MS",oldStart,studio.project.clips.find(c=>c.id===cap.id).startMs)
            tryVerify(()=>studio.project.clips.find(c=>c.id===cap.id).startMs!==oldStart,4000,"拖动字幕")
            console.info("JOURNEY_POINTER_MOVE_CAPTION",true)
            // A private held model response while moving to and editing project B.
            const beforeA=snapshot(a)
            const ticketA=send("第一段太长了，节奏快一点")
            const reqA=inspectorFixture.journeyRequest(ticketA)
            compare(reqA.project.id,a)
            verify(reqA.project.clips.some(c=>c.id===aid && c.durationMs===1900))
            tryCompare(item("assistantEditShield"),"previewAvailable",true)
            const slider=item("previewProgress")
            tryCompare(slider,"enabled",true)
            mouseClick(slider,slider.width*.15,slider.height/2)
            tryVerify(()=>media.positionMs>0,3000,"规划中可预览")
            compare(snapshot(a),beforeA,"预览没有写入时间线")
            const selectedWhilePlanning=studio.selectedClipId
            mouseClick(item("timelineGrip-"+aid),8,10)
            keyClick(Qt.Key_Delete)
            compare(snapshot(a),beforeA,"规划中禁止用户删除时间线")
            compare(studio.selectedClipId,selectedWhilePlanning)
            console.info("JOURNEY_PREVIEW_AND_WRITE_SHIELD",true)
            // A scoped edit should plan only for the requested first shot,
            // even when the library contains eight different sources.
            const live=studio.activeAssistantMessages.find(m=>m.execution?.steps?.length>=2)
            verify(!!live,"目标片段的分析和规划步骤")
            const disclosure=item("chatDetails-"+live.id)
            const expanded=disclosure.checked
            mouseClick(disclosure)
            tryCompare(disclosure,"checked",!expanded)
            mouseClick(disclosure)
            tryCompare(disclosure,"checked",expanded)
            console.info("JOURNEY_SCOPED_PROGRESS_DISCLOSURE",live.execution.steps.length)
            capture("planning_readonly_preview")
            // The old job stays attached to A, while B is selected and edited.
            studio.goHome()
            studio.newProject("旅程B-独立素材"); const b=studio.project.id
            studio.activeConnectionId=conn
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(()=>videos().length===2,20000)
            const bid=videos()[0].id
            const timelineB=item("timelinePane"), firstB=item("timelineGrip-"+bid)
            app.requestActivate();verify(waitForRendering(firstB))
            mouseClick(firstB,Math.min(firstB.width/2,10),firstB.height/2)
            compare(studio.selectedClipId,bid)
            media.seek(200);tryCompare(media,"positionMs",200)
            timelineB.forceActiveFocus()
            keyClick(Qt.Key_Q)
            tryVerify(()=>videos().find(c=>c.id===bid).inMs===200,3000,"人工键盘左裁")
            media.seek(videos().find(c=>c.id===bid).startMs+1300)
            keyClick(Qt.Key_W)
            tryVerify(()=>videos().find(c=>c.id===bid).durationMs===1300,3000,"人工键盘右裁")
            console.info("JOURNEY_MANUAL_KEYBOARD_TRIM",true)
            const beforeB=snapshot(b)
            editPlan(ticketA,[{type:"trim",clipId:aid,inMs:100,durationMs:1200}])
            tryVerify(()=>videos(inspectorFixture.journeySavedProject(a)).find(c=>c.id===aid).durationMs===1200,20000)
            compare(studio.project.id,b)
            compare(snapshot(b),beforeB,"A的迟到响应不得修改B")
            console.info("JOURNEY_LATE_A_ONLY",true)
            choose(a);untilIdle()
            // Human edits subtitle and performs a second natural follow-up.
            // Editing an existing subtitle via the native inline input and commit.
            const capGrip=item("timelineGrip-"+cap.id)
            mouseDoubleClickSequence(capGrip,Math.min(12,capGrip.width/2),capGrip.height/2)
            tryVerify(()=>studio.selectedClipId===cap.id)
            studio.panel="字幕"
            const inline=item("captionInlineText")
            inline.forceActiveFocus()
            inline.selectAll()
            inspectorFixture.enterText(inline,"A-人工改稿保留")
            inspectorFixture.confirm(inline, Qt.ControlModifier)
            tryVerify(()=>studio.project.clips.find(c=>c.id===cap.id).text==="A-人工改稿保留",4000)
            media.seek(150)
            const draft=item("assistantDraft")
            draft.forceActiveFocus()
            draft.clear()
            const beforeTextCompose=studio.messages.length
            inspectorFixture.journeyPreedit(draft,"中文预编辑")
            tryCompare(draft,"inputMethodComposing",true)
            inspectorFixture.confirm(draft)
            compare(studio.messages.length,beforeTextCompose,"输入法回车不能发送")
            inspectorFixture.enterText(draft,"中文输入完成")
            compare(draft.inputMethodComposing,false)
            draft.clear()
            inspectorFixture.enterText(draft,"可撤销的文本")
            tryCompare(draft,"canUndo",true)
            const undoTextMenu=findChild(draft,"textActionsMenu")
            verify(!!undoTextMenu)
            mouseClick(draft,15,15,Qt.RightButton)
            tryCompare(undoTextMenu,"visible",true)
            const undoItem=Array.from({length:undoTextMenu.count},(_,i)=>undoTextMenu.itemAt(i)).find(x=>x.objectName==="undoTextAction")
            const redoItem=Array.from({length:undoTextMenu.count},(_,i)=>undoTextMenu.itemAt(i)).find(x=>x.objectName==="redoTextAction")
            verify(!!undoItem&&!!redoItem&&undoItem.enabled)
            mouseClick(undoItem)
            tryVerify(()=>draft.text!=="可撤销的文本")
            tryCompare(undoTextMenu,"visible",false)
            tryCompare(draft,"activeFocus",true)
            tryCompare(draft,"canRedo",true)
            // Qt's offscreen platform may expose Ctrl+Y rather than the Cocoa Cmd+Shift+Z.
            // Verify the actual native text action without assuming a platform key binding.
            mouseClick(draft,15,15,Qt.RightButton)
            tryCompare(undoTextMenu,"visible",true)
            tryCompare(redoItem,"enabled",true)
            mouseClick(redoItem)
            tryCompare(draft,"text","可撤销的文本")
            tryCompare(undoTextMenu,"visible",false)
            const undoSequence=inspectorFixture.journeyStandardTextKey(draft,false)
            tryVerify(()=>draft.text!=="可撤销的文本",3000,"系统文本撤销键 "+undoSequence)
            const redoSequence=inspectorFixture.journeyStandardTextKey(draft,true)
            tryCompare(draft,"text","可撤销的文本",3000,"系统文本重做键 "+redoSequence)
            console.info("JOURNEY_IME_MENU_AND_STANDARD_TEXT_KEYS",undoSequence,redoSequence)
            draft.text="尚未发送的中文草稿\n"+("https://sample.invalid/"+"x".repeat(1800))
            const draftText=draft.text
            const toggle=item("toggleAssistantDock")
            mouseClick(toggle)
            tryCompare(item("editingWorkspace"),"assistantVisible",false)
            mouseClick(toggle)
            tryCompare(item("editingWorkspace"),"assistantVisible",true)
            compare(item("assistantDraft").text,draftText)
            mouseClick(item("backToProjectLibrary"))
            choose(b)
            tryVerify(()=>item("assistantDraft").text!==draftText,3000,"B不得读取A未发送草稿")
            item("assistantDraft").text="B-独立未发送草稿"
            mouseClick(item("backToProjectLibrary"))
            choose(a)
            tryCompare(item("assistantDraft"),"text",draftText)
            console.info("JOURNEY_SCOPE_DRAFT_ISOLATION",true)
            // Selected object is deliberately reselected after reopening (selection is project-local).
            studio.selectedClipId=cap.id
            app.width=950;app.height=640
            const sendBtn=item("assistantSend")
            tryVerify(()=>Math.abs(app.contentItem.width-950)<1 && Math.abs(app.contentItem.height-640)<1,5000,"窗口真实尺寸")
            tryVerify(()=>sendBtn.visible && sendBtn.width>0 &&
                sendBtn.mapToItem(app.contentItem,0,0).x+sendBtn.width<=950 &&
                sendBtn.mapToItem(app.contentItem,0,0).y+sendBtn.height<=640,5000,"窄窗可用发送按钮")
            verify(waitForRendering(sendBtn))
            const inspector=item("inspectorPane")
            for (const name of ["captionFontSize","captionBold","captionBackplate","captionCustomColor"]) {
                const control=item(name,inspector)
                tryVerify(()=>control.mapToItem(inspector,0,0).x+control.width<=inspector.width
                    && control.mapToItem(inspector,0,0).x>=0,3000,"窄窗不能裁切 "+name)
            }
            const player=item("playerPane")
            for (const name of ["douyinPreviewAction","previewQuality","playerFullscreen","previewPrevFrame","previewPlayPause","previewNextFrame"]) {
                const control=item(name,player)
                tryVerify(()=>control.mapToItem(player,0,0).x>=0 && control.mapToItem(player,0,0).x+control.width<=player.width,
                    3000,"窄窗播放器 "+name)
            }
            if (captureDirectory) {
                tryVerify(()=>!item("assistantEditShield").succeeded,5000)
                tryVerify(()=>!app.notification.visible,6000)
            }
            capture("narrow_long_draft")
            app.width=1370;app.height=850
            tryVerify(()=>Math.abs(app.contentItem.width-1370)<1&&Math.abs(app.contentItem.height-850)<1,5000)
            const t2=send("再短一点，保留刚才的字幕")
            const r2=inspectorFixture.journeyRequest(t2)
            compare(r2.project.id,a)
            // Resolve "再短一点" against A's prior edit locally. The
            // protected manual caption and other project's private text
            // must remain outside the single-clip planning request.
            compare(r2.project.clips.length,1)
            const previous=r2.project.clips[0]
            compare(previous.id,aid)
            compare(previous.durationMs,1200)
            compare(previous.inMs,100)
            verify(!JSON.stringify(r2).includes("A-人工改稿保留"))
            verify(!JSON.stringify(r2).includes("旅程B"))
            verify(!r2.conversation && !r2.history)
            editPlan(t2,[{type:"trim",clipId:aid,inMs:100,durationMs:900}]);untilIdle()
            compare(videos().find(c=>c.id===aid).durationMs,900)
            compare(studio.project.clips.find(c=>c.id===cap.id).text,"A-人工改稿保留")
            // Read-only assistant text must not redirect Select All/Delete to the timeline.
            const lastMessage=studio.messages.filter(m=>m.role==="assistant" && String(m.text||"").length>0).pop()
            const chat=item("assistantConversation")
            chat.positionViewAtEnd()
            const bubble=item("chatBubble-"+lastMessage.id)
            const textBody=findChild(bubble,"chatMessageText")
            const body=textBody||bubble.children.find(c=>c.readOnly===true&&c.selectByMouse)
            verify(!!body,"可选中的对话正文")
            const beforeTextActions=snapshot(a)
            app.requestActivate()
            body.forceActiveFocus()
            tryCompare(body,"activeFocus",true)
            keyClick(Qt.Key_A,Qt.ControlModifier)
            tryVerify(()=>body.selectedText.length>0,3000,"正文全选")
            keyClick(Qt.Key_C,Qt.ControlModifier)
            keyClick(Qt.Key_Delete)
            compare(snapshot(a),beforeTextActions)
            console.info("JOURNEY_READONLY_TEXT_NO_TIMELINE_SHORTCUT",true)
            studio.undo()
            tryVerify(()=>videos().find(c=>c.id===aid).durationMs===1200)
            compare(studio.project.clips.find(c=>c.id===cap.id).text,"A-人工改稿保留")
            studio.redo()
            tryVerify(()=>videos().find(c=>c.id===aid).durationMs===900)
            console.info("JOURNEY_FOLLOWUP_MANUAL_UNDO_REDO",true)
            // Cancellation with a stale held response; manual and other-project snapshots must survive.
            const cancelTicket=send("再调整这一段的节奏")
            const interruption=item("assistantEditShield").interruptConfirmation
            mouseClick(item("assistantInterrupt"))
            tryCompare(interruption,"visible",true)
            mouseClick(findChild(interruption.footer,"assistantContinueEditing"))
            tryCompare(interruption,"visible",false)
            verify(studio.busy)
            mouseClick(item("assistantInterrupt"))
            tryCompare(interruption,"visible",true)
            mouseClick(findChild(interruption.footer,"confirmAssistantInterrupt"))
            untilIdle()
            studio.perform("trim",{clipId:aid,inMs:100,durationMs:850})
            const afterManual=snapshot(a)
            inspectorFixture.journeyReply(cancelTicket,[{type:"remove",clipId:aid}],false)
            wait(400)
            compare(snapshot(a),afterManual)
            compare(snapshot(b),beforeB)
            studio.resumeQueue()
            // Inject an actual transport failure. No false timeline mutation or indefinite spinner.
            const failTicket=send("我想把第一段缩短到0.7秒")
            verify(inspectorFixture.journeyReply(failTicket,[],true))
            untilIdle()
            compare(snapshot(a),afterManual)
            const failed=studio.jobs.find(j=>j.projectId===a&&j.status==="failed")
            verify(!!failed)
            studio.retryJob(failed.id)
            tryVerify(()=>inspectorFixture.journeyPendingTicket()>failTicket,20000)
            const retry=inspectorFixture.journeyPendingTicket()
            const req=inspectorFixture.journeyRequest(retry)
            verify(req.project.clips.some(c=>c.id===aid&&c.durationMs===850))
            editPlan(retry,[{type:"trim",clipId:aid,inMs:100,durationMs:700}]);untilIdle()
            compare(videos().find(c=>c.id===aid).durationMs,700)
            console.info("JOURNEY_STOP_LATE_REPLY_RETRY",true)
            const safeA=snapshot(a)
            const wrongId=send("把当前片段静音")
            editPlan(wrongId,[{type:"remove",clipId:bid}])
            // A bogus model command naming B's real clip must never be applied to either project.
            // If the helper asks for repair, return a transport failure rather than fabricate success.
            tryVerify(()=>!studio.busy||inspectorFixture.journeyPendingTicket()>wrongId,20000)
            if (studio.busy) inspectorFixture.journeyReply(inspectorFixture.journeyPendingTicket(),[],true)
            untilIdle()
            compare(snapshot(a),safeA)
            compare(snapshot(b),beforeB)
            console.info("JOURNEY_FOREIGN_CLIP_ID_NO_WRITE",true)
            // Reopen both persisted projects and export the edited A draft.
            studio.goHome();choose(b);compare(snapshot(b),beforeB)
            studio.goHome();choose(a);compare(videos().find(c=>c.id===aid).durationMs,700)
            compare(studio.project.clips.find(c=>c.id===cap.id).text,"A-人工改稿保留")
            studio.perform("resize",{width:320,height:180,fps:25})
            studio.exportTo(inspectorFixture.journeyOutput())
            tryVerify(()=>!media.exporting&&inspectorFixture.journeyProbeOutput().streams?.length>0,60000)
            const output=inspectorFixture.journeyProbeOutput()
            verify(output.streams.some(s=>s.codec_type==="video"&&s.width===320&&s.height===180))
            const expectedSeconds=Math.max(...studio.project.clips.map(c=>c.startMs+c.durationMs))/1000
            verify(Math.abs(Number(output.format.duration)-expectedSeconds)<.15, "成片时长与真实时间线一致")
            verify(output.streams.some(s=>s.codec_type==="audio"))
            console.info("JOURNEY_REAL_EXPORT",output.format.duration,output.streams.map(s=>s.codec_type).join(","))
            studio.goHome()
        }
    }
}
