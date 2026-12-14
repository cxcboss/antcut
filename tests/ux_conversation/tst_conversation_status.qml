// Real Qt presentation tests against synthetic job-state inputs. This suite
// does not emulate the provider's answer; actual host terminal delivery and
// persistence are independently exercised by the cold conversation fixture.
import QtQuick
import QtQuick.Controls.Basic
import QtTest
import "../../ui" as Ant
import "../../ui/JobState.js" as JobState

Item {
    Ant.Main { id: app; width: 950; height: 640; visible: true }
    Ant.JobStatusLabel {
        id: labelFixture
        parent: app.contentItem
        visible: false
        job: ({})
    }

    TestCase {
        name: "NaturalConversationPresentation"
        when: windowShown
        property string pid: ""
        property string cid: ""
        property string jobId: "terminal-presentation-fixture"
        function lookup(name) {
            return findChild(app.contentItem, name) || findChild(app, name)
        }
        function item(name) {
            tryVerify(() => !!lookup(name), 6000, name)
            return lookup(name)
        }
        function cap(name) {
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        function scope() {
            const editor = item("editingWorkspace")
            if (!editor.assistantVisible) editor.toggleAssistant()
            tryVerify(() => item("assistantConversation").visible && item("assistantConversation").opacity===1)
            app.requestActivate()
            waitForPolish(app.contentItem)
        }
        function status(state, progress = 1, stage = "plan") {
            inspectorFixture.setEditJobStatus(jobId, pid, state, progress, stage)
        }
        function filter(label) {
            const select = item("managerJobFilter")
            tryVerify(() => select.visible)
            // Uses the real ComboBox popup and scroll positioning, not a
            // synthetic filter evaluator.
            mouseClick(select)
            tryVerify(() => select.popup.opened)
            const index = select.find(label)
            verify(index >= 0)
            const list = select.popup.contentItem
            list.positionViewAtIndex(index, ListView.Contain)
            list.forceLayout()
            tryVerify(() => !!list.itemAtIndex(index))
            mouseClick(list.itemAtIndex(index))
            tryCompare(select.popup, "visible", false)
            compare(select.currentText, label)
        }
        function init() {
            studio.activeConnectionId = "local"
            studio.newProject("自然对话终态验收")
            pid = studio.project.id
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.filter(c => c.track === "video").length === 1, 15000)
            cid = studio.project.clips[0].id
            studio.selectedClipId = cid
            scope()
        }
        function cleanup() {
            status("")
            studio.goHome()
            Ant.Theme.mode = "system"
            app.dismissNotice()
            waitForPolish(app.contentItem)
        }
        function test_statusSemantics_data() {
            return [
                {tag:"question", job:{status:"awaiting_input",phase:"待补充", progress:1,reply:"保留哪一段？"}, label:"待补充",color:"secondary",progress:false,completed:false},
                {tag:"answer", job:{status:"completed",phase:"已答复",typedReadOnlyAnswer:true,progress:1,index:7,sourcePath:"synthetic"}, label:"已答复",color:"secondary",progress:false,completed:false},
                {tag:"answerByFlag", job:{status:"completed",typedReadOnlyAnswer:true},label:"已答复",color:"secondary",progress:false,completed:false},
                {tag:"confirmation", job:{status:"awaiting_confirmation",phase:"待确认",progress:1},label:"待确认",color:"secondary",progress:false,completed:false},
                {tag:"savedPrefix", job:{status:"failed",phase:"部分已保存",outcomePartial:true,error:"剩余镜头尚未修改"},label:"部分已保存",color:"warning",progress:true,completed:false},
                {tag:"failed",job:{status:"failed",phase:"未执行",error:"合成错误"},label:"失败",color:"danger",progress:true,completed:false},
                {tag:"edit",job:{status:"completed",phase:"已完成",index:1,progress:1},label:"已完成",color:"success",progress:true,completed:true},
                {tag:"cancelled",job:{status:"cancelled",phase:"已取消"},label:"已取消",color:"secondary",progress:true,completed:false},
                {tag:"paused",job:{status:"paused",phase:"已暂停"},label:"已暂停",color:"warning",progress:true,completed:false}
            ]
        }
        function test_statusSemantics(row) {
            for (const appearance of ["light","dark"]) {
                Ant.Theme.mode = appearance
                labelFixture.job = row.job
                tryCompare(labelFixture, "text", row.label)
                compare(labelFixture.color, Ant.Theme[row.color])
                // Keep the user-visible color test independent of progress
                // semantic rules and never infer edit writes from reply text.
                compare(JobState.showEditProgress(row.job), row.progress)
                compare(JobState.isEditComplete(row.job), row.completed)
                if (row.job.phase === row.label && !row.job.error) compare(JobState.detail(row.job), "")
            }
        }
        function test_pendingInputUnlocksAndNoRetry() {
            const shield = item("assistantEditShield"), thread = item("assistantConversation")
            status("running",.3)
            tryCompare(shield,"blocksInput",true)
            tryVerify(() => !!lookup("chatBubble-live/" + jobId))
            status("awaiting_input")
            tryCompare(shield,"blocksInput",false)
            verify(!shield.succeeded)
            tryVerify(() => !lookup("chatBubble-live/" + jobId))
            verify(!item("chatInterrupt").visible)
            verify(!studio.busy)
            const oldRevision = studio.project.revision
            studio.perform("trim",{clipId:cid,inMs:0,durationMs:750})
            tryVerify(() => studio.project.clips.find(c=>c.id===cid).durationMs === 750)
            verify(studio.project.revision > oldRevision)
            const edited = JSON.stringify(studio.project.clips)
            const draft = item("assistantDraft"), send = item("assistantSend")
            const longDraft = "第二段，保留前一秒。\n" + "Mixed中English한국어 العربية" + "abc".repeat(1000)
            draft.forceActiveFocus(); draft.text=longDraft
            for (const [w,h,appearance] of [[950,640,"light"],[1100,700,"dark"],[1370,850,"light"]]) {
                app.width=w; app.height=h; Ant.Theme.mode=appearance
                tryVerify(()=>app.contentItem.width===w && app.contentItem.height===h)
                waitForPolish(app.contentItem)
                verify(send.width>=32 && send.height>=32 && send.enabled)
                const pt=send.mapToItem(app.contentItem,0,0)
                verify(pt.x>=0 && pt.y>=0 && pt.x+send.width<=w+1 && pt.y+send.height<=h+1)
                verify(item("assistantDraftScroll").height <= 200)
                compare(draft.text,longDraft)
            }
            draft.forceActiveFocus(); draft.selectAll()
            inspectorFixture.enterText(draft,"保留前一秒")
            inspectorFixture.journeyPreedit(draft,"合成组合态")
            tryCompare(draft,"inputMethodComposing",true)
            tryCompare(send,"enabled",false)
            const oldMessages=studio.messages.length
            inspectorFixture.confirm(draft)
            keyClick(Qt.Key_Escape)
            compare(studio.messages.length,oldMessages)
            compare(JSON.stringify(studio.project.clips),edited)
            inspectorFixture.journeyPreedit(draft,"")
            tryCompare(draft,"inputMethodComposing",false)
            tryCompare(send,"enabled",true)
            compare(studio.jobSummaryById(jobId).status,"awaiting_input")
            compare(draft.text,"保留前一秒")
            compare(studio.draft(),"保留前一秒")
            // A second unfinished composition is deliberately left active
            // while the project changes; it cannot be persisted into B.
            draft.forceActiveFocus()
            inspectorFixture.journeyPreedit(draft,"不可跨项目")
            tryCompare(draft,"inputMethodComposing",true)
            studio.goHome()
            studio.newProject("另一个项目")
            const pendingDraft = item("assistantDraft"), pendingSend = item("assistantSend")
            // Before the coalesced scope switch finishes, a retained draft
            // from A must not be eligible for a send in B.
            if (pendingDraft.text.length) {
                verify(!pendingSend.enabled)
                compare(pendingDraft.opacity,0)
                verify(!pendingDraft.enabled)
                pendingSend.clicked()
                compare(studio.messages.length,0)
            }
            scope()
            tryCompare(item("assistantDraft"),"text","")
            compare(studio.draft(),"")
            verify(!lookup("chatBubble-live/"+jobId))
            verify(!item("assistantEditShield").blocksInput)
            studio.openProject(pid); scope()
            tryCompare(item("assistantDraft"),"text","保留前一秒")
            compare(JSON.stringify(studio.project.clips),edited)
            compare(studio.jobSummaryById(jobId).status,"awaiting_input")
            compare(studio.messages.length,oldMessages)
        }
        function test_jobManagerWaitingAndFailures() {
            status("awaiting_input")
            studio.goHome()
            mouseClick(item("libraryNav-全部项目"))
            const search=item("libraryProjectSearch")
            search.text="自然对话终态验收"
            tryCompare(item("libraryProjectStatus-"+pid),"text","待补充")
            mouseClick(item("libraryNav-批量任务"))
            app.dismissNotice()
            tryVerify(()=>!app.notification.visible)
            waitForPolish(app.contentItem)
            const badge=item("libraryJobStatus-"+jobId)
            tryCompare(badge,"text","待补充")
            compare(badge.color, Ant.Theme.secondary)
            verify(!item("managerJobRetry-"+jobId).visible)
            verify(!item("managerJobCancel-"+jobId).visible)
            verify(!item("managerJobProgress-"+jobId).visible)
            cap("awaiting-input-job-manager")
            filter("待补充")
            tryCompare(item("libraryJobStatus-"+jobId),"text","待补充")
            filter("已完成")
            tryVerify(() => !lookup("libraryJobStatus-"+jobId))
            filter("全部")
            status("awaiting_confirmation")
            tryCompare(item("libraryJobStatus-"+jobId),"text","待确认")
            verify(!item("managerJobProgress-"+jobId).visible)
            verify(!item("managerJobRetry-"+jobId).visible)
            status("failed",.25)
            tryCompare(item("libraryJobStatus-"+jobId),"text","失败")
            compare(item("libraryJobStatus-"+jobId).color,Ant.Theme.danger)
            verify(item("managerJobRetry-"+jobId).visible)
            status("completed")
            tryCompare(item("libraryJobStatus-"+jobId),"text","已完成")
            compare(item("libraryJobStatus-"+jobId).color,Ant.Theme.success)
            verify(item("managerJobProgress-"+jobId).visible)
            verify(!item("managerJobRetry-"+jobId).visible)
        }
    }
}
