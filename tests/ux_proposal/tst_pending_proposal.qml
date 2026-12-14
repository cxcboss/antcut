// Presentation/interaction fixture only: the backend below records the explicit
// user actions and loads real isolated media, but does not implement a proposal
// transaction. Native Studio proposal integrity is covered separately.
import QtQuick
import QtQuick.Controls.Basic
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 950; height: 640; visible: true }
    // One hidden native Qt input for clipboard verification across all cases.
    // Reusing it avoids accumulating asynchronous temporary menu delegates.
    Ant.AntTextArea { id: clipboardProbe; parent: app.contentItem; visible: false }
    QtObject {
        id: proposalFixture
        property var pendingProposals: []
        property bool busy: false
        property int previews: 0
        property int applies: 0
        property int discards: 0
        property var lastPlayer: null
        property string assetId: ""
        property string requestedId: ""
        property bool accept: true
        signal jobsChanged()
        function pendingProposal(id) {
            return pendingProposals.find(p => p.id === id) || ({})
        }
        function setRows(rows) {
            pendingProposals = rows
            jobsChanged()
        }
        function setState(id, state) {
            setRows(pendingProposals.map(p => p.id === id ? Object.assign({},p,{state}) : p))
        }
        function loadPendingProposalPreview(id, player) {
            previews++
            requestedId = id
            lastPlayer = player
            if (player === media) return
            player.openSource(studio.assetById(assetId))
        }
        function applyPendingProposal(id) {
            applies++
            requestedId = id
            if (!accept || pendingProposal(id).state !== "pending") return false
            setState(id, "verifying")
            return true
        }
        function discardPendingProposal(id) {
            discards++
            requestedId = id
            if (!["pending","verifying","stale"].includes(pendingProposal(id).state)) return false
            setRows(pendingProposals.filter(p => p.id !== id))
            return true
        }
    }
    TestCase {
        name: "PendingProposalPresentation"
        when: windowShown
        property string projectA: ""
        property string clipA: ""
        property string originalText: "长字幕 " + "测试中英内容".repeat(500) + " https://example.invalid/" + "abcdef".repeat(400)
        function visual(base,name) {
            if (!base) return null
            if (base.objectName===name) return base
            for(const c of (base.children || [])){const found=visual(c,name);if(found)return found}
            return null
        }
        function lookup(name, base = app) { return findChild(base,name) || visual(base.contentItem || base,name) }
        function item(name, base = app) {
            tryVerify(() => !!lookup(name,base), 7000, name)
            return lookup(name,base)
        }
        function cap(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        function size(w,h) {
            app.width=w;app.height=h
            tryVerify(()=>app.contentItem.width===w&&app.contentItem.height===h)
            waitForPolish(app.contentItem)
        }
        function mkProposal(id,pid,count=1) {
            const changes = []
            for (let i=0; i<count; i++) {
                changes.push({clipId: i===0 ? clipA : "fixture-caption-"+i,
                    label: i===0 ? "缩短开头" : "字幕更新",
                    track: i===0 ? "video" : "subtitle",
                    operation: "modify",
                    beforeStartMs: 0, beforeDurationMs: 2400,
                    afterStartMs: 0, afterDurationMs: 1000,
                    beforeText: i===0 ? undefined : "旧字幕",
                    afterText: i===0 ? undefined : originalText + i,
                    beforeVolume: i===0 ? 1 : undefined,
                    afterVolume: i===0 ? 0 : undefined})
            }
            return {id,projectId:pid,jobId:"job-"+id,state:"pending",changeCount:count,
                    durationBeforeMs:4800,durationAfterMs:3400,changes}
        }
        function editSnapshot(){
            const project=JSON.parse(JSON.stringify(studio.project))
            // Proxy creation/artwork can continue independently during a read
            // only preview. Ignore only derived cache fields, not asset IDs,
            // source paths, editing values, or document revision.
            for(const a of project.assets || []) {
                for(const field of ["proxyState","proxyPath","proxyProgress","proxyError",
                                    "filmstrip","waveform","thumbnail"])
                    delete a[field]
            }
            return JSON.stringify(project)
        }
        function reveal() {
            const convo = item("assistantConversation")
            convo.showLatest()
            waitForPolish(convo)
            tryVerify(()=>convo.atYEnd, 5000, "pending footer revealed")
        }
        function checkActions(id) {
            const card=item("pendingProposalCard-"+id)
            const actions=["preview","apply","discard"].map(a=>item(a+"PendingProposal-"+id,card))
            tryVerify(()=>actions.every(a=>a.width>=32&&a.height>=32))
            for (const action of actions) {
                const at = action.mapToItem(card,0,0)
                verify(at.x>=0 && at.x+action.width<=card.width+1)
            }
            return actions
        }
        function init() {
            size(950,640)
            Ant.Theme.mode="light"
            proposalFixture.setRows([])
            proposalFixture.previews=0;proposalFixture.applies=0;proposalFixture.discards=0
            proposalFixture.lastPlayer=null;proposalFixture.accept=true;proposalFixture.busy=false
            studio.newProject("待应用草稿UI验收")
            studio.importUrls([fixtureFiles[0],fixtureFiles[1]])
            tryVerify(()=>studio.project.clips.filter(c=>c.track==="video").length===2,15000)
            projectA=studio.project.id
            clipA=studio.project.clips.find(c=>c.track==="video").id
            proposalFixture.assetId=studio.project.clips.find(c=>c.id===clipA).assetId
            const editor=item("editingWorkspace")
            editor.proposalBackend=proposalFixture
            if (!editor.assistantVisible) editor.toggleAssistant()
            tryVerify(()=>item("assistantConversation").visible)
            studio.selectedClipId=clipA
            tryVerify(()=>!media.preparingTimeline&&media.durationMs>0,10000)
            media.seek(350)
            app.requestActivate()
            waitForPolish(app.contentItem)
        }
        function cleanup() {
            const dialog=lookup("pendingProposalPreview")
            if (dialog?.visible) dialog.close()
            proposalFixture.setRows([])
            const editor=lookup("editingWorkspace")
            if (editor) editor.proposalBackend=studio
            studio.goHome()
            Ant.Theme.mode="system"
            app.dismissNotice()
            if (dialog) tryCompare(dialog,"visible",false)
            waitForPolish(app.contentItem)
        }
        // Allow Qt's asynchronous workspace/list delegate incubation to finish
        // after the last independent fixture is closed, before engine teardown.
        function cleanupTestCase() {
            waitForPolish(app.contentItem)
            wait(150)
        }
        function test_previewIsolationAndEscape() {
            proposalFixture.setRows([mkProposal("p-a",projectA,4)])
            reveal()
            const actions=checkActions("p-a")
            const before=editSnapshot()
            const at=media.positionMs
            mouseClick(actions[0])
            const dialog=item("pendingProposalPreview")
            tryCompare(dialog,"opened",true)
            tryCompare(proposalFixture,"previews",1)
            verify(proposalFixture.lastPlayer && proposalFixture.lastPlayer!==media)
            tryVerify(()=>dialog.previewPlayer?.durationMs>0,10000)
            const list=item("pendingProposalChanges",dialog.contentItem)
            compare(list.count,4)
            const summary=item("pendingProposalSummary",item("pendingProposalCard-p-a"))
            verify(summary.text.includes("0:04.800 → 0:03.400"))
            verify(summary.text.includes("0:00.000–0:02.400 → 0:00.000–0:01.000"))
            compare(editSnapshot(),before)
            compare(media.positionMs,at)
            // Real independent player's transport never uses the main media.
            dialog.previewPlayer.seek(500)
            tryVerify(()=>dialog.previewPlayer.positionMs>=490)
            compare(media.positionMs,at)
            mouseClick(item("pendingProposalPlay",dialog.contentItem))
            tryVerify(()=>dialog.previewPlayer.playing)
            if (nativePlaybackAvailable)
                tryVerify(()=>dialog.previewPlayer.hasPreviewFrame,6000,"native preview renders a frame")
            else
                console.info("PROPOSAL_NATIVE_VIDEO_FRAME_UNVERIFIED_OFFSCREEN",dialog.previewPlayer.hasPreviewFrame)
            mouseClick(item("pendingProposalPlay",dialog.contentItem))
            tryVerify(()=>!dialog.previewPlayer.playing)
            cap("proposal-preview-isolated")
            // Editor shortcuts may not run while the modal is visible.
            keyClick(Qt.Key_Delete)
            compare(editSnapshot(),before)
            keyClick(Qt.Key_Escape)
            tryCompare(dialog,"visible",false)
            tryVerify(()=>dialog.previewPlayer===null)
            compare(studio.selectedClipId,clipA)
            compare(editSnapshot(),before)
            compare(proposalFixture.applies,0)
            compare(proposalFixture.discards,0)
            tryVerify(()=>actions[0].activeFocus,2000,"focus returned to preview control")
        }
        function test_explicitApplyAndStale() {
            proposalFixture.setRows([mkProposal("p-a",projectA)])
            reveal()
            let actions=checkActions("p-a")
            const before=editSnapshot()
            // A rejected request isn't labelled complete.
            proposalFixture.accept=false
            mouseClick(actions[1])
            compare(proposalFixture.applies,1)
            tryVerify(()=>actions[1].enabled)
            compare(editSnapshot(),before)
            proposalFixture.accept=true
            mouseClick(actions[1])
            tryCompare(proposalFixture,"applies",2)
            tryVerify(()=>{let a=checkActions("p-a");return !a[0].enabled&&!a[1].enabled&&a[2].enabled})
            compare(item("pendingProposalStatus",item("pendingProposalCard-p-a")).text,"验证中 · 1处修改")
            mouseClick(item("applyPendingProposal-p-a"))
            compare(proposalFixture.applies,2)
            compare(editSnapshot(),before)
            // Mock rejection due to a newer revision: UI must preserve data and
            // permit manual editing and disposal, never retry silently.
            proposalFixture.setState("p-a","stale")
            actions=checkActions("p-a")
            tryVerify(()=>!actions[0].enabled&&!actions[1].enabled&&actions[2].enabled)
            studio.perform("volume",{clipId:clipA,volumeDb:-6})
            tryVerify(()=>Math.abs(studio.project.clips.find(c=>c.id===clipA).volume - Math.pow(10,-.3)) < .0001)
            const after=JSON.stringify(studio.project.clips)
            reveal()
            cap("proposal-stale-manual-edit")
            mouseClick(actions[2])
            tryCompare(proposalFixture,"discards",1)
            tryVerify(()=>!lookup("pendingProposalCard-p-a"))
            compare(JSON.stringify(studio.project.clips),after)
            studio.undo()
            tryVerify(()=>Math.abs(studio.project.clips.find(c=>c.id===clipA).volume - 1) < .0001)
        }
        function test_projectScopeAndMultiProposal() {
            proposalFixture.setRows([mkProposal("p-a",projectA),mkProposal("p-hidden","elsewhere")])
            reveal()
            const actions=checkActions("p-a")
            verify(!lookup("pendingProposalCard-p-hidden"))
            mouseClick(actions[0])
            const dialog=item("pendingProposalPreview")
            tryCompare(dialog,"opened",true)
            tryCompare(proposalFixture,"previews",1)
            studio.goHome()
            tryCompare(dialog,"visible",false)
            tryVerify(()=>dialog.previewPlayer===null)
            studio.newProject("另一个项目")
            const projectB=studio.project.id
            proposalFixture.setRows([mkProposal("p-a",projectA),mkProposal("p-b",projectB)])
            reveal()
            verify(!lookup("pendingProposalCard-p-a"))
            checkActions("p-b")
            // A helper still holding A's card cannot dispatch A from B's UI.
            const editor=item("editingWorkspace")
            compare(editor.proposalBackend.pendingProposal("p-a").projectId,projectA)
            compare(proposalFixture.applies,0)
            compare(proposalFixture.discards,0)
            compare(proposalFixture.previews,1)
        }
        function test_stableCardsNoticesAndManualShortcut() {
            const original=mkProposal("p-a",projectA)
            proposalFixture.setRows([original])
            reveal()
            const card=item("pendingProposalCard-p-a")
            const preview=item("previewPendingProposal-p-a")
            preview.forceActiveFocus()
            for(let i=0;i<8;i++) proposalFixture.setRows([Object.assign({},original)])
            waitForPolish(app.contentItem)
            compare(item("pendingProposalCard-p-a"),card)
            compare(item("previewPendingProposal-p-a"),preview)
            verify(preview.activeFocus,"unrelated notification preserves focus")
            app.showNotice("合成通知测试", "info", 10000)
            const notice=app.notification
            tryVerify(()=>notice.visible)
            const left=card.mapToItem(app.contentItem,0,0).x
            verify(notice.x+notice.width<=left,"notice avoids proposal controls")
            const editor=item("editingWorkspace")
            editor.toggleAssistant()
            tryVerify(()=>!card.visible)
            editor.toggleAssistant()
            reveal()
            tryVerify(()=>card.visible)
            // Genuine keyboard edit while mock proposal remains awaiting user.
            const before=studio.project.clips.find(c=>c.id===clipA).durationMs
            media.seek(300); tryCompare(media,"positionMs",300)
            const timeline=item("timelinePane")
            timeline.forceActiveFocus()
            keyClick(Qt.Key_Q)
            tryVerify(()=>studio.project.clips.find(c=>c.id===clipA).durationMs<before)
            compare(proposalFixture.applies,0)
            // Real proposal host will mark stale at this edit boundary.
            proposalFixture.setState("p-a","stale")
            tryVerify(()=>!item("applyPendingProposal-p-a").enabled)
            cap("proposal-notice-clear-of-card")
            studio.undo()
            tryVerify(()=>studio.project.clips.find(c=>c.id===clipA).durationMs===before)
        }
        function test_previewApplyOnlyOnExplicitAction() {
            proposalFixture.setRows([mkProposal("p-a",projectA)])
            reveal()
            const before=editSnapshot()
            mouseClick(item("previewPendingProposal-p-a"))
            const dialog=item("pendingProposalPreview")
            tryCompare(dialog,"opened",true)
            verify(item("applyPreviewedProposal",dialog.contentItem).enabled)
            proposalFixture.accept=false
            mouseClick(item("applyPreviewedProposal",dialog.contentItem))
            verify(dialog.visible)
            compare(proposalFixture.applies,1)
            proposalFixture.accept=true
            mouseClick(item("applyPreviewedProposal",dialog.contentItem))
            tryCompare(dialog,"visible",false)
            tryVerify(()=>dialog.previewPlayer===null)
            tryCompare(proposalFixture,"applies",2)
            compare(item("pendingProposalStatus",item("pendingProposalCard-p-a")).text,"验证中 · 1处修改")
            compare(editSnapshot(),before)
            // Verification can be cancelled without editing the original.
            reveal()
            mouseClick(item("discardPendingProposal-p-a"))
            tryCompare(proposalFixture,"discards",1)
            tryVerify(()=>!lookup("pendingProposalCard-p-a"))
            compare(editSnapshot(),before)
        }
        function copyThroughTextMenu(view) {
            const editor=view.textView
            const menu=item("textActionsMenu",editor)
            compare(menu.popupType,Popup.Native)
            // The physical platform-native menu remains requested in product.
            // Offscreen deterministic copy/ESC testing uses the overlay fallback.
            menu.popupType=Popup.Item
            mouseClick(view,12,12,Qt.RightButton)
            tryCompare(menu,"opened",true)
            const commands=Array.from({length:menu.count},(_,i)=>menu.itemAt(i))
            mouseClick(commands.find(x=>x.objectName==="selectTextAction"))
            tryCompare(menu,"visible",false)
            mouseClick(view,12,12,Qt.RightButton)
            tryCompare(menu,"opened",true)
            mouseClick(commands.find(x=>x.objectName==="copyTextAction"))
            tryCompare(menu,"visible",false)
            const sink=clipboardProbe
            sink.clear()
            sink.paste()
            compare(sink.text,view.text)
        }
        function test_recognizableTargetsAndRevealIdentifiers() {
            const proposal=mkProposal("p-a",projectA,4)
            const displayName="镜头 A.mp4"
            const rtlName="العربية المختلطة / " + "中文LongName".repeat(180) + " / 文件名.mp4"
            proposal.changes[0]=Object.assign({},proposal.changes[0],{displayName,trackOrdinal:2})
            proposal.changes[1]=Object.assign({},proposal.changes[1],{displayName,track:"video",trackOrdinal:3})
            proposal.changes[2]=Object.assign({},proposal.changes[2],{displayName:rtlName,track:"audio"})
            // Legacy or ambiguous payload: do not invent an ordinal or expose a
            // GUID in place of a missing meaningful name.
            proposal.changes[3]=Object.assign({},proposal.changes[3],{displayName:"",trackOrdinal:null})
            proposalFixture.setRows([proposal])
            for(const mode of ["light","dark"]){
                Ant.Theme.mode=mode
                for(const w of [950,1100,1370]){
                    size(w,640);reveal();checkActions("p-a")
                    const card=item("pendingProposalCard-p-a")
                    compare(item("pendingProposalTarget",card).text,"视频 2 · "+displayName)
                    const summary=item("pendingProposalSummary",card)
                    verify(!summary.text.includes(clipA))
                    verify(summary.text.includes("0:00.000–0:02.400 → 0:00.000–0:01.000"))
                }
            }
            size(950,640);reveal()
            cap("proposal-readable-card-narrow")
            mouseClick(item("previewPendingProposal-p-a"))
            const dialog=item("pendingProposalPreview")
            tryCompare(dialog,"opened",true)
            const list=item("pendingProposalChanges",dialog.contentItem)
            compare(list.count,4)
            const firstTarget=item("pendingProposalTarget-"+clipA,list)
            compare(firstTarget.text,"视频 2 · "+displayName)
            const firstDiff=item("pendingProposalChange-"+clipA,list)
            verify(!firstDiff.text.includes(clipA))
            verify(!lookup("pendingProposalClipId-"+clipA,list))
            const toggle=item("pendingProposalRevealId-"+clipA,list)
            verify(toggle.width>=32&&toggle.height>=32)
            mouseClick(toggle)
            const idField=item("pendingProposalClipId-"+clipA,list)
            tryCompare(idField,"visible",true)
            compare(idField.text,clipA)
            waitForPolish(list)
            const menu=item("textActionsMenu",idField.textView)
            compare(menu.popupType,Popup.Native)
            menu.popupType=Popup.Item
            mouseClick(idField,12,12,Qt.RightButton)
            tryCompare(menu,"opened",true)
            keyClick(Qt.Key_Escape)
            tryCompare(menu,"visible",false)
            verify(dialog.visible)
            menu.popupType=Popup.Native
            copyThroughTextMenu(idField)
            mouseClick(toggle)
            tryVerify(()=>!lookup("pendingProposalClipId-"+clipA,list))
            cap("proposal-readable-identities")
            list.positionViewAtIndex(1,ListView.Beginning)
            waitForPolish(list)
            compare(item("pendingProposalTarget-fixture-caption-1",list).text,"视频 3 · "+displayName)
            list.positionViewAtIndex(2,ListView.Beginning)
            waitForPolish(list)
            const target=item("pendingProposalTarget-fixture-caption-2",list)
            compare(target.text,"音频 · "+rtlName)
            verify(target.height<=52)
            copyThroughTextMenu(target)
            list.positionViewAtIndex(3,ListView.Beginning)
            waitForPolish(list)
            const ambiguous=item("pendingProposalTarget-fixture-caption-3",list)
            compare(ambiguous.text,"字幕")
            verify(!item("pendingProposalChange-fixture-caption-3",list).text.includes("fixture-caption-3"))
            cap("proposal-readable-long-rtl")
            mouseClick(item("closePendingProposalPreview",dialog.contentItem))
            tryCompare(dialog,"visible",false)
            compare(proposalFixture.applies,0)
        }
        function test_longCopyableDiffAndResponsive() {
            proposalFixture.setRows([mkProposal("p-a",projectA,105)])
            reveal()
            for(const mode of ["light","dark"]) {
                Ant.Theme.mode=mode
                for(const w of [950,1100,1370]) {
                    size(w,640);reveal();checkActions("p-a")
                }
            }
            size(950,640);reveal()
            mouseClick(item("previewPendingProposal-p-a"))
            const dialog=item("pendingProposalPreview")
            tryCompare(dialog,"opened",true)
            let list=item("pendingProposalChanges",dialog.contentItem)
            compare(list.count,105)
            list.positionViewAtIndex(1,ListView.Beginning)
            waitForPolish(list)
            const diff=item("pendingProposalChange-fixture-caption-1",list)
            verify(diff.text.includes(originalText+"1"))
            // The text menu keeps the platform-native request. The overlay
            // variant is additionally tested for deterministic Escape stacking
            // when the offscreen platform cannot supply a physical native menu.
            const textActions=item("textActionsMenu",diff.textView)
            compare(textActions.popupType,Popup.Native)
            textActions.popupType=Popup.Item
            mouseClick(diff,12,12,Qt.RightButton)
            tryCompare(textActions,"opened",true)
            keyClick(Qt.Key_Escape)
            tryCompare(textActions,"visible",false)
            verify(dialog.visible)
            mouseClick(diff,12,12,Qt.RightButton)
            tryCompare(textActions,"opened",true)
            const commands=Array.from({length:textActions.count},(_,i)=>textActions.itemAt(i))
            mouseClick(commands.find(x=>x.objectName==="selectTextAction"))
            tryCompare(textActions,"visible",false)
            mouseClick(diff,12,12,Qt.RightButton)
            tryCompare(textActions,"opened",true)
            mouseClick(commands.find(x=>x.objectName==="copyTextAction"))
            tryCompare(textActions,"visible",false)
            const sink=clipboardProbe
            sink.clear()
            sink.paste()
            compare(sink.text,diff.text)
            verify(diff.height<=168)
            const input=diff.textView
            verify(input.readOnly&&input.selectByMouse)
            input.forceActiveFocus(); input.selectAll()
            compare(input.selectedText,diff.text)
            // Actual Qt text selection retains uncropped mixed language & URL.
            const end=diff.mapToItem(dialog.contentItem,0,0)
            verify(end.x>=0&&end.x+diff.width<=dialog.contentItem.width+1)
            for(const name of ["applyPreviewedProposal","discardPreviewedProposal","closePendingProposalPreview"]) {
                const button=item(name,dialog.contentItem)
                verify(button.width>=32&&button.height>=32)
                const at=button.mapToItem(dialog.contentItem,0,0)
                verify(at.y+button.height<=dialog.contentItem.height+1)
            }
            cap("proposal-dark-long-detail-narrow")
            mouseClick(item("closePendingProposalPreview",dialog.contentItem))
            tryCompare(dialog,"visible",false)
            compare(proposalFixture.applies,0)
        }
    }
}
