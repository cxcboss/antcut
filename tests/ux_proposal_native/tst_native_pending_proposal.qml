// Requires a fresh real pending_proposal_flow --fixture database and the
// native inspector driver that declares testFixtureProjectId/ProposalId.
// No simulated proposal backend or provider replies are used in this test.
import QtQuick
import QtQuick.Controls.Basic
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1100; height: 720; visible: true }
    TestCase {
        name: "PendingProposalNative"
        when: windowShown
        function visual(parent,name) {
            if (!parent) return null
            if (parent.objectName===name) return parent
            for(const child of (parent.children||[])) {
                const found=visual(child,name)
                if (found)return found
            }
            return null
        }
        function lookup(name,base=app){return findChild(base,name) || visual(base.contentItem||base,name)}
        function item(name,base=app){
            tryVerify(()=>!!lookup(name,base),7000,name)
            return lookup(name,base)
        }
        function cap(name){if(captureDirectory)grabImage(app.contentItem).save(captureDirectory+"/"+name+".png")}
        function reveal(){
            const thread=item("assistantConversation")
            thread.showLatest()
            waitForPolish(thread)
            tryVerify(()=>thread.atYEnd,5000)
        }
        function openFixture(){
            verify(typeof testFixtureProjectId!=="undefined" && !!testFixtureProjectId,
                    "native fixture must be generated and supplied")
            verify(typeof testFixtureProposalId!=="undefined" && !!testFixtureProposalId)
            studio.openProject(testFixtureProjectId)
            tryVerify(()=>studio.project.id===testFixtureProjectId,10000)
            const editor=item("editingWorkspace")
            verify(editor.proposalBackend===studio,"actual Studio API, not fixture mock")
            if(!editor.assistantVisible)editor.toggleAssistant()
            tryVerify(()=>studio.pendingProposals.some(p=>p.id===testFixtureProposalId))
            tryVerify(()=>!studio.busy,10000,"待确认不锁定原编辑工作台")
            const proposal=studio.pendingProposal(testFixtureProposalId)
            compare(proposal.state,"pending")
            verify(proposal.changeCount>0)
            reveal()
            compare(item("pendingProposalStatus",item("pendingProposalCard-"+proposal.id)).text,
                    "待应用 · "+proposal.changeCount+"处修改")
            tryVerify(()=>!media.preparingTimeline&&media.durationMs>0,12000)
            return proposal
        }
        function openPreview(id){
            reveal()
            // The new scope guard disables actions until the thread's next
            // real layout/history turn. Wait for the correct active card
            // rather than using a stale delegate immediately after reopen.
            const buttonName="previewPendingProposal-"+id
            tryVerify(()=>{const candidate=lookup(buttonName);return !!candidate&&candidate.visible&&candidate.enabled},
                      1500,"reopened proposal must be actionable promptly")
            mouseClick(item(buttonName))
            const popup=item("pendingProposalPreview")
            tryCompare(popup,"opened",true)
            tryVerify(()=>popup.previewPlayer&&popup.previewPlayer!==media,5000)
            return popup
        }
        function clips(){return JSON.parse(JSON.stringify(studio.project.clips))}
        function sameClips(expected){compare(JSON.stringify(clips()),JSON.stringify(expected))}
        function clipBy(rows,id){return rows.find(c=>c.id===id)}
        function validateActualDiff(before,after,changes){
            const targets=new Set(changes.map(c=>c.clipId))
            for(const c of before)if(!targets.has(c.id))compare(clipBy(after,c.id),c)
            for(const c of after)verify(!!clipBy(before,c.id),"no unexpected clip creation")
            for(const diff of changes){
                const oldClip=clipBy(before,diff.clipId),newClip=clipBy(after,diff.clipId)
                verify(!!oldClip)
                if(diff.afterStartMs===undefined||diff.afterStartMs===null){
                    verify(!newClip)
                    continue
                }
                verify(!!newClip)
                for(const key of ["StartMs","DurationMs","InMs","Text","Volume","FadeInMs","FadeOutMs"]){
                    const attr=key[0].toLowerCase()+key.slice(1)
                    for(const row of [[oldClip,diff["before"+key]],[newClip,diff["after"+key]]])
                        if(row[1]!==undefined&&row[1]!==null)compare(row[0][attr],row[1],diff.clipId+" "+attr)
                }
            }
        }
        function test_applyColdProposal(){
            const proposal=openFixture()
            const before=clips(), pid=studio.project.id
            const targetCard=item("pendingProposalTarget",item("pendingProposalCard-"+proposal.id))
            compare(targetCard.text,"视频 2 · blue.mp4")
            cap("native-proposal-readable-card")
            const mainDuration=media.durationMs
            media.seek(250)
            tryCompare(media,"positionMs",250)
            let preview=openPreview(proposal.id)
            tryVerify(()=>preview.previewPlayer.durationMs===proposal.durationAfterMs,12000,"real proposal duration")
            compare(media.durationMs,mainDuration)
            compare(media.positionMs,250)
            sameClips(before)
            const changes=item("pendingProposalChanges",preview.contentItem)
            compare(changes.count,proposal.changes.length)
            const change=proposal.changes[0]
            const first=item("pendingProposalChange-"+change.clipId,changes)
            // The actual synthetic fixture targets the second uniquely timed
            // video. Its real name/ordinal must be provided by the host.
            compare(change.displayName,"blue.mp4")
            compare(change.trackOrdinal,2)
            const title=item("pendingProposalTarget-"+change.clipId,changes)
            compare(title.text,"视频 2 · blue.mp4")
            verify(!first.text.includes(change.clipId))
            verify(!lookup("pendingProposalClipId-"+change.clipId,changes))
            const revealId=item("pendingProposalRevealId-"+change.clipId,changes)
            mouseClick(revealId)
            const idField=item("pendingProposalClipId-"+change.clipId,changes)
            tryCompare(idField,"visible",true)
            compare(idField.text,change.clipId)
            waitForPolish(changes)
            cap("native-proposal-id-expanded")
            idField.textView.forceActiveFocus()
            idField.textView.selectAll()
            compare(idField.textView.selectedText,change.clipId)
            mouseClick(revealId)
            tryVerify(()=>!lookup("pendingProposalClipId-"+change.clipId,changes))
            console.info("PROPOSAL_NATIVE_READABLE_IDENTITY",change.displayName,change.trackOrdinal)
            preview.previewPlayer.seek(700)
            tryVerify(()=>preview.previewPlayer.positionMs>=690)
            compare(media.positionMs,250)
            if(nativePlaybackAvailable){
                mouseClick(item("pendingProposalPlay",preview.contentItem))
                tryVerify(()=>preview.previewPlayer.hasPreviewFrame,6000)
            }
            console.info("PROPOSAL_ACTUAL_NATIVE_PREVIEW",preview.previewPlayer.durationMs,
                         media.durationMs,preview.previewPlayer.hasPreviewFrame)
            cap("native-proposal-review")
            // A different project must never keep or apply A's open review.
            studio.goHome()
            tryCompare(preview,"visible",false)
            tryVerify(()=>preview.previewPlayer===null)
            studio.newProject("隔离UI验证项目B")
            const other=studio.project.id
            compare(studio.pendingProposals.length,0)
            verify(!lookup("pendingProposalCard-"+proposal.id))
            studio.openProject(pid)
            tryVerify(()=>studio.project.id===pid)
            sameClips(before)
            tryVerify(()=>studio.pendingProposal(proposal.id).state==="pending")
            preview=openPreview(proposal.id)
            tryVerify(()=>preview.previewPlayer.durationMs===proposal.durationAfterMs,12000)
            const baselineRevision=studio.project.revision
            mouseClick(item("applyPreviewedProposal",preview.contentItem))
            tryCompare(preview,"visible",false)
            tryVerify(()=>!studio.pendingProposal(proposal.id).id,30000,"receipt applied and removed from pending")
            tryVerify(()=>studio.project.revision===baselineRevision+1,10000)
            const after=clips()
            verify(JSON.stringify(before)!==JSON.stringify(after))
            validateActualDiff(before,after,proposal.changes)
            tryVerify(()=>media.durationMs===proposal.durationAfterMs,15000)
            verify(!lookup("pendingProposalCard-"+proposal.id))
            tryVerify(()=>studio.messages.some(m=>m.role==="assistant"&&m.text.includes("方案已应用")),10000)
            const appliedReply=studio.messages.filter(m=>m.role==="assistant"&&m.text.includes("方案已应用")).pop()
            reveal()
            tryVerify(()=>!!lookup("chatBubble-"+appliedReply.id),5000)
            waitForPolish(app.contentItem)
            cap("native-proposal-applied")
            studio.undo()
            tryVerify(()=>JSON.stringify(clips())===JSON.stringify(before),10000,"single undo restores original")
            tryVerify(()=>media.durationMs===mainDuration,10000)
            // Applied records are terminal; undo does not resurrect the action.
            verify(!studio.pendingProposal(proposal.id).id)
            studio.openProject(other)
            tryVerify(()=>studio.project.id===other)
            compare(studio.project.clips.length,0)
            console.info("PROPOSAL_ACTUAL_NATIVE_APPLY_AND_UNDO",baselineRevision,proposal.changeCount)
        }
        function test_manualEditStalesProposal(){
            const proposal=openFixture()
            const before=clips()
            const untouched=before.find(c=>c.track==="video"&&!proposal.changes.some(p=>p.clipId===c.id))
                          || before.find(c=>c.track==="video")
            verify(untouched&&untouched.durationMs>500)
            studio.selectedClipId=untouched.id
            const editor=item("editingWorkspace")
            const timeline=item("timelinePane")
            media.seek(untouched.startMs+400)
            tryCompare(media,"positionMs",untouched.startMs+400)
            timeline.forceActiveFocus()
            keyClick(Qt.Key_Q)
            tryVerify(()=>studio.project.clips.find(c=>c.id===untouched.id).durationMs<untouched.durationMs,
                      10000,"actual manual keyboard trim remains available")
            const manual=clips()
            tryVerify(()=>studio.pendingProposal(proposal.id).state==="stale",10000)
            reveal()
            const card=item("pendingProposalCard-"+proposal.id)
            tryCompare(item("pendingProposalStatus",card),"text",
                       "已过期 · "+proposal.changeCount+"处修改")
            verify(!item("applyPendingProposal-"+proposal.id,card).enabled)
            verify(!item("previewPendingProposal-"+proposal.id,card).enabled)
            mouseClick(item("applyPendingProposal-"+proposal.id,card))
            sameClips(manual)
            cap("native-proposal-stale")
            mouseClick(item("discardPendingProposal-"+proposal.id,card))
            tryVerify(()=>!studio.pendingProposal(proposal.id).id,15000)
            sameClips(manual)
            studio.undo()
            tryVerify(()=>JSON.stringify(clips())===JSON.stringify(before),10000)
            verify(!studio.pendingProposal(proposal.id).id)
            console.info("PROPOSAL_ACTUAL_NATIVE_MANUAL_STALE_DISCARD",true)
        }
    }
}
