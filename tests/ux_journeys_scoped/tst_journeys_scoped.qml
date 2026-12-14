import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 1370; height: 850 }
    TestCase {
        name: "ScopedNativeEditorJourneys"; when: windowShown
        function item(name,parent=app.contentItem) {
            tryVerify(()=>!!findChild(parent,name),8000,name); return findChild(parent,name)
        }
        function stable(x) {
            if (x===null || typeof x!=="object") return x
            // QVariantList is a live array-like wrapper in QV4; compare ordered values.
            if (Array.isArray(x) || (typeof x.length==="number" && typeof x.map==="function")) return Array.prototype.map.call(x,stable)
            const y={}
            Object.keys(x).sort().forEach(k=>y[k]=stable(x[k]))
            return y
        }
        function same(x,y,label) { compare(JSON.stringify(stable(x)),JSON.stringify(stable(y)),label) }
        function snapshot(id) { return inspectorFixture.strictSavedSnapshot(id) }
        function videos(doc) { return doc.clips.filter(c=>c.track==="video").sort((a,b)=>a.startMs-b.startMs) }
        function row(doc,id) { return doc.clips.find(c=>c.id===id) }
        function choose(id) {
            studio.openProject(id)
            tryVerify(()=>studio.project.id===id&&!media.preparingTimeline,15000)
            waitForPolish(app.contentItem)
        }
        function idle(){tryVerify(()=>!studio.busy,30000,studio.error)}
        function begin(pid,prompt,before) {
            const prior=inspectorFixture.strictJobIds(pid)
            const posts=inspectorFixture.strictJourneyPostCount()
            const messages=studio.messages.filter(m=>m.role==="assistant").length
            item("assistantDraft").text=prompt
            item("assistantSend").clicked()
            tryVerify(()=>inspectorFixture.journeyPendingTicket()>0 || !studio.busy&&studio.messages.filter(m=>m.role==="assistant").length>messages,20000,prompt)
            const ticket=inspectorFixture.journeyPendingTicket()
            verify(ticket>0,"real current-source planner is required for "+prompt+" · "+studio.error)
            return {pid,prompt,before,prior,posts,ticket,request:inspectorFixture.journeyRequest(ticket)}
        }
        function evidence(turn) {
            return inspectorFixture.strictTurnEvidence(turn.pid,turn.prompt,turn.prior,turn.before)
        }
        function assertWire(turn,allowedId,forbiddenIds,canaries,strictDirection) {
            const req=turn.request
            compare(req.project.id,turn.pid)
            compare(req.project.clips.length,1,"read only current authorized row")
            compare(req.project.clips[0].id,allowedId)
            const allowed=row(turn.before.document,allowedId)
            compare(req.project.clips[0].inMs,allowed.inMs)
            compare(req.project.clips[0].durationMs,allowed.durationMs)
            compare(req.project.assets.length,1,"read only current authorized asset")
            compare(req.project.assets[0].id,allowed.assetId)
            const raw=inspectorFixture.strictJourneyRawPost(turn.posts)
            verify(raw.length>0,"actual incoming loopback body before projection parsing")
            for(const id of forbiddenIds) if(id&&id!==allowed.id&&id!==allowed.assetId)
                verify(!raw.includes(id),"wire leaked unrelated native ID "+id)
            for(const secret of canaries) verify(!raw.includes(secret),"wire leaked unrelated synthetic content")
            verify(!raw.includes('"image_url"')&&!raw.includes("base64,"),"no source frame uploaded")
            for(const field of ["conversation","history","library","sourceScopeCertificate","turnExecutionContract","filePath","path"])
                verify(!Object.prototype.hasOwnProperty.call(req,field)&&
                    !Object.prototype.hasOwnProperty.call(req.project,field)&&
                    !Object.prototype.hasOwnProperty.call(req.project.assets[0],field),"unneeded "+field+" in projected body")
            if(strictDirection){
                compare(req.analysis.length,1)
                compare(req.analysis[0].assetId,allowed.assetId)
                same(req.analysis[0].sourceRanges,[{startMs:allowed.inMs,endMs:allowed.inMs+allowed.durationMs}],"exact current observation span")
                verify(!req.analysis[0].analysis.audio,"visual-only observation")
                verify(req.analysis[0].analysis.segments.length>0,"native visual evidence")
                const pending=evidence(turn)
                compare(pending.count,1); compare(pending.stage,"plan"); compare(pending.status,"running")
                compare(pending.analysis.length,1)
                verify(pending.directionalProof,"actual Store source proof, not candidate claim")
                same(pending.analysisRanges[allowed.assetId],req.analysis[0].sourceRanges,"stored/wire range parity")
            }
            compare(inspectorFixture.strictJourneyPostCount(),turn.posts+1,"one actual request before response")
        }
        function allRawPrivate(turn,forbiddenIds,canaries) {
            for(let i=turn.posts;i<inspectorFixture.strictJourneyPostCount();++i){
                const raw=inspectorFixture.strictJourneyRawPost(i)
                for(const id of forbiddenIds) if(id) verify(!raw.includes(id),"outbound request "+i+" leaked unrelated native ID")
                for(const secret of canaries) verify(!raw.includes(secret),"outbound request "+i+" leaked unrelated synthetic content")
                verify(!raw.includes('"image_url"')&&!raw.includes("base64,"),"unexpected image upload")
            }
        }
        function committed(turn,id,length) {
            tryVerify(()=>evidence(turn).status==="completed",30000,"durable owner turn "+turn.prompt)
            const proof=evidence(turn),after=snapshot(turn.pid),original=row(turn.before.document,id)
            verify(proof.saved&&proof.round&&proof.deltaApplied&&proof.stepApplied,"native receipt")
            compare(proof.stepCount,1); compare(proof.step.command.type,"trim");compare(proof.step.command.clipId,id)
            compare(proof.receipt.projectId,turn.pid)
            compare(proof.receipt.stepId,proof.step.stepId)
            compare(proof.receipt.beforeHash,turn.before.hash);compare(proof.receipt.afterHash,after.hash)
            compare(proof.afterRevision,proof.beforeRevision+1)
            const expected=JSON.parse(JSON.stringify(original))
            expected.durationMs=length
            expected.sourceDurationMs=length
            if(!Object.prototype.hasOwnProperty.call(expected,"speed"))expected.speed=null
            same(row(after.document,id),expected,"exact target native row")
            same(after.document.clips,turn.before.document.clips.map(c=>c.id===id?expected:c),"every other clip unchanged")
            same(after.document.assets,turn.before.document.assets,"every asset unchanged")
            verify(Object.keys(proof.scopeReferenceAnchor).length>0,"durable reference for a later turn")
            return after
        }
        function protectedIds(doc,allowed) {
            return doc.clips.filter(c=>c.id!==allowed.id).map(c=>c.id).concat(doc.assets.filter(a=>a.id!==allowed.assetId).map(a=>a.id))
        }
        function test_scopedMultiProjectManualAndAssistant() {
            const conn=inspectorFixture.configureStrictJourneyEndpoint()
            const privacyCaption="PRIVATE_UI_SCOPED_CAPTION",privacyVoice="PRIVATE_UI_SCOPED_VOICE"
            const privacyProjectB="PRIVATE_UI_PROJECT_B",editedCaption="PRIVATE_UI_MANUAL_RETAINED"
            const canaries=[privacyCaption,privacyVoice,privacyProjectB,editedCaption,"更多素材-","有声.mp4","无声.mp4","竖屏预览.mp4","音频.wav"]
            studio.newProject("定向八素材旅程A");const a=studio.project.id;studio.activeConnectionId=conn
            studio.importUrls([fixtureFiles[0],fixtureFiles[1],portraitPreviewFixture])
            tryVerify(()=>videos(studio.project).length===3,20000)
            studio.importUrls(inspectorFixture.journeyMoreVideos(5))
            tryVerify(()=>videos(studio.project).length===8&&!studio.busy,20000)
            const aid=videos(studio.project)[0].id,notRequested=videos(studio.project)[1].id
            studio.selectedClipId=aid
            studio.perform("trim",{clipId:aid,inMs:100,durationMs:1900})
            compare(row(studio.project,aid).durationMs,1900)
            studio.perform("subtitle",{text:privacyCaption,startMs:100,durationMs:700})
            const cap=studio.project.clips.find(c=>c.track==="subtitle")
            verify(!!cap)
            studio.importBinUrls([fixtureFiles[3]])
            tryVerify(()=>studio.project.assets.some(x=>x.kind==="audio")&&!studio.busy,20000)
            const voiceAsset=studio.project.assets.find(x=>x.kind==="audio")
            studio.perform("addClip",{assetId:voiceAsset.id,track:"voice",startMs:0,inMs:0,durationMs:1000,text:privacyVoice})
            const voice=studio.project.clips.find(c=>c.track==="voice")
            verify(!!voice&&voice.text===privacyVoice,"real protected voice row")
            // Actual QML mouse drag and immediate feedback before invoking AI.
            const grip=item("timelineGrip-"+cap.id),timeline=item("timelinePane"),track=item("timelineTrackScroll")
            timeline.snapping=false
            track.contentY=Math.max(0,Math.min(track.contentHeight-track.height,
                track.contentY+grip.mapToItem(track,0,grip.height/2).y-track.height/2))
            waitForPolish(app.contentItem)
            const point=grip.mapToItem(track,Math.max(2,grip.width/2),grip.height/2)
            verify(point.y>0&&point.y<track.height)
            app.requestActivate();verify(waitForRendering(grip))
            const oldStart=Number(row(snapshot(a).document,cap.id).startMs)
            mousePress(track,point.x,point.y)
            verify(grip.pressed&&studio.selectedClipId===cap.id)
            mouseMove(track,point.x+75,point.y,80,Qt.LeftButton)
            verify(grip.parent.shift>0&&!studio.busy)
            mouseRelease(track,point.x+75,point.y)
            // Compare an immutable before-value, not the live C++ row wrapper.
            tryVerify(()=>row(studio.project,cap.id).startMs!==oldStart,4000)
            compare(Number(row(snapshot(a).document,cap.id).startMs),Number(row(studio.project,cap.id).startMs))
            // Selection is deliberately different from the owner's first ordinal.
            studio.setClipSelection([notRequested],notRequested)
            const beforeA=snapshot(a),wanted=row(beforeA.document,aid)
            const forbiddenA=protectedIds(beforeA.document,wanted)
            const t1=begin(a,"第一段太长了，节奏快一点",beforeA)
            assertWire(t1,aid,forbiddenA,canaries,true)
            const progress=evidence(t1)
            const live=studio.activeAssistantMessages.find(m=>m.id==="live/"+progress.jobId)
            verify(!!live&&live.execution.steps.length>0,"real progress, not a quantity proxy")
            const observed=live.execution.steps.filter(x=>String(x.label).startsWith("分析画面"))
            compare(observed.length,1,"one authorized source's observation in UI")
            compare(observed[0].status,"completed");compare(observed[0].count,1)
            verify(progress.analysis[0].activityFrames>0,"native observed frames")
            verify(String(observed[0].detail).includes("观察 "+progress.analysis[0].activityFrames+" 帧画面"),"UI frame count matches native evidence")
            verify(live.execution.steps.some(x=>x.status==="running"),"current planning progress")
            const disclosure=item("chatDetails-"+live.id)
            // Actual compact progress is expanded by default; long progress
            // retains the existing collapsed policy in the original journey.
            const initiallyExpanded=live.execution.steps.length<=6
            tryCompare(disclosure,"checked",initiallyExpanded)
            mouseClick(disclosure);tryCompare(disclosure,"checked",!initiallyExpanded)
            mouseClick(disclosure);tryCompare(disclosure,"checked",initiallyExpanded)
            tryCompare(item("assistantEditShield"),"previewAvailable",true)
            const slider=item("previewProgress");tryCompare(slider,"enabled",true)
            mouseClick(slider,slider.width*.15,slider.height/2)
            tryVerify(()=>media.positionMs>0,3000)
            compare(snapshot(a).hash,beforeA.hash,"preview is read-only")
            const selectedWhilePlanning=studio.selectedClipId
            mouseClick(item("timelineGrip-"+aid),8,10)
            keyClick(Qt.Key_Delete)
            compare(snapshot(a).hash,beforeA.hash,"planning write guard")
            compare(studio.selectedClipId,selectedWhilePlanning)
            // Move to B while A is held; manual native keyboard trims in B.
            studio.goHome();studio.newProject(privacyProjectB);const b=studio.project.id
            studio.activeConnectionId=conn
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(()=>videos(studio.project).length===2,20000)
            const bid=videos(studio.project)[0].id,firstB=item("timelineGrip-"+bid)
            app.requestActivate();verify(waitForRendering(firstB))
            mouseClick(firstB,Math.min(firstB.width/2,10),firstB.height/2)
            compare(studio.selectedClipId,bid)
            media.seek(200);tryCompare(media,"positionMs",200)
            item("timelinePane").forceActiveFocus();keyClick(Qt.Key_Q)
            tryVerify(()=>row(studio.project,bid).inMs===200,3000)
            media.seek(row(studio.project,bid).startMs+1300);keyClick(Qt.Key_W)
            tryVerify(()=>row(studio.project,bid).durationMs===1300,3000)
            const beforeB=snapshot(b)
            const forbiddenB=[b].concat(beforeB.document.clips.map(c=>c.id),beforeB.document.assets.map(x=>x.id))
            verify(inspectorFixture.journeyReply(t1.ticket,[{type:"trim",clipId:t1.request.project.clips[0].editRef||aid,inMs:100,durationMs:1200}],false))
            const firstA=committed(t1,aid,1200)
            compare(studio.project.id,b);compare(snapshot(b).hash,beforeB.hash,"late A response never edits B")
            compare(inspectorFixture.strictJourneyPostCount(),t1.posts+1,"no redundant generic review request")
            allRawPrivate(t1,forbiddenA.concat(forbiddenB),canaries)
            console.info("SCOPED_UI_A_REAL_RECEIPT_B_MANUAL_UNCHANGED",evidence(t1).jobId)
            // Return to A and edit the independently protected subtitle manually.
            choose(a);idle()
            const capGrip=item("timelineGrip-"+cap.id)
            mouseDoubleClickSequence(capGrip,Math.min(12,capGrip.width/2),capGrip.height/2)
            tryVerify(()=>studio.selectedClipId===cap.id)
            studio.panel="字幕"
            const inline=item("captionInlineText")
            inline.forceActiveFocus();inline.selectAll()
            inspectorFixture.enterText(inline,editedCaption)
            inspectorFixture.confirm(inline,Qt.ControlModifier)
            tryVerify(()=>row(studio.project,cap.id).text===editedCaption,4000)
            const manual=snapshot(a)
            same(row(manual.document,aid),row(firstA.document,aid),"manual subtitle leaves prior AI target")
            same(row(manual.document,voice.id),row(firstA.document,voice.id),"manual subtitle leaves voice")
            // No history/caption text on the wire is a precondition, not an
            // obstacle to local verified prior-target resolution.
            studio.setClipSelection([notRequested],notRequested)
            const t2=begin(a,"再短一点，保留刚才的字幕",manual)
            const forbiddenFollow=protectedIds(manual.document,row(manual.document,aid)).concat(forbiddenB)
            assertWire(t2,aid,forbiddenFollow,canaries,true)
            verify(inspectorFixture.journeyReply(t2.ticket,[{type:"trim",clipId:t2.request.project.clips[0].editRef||aid,inMs:100,durationMs:900}],false))
            idle()
            const secondA=committed(t2,aid,900)
            allRawPrivate(t2,forbiddenFollow,canaries)
            same(row(secondA.document,cap.id),row(manual.document,cap.id),"existing manual caption preserved")
            studio.undo();tryVerify(()=>row(studio.project,aid).durationMs===1200,4000)
            same(snapshot(a).document.clips,manual.document.clips,"actual undo across manual and AI rounds")
            studio.redo();tryVerify(()=>row(studio.project,aid).durationMs===900,4000)
            same(snapshot(a).document.clips,secondA.document.clips,"actual redo")
            // Wrong-scope answer must fail without mutating either project.
            const beforeWrong=snapshot(a),t3=begin(a,"第一段太长了，节奏快一点",beforeWrong)
            assertWire(t3,aid,protectedIds(beforeWrong.document,row(beforeWrong.document,aid)).concat(forbiddenB),canaries,true)
            verify(inspectorFixture.journeyReply(t3.ticket,[{type:"remove",clipId:bid}],false))
            tryVerify(()=>!studio.busy||inspectorFixture.journeyPendingTicket()>t3.ticket,20000)
            if(studio.busy)verify(inspectorFixture.journeyReply(inspectorFixture.journeyPendingTicket(),[],true))
            idle()
            const bad=evidence(t3)
            verify(bad.count===1&&bad.status!=="completed"&&!bad.round&&!bad.saved&&!bad.deltaApplied&&!bad.outcomePartial)
            compare(snapshot(a).hash,beforeWrong.hash);compare(snapshot(b).hash,beforeB.hash)
            allRawPrivate(t3,protectedIds(beforeWrong.document,row(beforeWrong.document,aid)).concat(forbiddenB),canaries)
            // Real interruption UI while an actual scoped planner is held.
            const cancelBase=snapshot(a),cancelTurn=begin(a,"第一段太长了，节奏快一点",cancelBase)
            const cancelForbidden=protectedIds(cancelBase.document,row(cancelBase.document,aid)).concat(forbiddenB)
            assertWire(cancelTurn,aid,cancelForbidden,canaries,true)
            const dialog=item("assistantEditShield").interruptConfirmation
            mouseClick(item("assistantInterrupt"));tryCompare(dialog,"visible",true)
            mouseClick(findChild(dialog.footer,"assistantContinueEditing"));tryCompare(dialog,"visible",false)
            verify(studio.busy,"continuing leaves genuine held work active")
            mouseClick(item("assistantInterrupt"));tryCompare(dialog,"visible",true)
            mouseClick(findChild(dialog.footer,"confirmAssistantInterrupt"));idle()
            // The real interruption dialog calls stopTask, which pauses
            // the scope and invalidates its worker. resumeQueue later
            // retires the interrupted job as cancelled instead of replaying.
            const interrupted=evidence(cancelTurn)
            compare(interrupted.status,"paused")
            verify(!interrupted.round&&!interrupted.saved&&!interrupted.deltaApplied&&!interrupted.outcomePartial)
            compare(snapshot(a).hash,cancelBase.hash,"cancelled direction leaves draft")
            studio.perform("trim",{clipId:aid,inMs:100,durationMs:850})
            tryVerify(()=>row(studio.project,aid).durationMs===850,3000)
            const afterManual=snapshot(a)
            // Cancellation may have closed the transport. Try the captured
            // ticket regardless; neither a delivered nor disconnected late
            // response may overwrite the manual edit.
            console.info("SCOPED_UI_LATE_REPLY_DELIVERY",inspectorFixture.journeyReply(cancelTurn.ticket,[{type:"remove",clipId:aid}],false))
            wait(400)
            compare(snapshot(a).hash,afterManual.hash,"cancelled reply cannot replace new edit")
            compare(snapshot(b).hash,beforeB.hash)
            allRawPrivate(cancelTurn,cancelForbidden,canaries)
            studio.resumeQueue()
            tryVerify(()=>evidence(cancelTurn).status==="cancelled",4000)
            verify(!evidence(cancelTurn).round&&!evidence(cancelTurn).saved&&!evidence(cancelTurn).deltaApplied)
            compare(snapshot(a).hash,afterManual.hash,"queue reset retires old job without replay")
            // Reopen A and B's stored drafts. Real export must match timeline.
            // This is same-process project reopening, not cold-process proof.
            studio.goHome();choose(b);compare(snapshot(b).hash,beforeB.hash)
            studio.goHome();choose(a)
            same(snapshot(a).document.clips,afterManual.document.clips,"persisted A reopen")
            studio.perform("resize",{width:320,height:180,fps:25})
            studio.exportTo(inspectorFixture.journeyOutput())
            tryVerify(()=>!media.exporting&&inspectorFixture.journeyProbeOutput().streams?.length>0,60000)
            const output=inspectorFixture.journeyProbeOutput()
            verify(output.streams.some(s=>s.codec_type==="video"&&s.width===320&&s.height===180))
            verify(output.streams.some(s=>s.codec_type==="audio"))
            const seconds=Math.max(...studio.project.clips.map(c=>c.startMs+c.durationMs))/1000
            verify(Math.abs(Number(output.format.duration)-seconds)<.15)
            console.info("SCOPED_UI_REAL_EXPORT",output.format.duration)
            studio.goHome()
        }
    }
}
