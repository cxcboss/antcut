import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }

    TestCase {
        id: chatTest
        name: "ChatPresentation"
        when: windowShown
        property bool sawRunningStep: false
        property bool stopDuringDispatch: false

        Connections {
            target: studio
            function onJobsChanged() {
                if (chatTest.stopDuringDispatch && studio.busy && !studio.activeJobsView.some(job => job.projectId === studio.project.id)) {
                    chatTest.stopDuringDispatch = false
                    chatTest.findChild(app.contentItem, "chatInterrupt").clicked()
                }
                if (studio.activeAssistantMessages.some(m => m.execution?.steps?.some(s => s.status === "running")))
                    chatTest.sawRunningStep = true
            }
        }

        function item(name) {
            tryVerify(() => !!findChild(app.contentItem, name), 2000, name)
            return findChild(app.contentItem, name)
        }

        function attachmentText(bubble, index) {
            const chip = findChild(bubble, "chatAttachment-" + index)
            return chip ? findChild(chip, "chatAttachmentLabel").text : ""
        }

        function test_continuousPanels() {
            studio.newProject("面板同步开合")
            const editor = item("editingWorkspace")
            const toggle = item("toggleAssistantDock")
            const dock = item("assistantDock"), pane = item("projectAssistantPane")
            const work = item("workArea")
            app.requestActivate()
            tryCompare(toggle, "visible", true)
            waitForPolish(app.contentItem)
            verify(waitForRendering(toggle))
            if (!editor.assistantVisible) mouseClick(toggle)
            tryCompare(dock, "reveal", 1)
            waitForPolish(app.contentItem)
            const opened = work.width, width = pane.width, full = work.width + dock.width + 6
            const verifySlide = opening => {
                let previous = work.width, intermediate = 0
                mouseClick(toggle)
                compare(editor.assistantVisible, opening)
                for (let i=0; i<60; ++i) {
                    wait(12)
                    const now = work.width
                    verify(opening ? now <= previous + 1 : now >= previous - 1, "工作台宽度反跳")
                    verify(Math.abs(width - pane.width) <= 1, "对话内容被挤压重排")
                    if (now > opened+3 && now < full-3 && previous !== now) ++intermediate
                    previous = now
                    if (dock.reveal === (opening ? 1 : 0)) break
                }
                tryCompare(work, "width", opening ? opened : full)
                if (!studio.reduceMotion) verify(intermediate >= 3, "缺少连续的工作台宽度变化 " + intermediate)
            }
            verifySlide(false)
            verifySlide(true)
            mouseClick(toggle)
            wait(100)
            mouseClick(toggle)
            tryCompare(dock, "reveal", 1)
            tryCompare(work, "width", opened)
            const jobId = "film-motion-test", pid = studio.projectId
            inspectorFixture.setEditJobStatus(jobId, pid, "running", .1, "plan", true)
            try {
                const panel = findChild(pane, "filmTaskPlan"), header = findChild(pane, "filmProgressHeader")
                tryCompare(panel, "visible", true)
                tryCompare(header, "text", "需求清单  ·  选择镜头和编写文案")
                waitForPolish(app.contentItem)
                verify(waitForRendering(header))
                tryCompare(panel, "height", header.height)
                const closed = panel.height
                mouseClick(header)
                compare(pane.checklistOpen, true)
                if (!studio.reduceMotion) tryVerify(() => panel.height > closed && panel.height < closed + panel.listHeight)
                tryCompare(panel, "reveal", 1)
                const steps = findChild(pane, "filmTaskSteps"), first = steps.itemAtIndex(0)
                verify(!!first)
                inspectorFixture.setEditJobStatus(jobId, pid, "running", .4, "plan", true)
                wait(70)
                compare(first, steps.itemAtIndex(0))
                mouseClick(header)
                wait(60)
                mouseClick(header)
                tryCompare(panel, "reveal", 1)
                mouseClick(header)
                tryCompare(panel, "height", closed)
                tryCompare(steps, "visible", false)
            } finally {
                inspectorFixture.setEditJobStatus(jobId, pid, "")
            }
        }
        function test_assistantShortcutFocus() {
            studio.newProject("工作台键盘焦点")
            const pid = studio.projectId
            const editor = item("editingWorkspace")
            if (!editor.assistantVisible) mouseClick(item("toggleAssistantDock"))
            tryCompare(item("assistantDock"), "reveal", 1)
            const draft = item("assistantDraft")
            const timeline = item("timelinePane")
            app.requestActivate()
            tryCompare(app, "active", true)
            waitForPolish(app.contentItem)
            verify(waitForRendering(draft))
            function focusChat() {
                mouseMove(draft, draft.width / 2, draft.height / 2)
                mouseClick(draft)
                tryCompare(draft, "activeFocus", true)
            }
            inspectorFixture.startLogFolderCheck()
            const job = "hover-lock"
            try {
                focusChat()
                const unsent = "这条先不发"
                inspectorFixture.enterText(draft, unsent)
                compare(draft.text, unsent)
                for (const name of ["timelinePane", "playerPane", "mediaBinPane", "inspectorPane"]) {
                    const pane = item(name)
                    verify(pane.visible, name)
                    mouseMove(pane, pane.width / 2, pane.height / 2)
                    keyClick(Qt.Key_B)
                    verify(timeline.blade, name)
                    keyClick(Qt.Key_A)
                    verify(!timeline.blade)
                    compare(draft.text, unsent)
                    tryCompare(item("assistantIdleShade"), "visible", true)
                    focusChat()
                    tryCompare(item("assistantIdleShade"), "visible", false)
                }
                verify(inspectorFixture.projectLogContains("editor.focus_transfer", "result", "transferred"))
                timeline.forceActiveFocus()
                tryCompare(item("assistantIdleShade"), "visible", true)
                keyClick(Qt.Key_Return)
                compare(studio.messages.length, 0)
                focusChat()
                inspectorFixture.journeyPreedit(draft, "拼音")
                mouseMove(timeline, 80, 40)
                verify(draft.activeFocus && draft.inputMethodComposing)
                inspectorFixture.journeyPreedit(draft, "")
                mouseMove(timeline, 90, 40)
                verify(!draft.activeFocus)
                focusChat()
                keyClick(Qt.Key_A, Qt.ControlModifier)
                compare(draft.selectedText, unsent)
                inspectorFixture.setEditJobStatus(job, pid, "running", .2, "execute")
                tryCompare(editor, "interactionLocked", true)
                mouseMove(timeline, 80, 40)
                mouseClick(timeline, 80, 40)
                verify(inspectorFixture.projectLogContains("editor.focus_transfer", "reason", "interaction_locked"))
                verify(draft.activeFocus)
                compare(draft.text, unsent)
            } finally {
                inspectorFixture.setEditJobStatus(job, pid, "")
                inspectorFixture.stopLogFolderCheck()
                studio.goHome()
            }
        }

        function test_modelMenuAndDefaults() {
            studio.goHome()
            const make = (id, name) => studio.saveConnection({id:id, kind:"api", name:name,
                endpoint:"http://127.0.0.1:1/v1", model:"first", visionAuto:false})
            verify(make("picker-a","较早添加"))
            verify(make("picker-b","最近添加"))
            verify(make("picker-a","修改较早添加的名称"))
            verify(studio.saveChatModels("picker-b",["first","second"]))
            app.showManager("模型连接")
            tryVerify(()=>!!app.managerPanel && app.managerPanel.connectionRows.length >= 4)
            const rows=app.managerPanel.connectionRows
            compare(rows[0].id,"picker-b")
            compare(rows[1].id,"picker-a")
            compare(rows[rows.length-1].kind,"local")
            if (captureDirectory) { wait(150); grabImage(app.contentItem).save(captureDirectory+"/groups.png") }
            app.closeManager()
            tryCompare(findChild(app,"managementDialog"),"visible",false)
            function pick(panel, model) {
                const button=findChild(panel,"chatConnectionChoice")
                tryVerify(()=>button.visible && button.width>=32 && button.height>=32)
                const icon=button.glyph
                verify(!!icon && !button.text)
                waitForPolish(app.contentItem)
                verify(waitForRendering(button))
                wait(280)
                mouseClick(button)
                const menu=button.popup
                tryCompare(menu,"opened",true)
                compare(menu.apiList.count,button.count+1)
                function hover(index, id, count) {
                    tryVerify(()=>!!menu.apiList.itemAtIndex(index),400,"provider "+index+" height "+menu.apiList.height)
                    const provider=menu.apiList.itemAtIndex(index)
                    mouseMove(provider,provider.width/2,provider.height/2)
                    tryVerify(()=>menu.current?.id===id,300)
                    tryCompare(menu.modelList,"count",count,300)
                    tryVerify(()=>!!menu.modelList.itemAtIndex(0),300)
                    const labels=menu.current.items.map(row=>row.label)
                    compare(new Set(labels).size,count)
                }
                compare(menu.apiList.itemAtIndex(0).text,"最近添加")
                hover(0,"picker-b",3)
                hover(1,"picker-a",2)
                hover(0,"picker-b",3)
                const sub=menu.modelList
                if (captureDirectory) { wait(150); grabImage(app.contentItem).save(captureDirectory+"/menu-"+model+".png") }
                const target=sub.itemAtIndex(sub.itemAtIndex(0).text===model ? 0:1)
                compare(target.text,model)
                mouseClick(target)
                tryCompare(menu,"visible",false)
                tryCompare(button,"selectedModel",model)
                compare(button.glyph,icon)
                verify(button.hint.includes(model))
                return button
            }
            const home=pick(item("projectLibraryChat"),"second")
            studio.newProject("模型测试 A")
            const pid=studio.projectId
            const editor=item("editingWorkspace")
            if(!editor.assistantVisible) mouseClick(item("toggleAssistantDock"))
            const button=pick(editor,"first")
            const running = "model-choice-while-busy"
            try {
                inspectorFixture.setEditJobStatus(running,pid,"running",.12)
                tryVerify(()=>studio.busy)
                for(let round=0;round<3;++round) {
                    inspectorFixture.setEditJobStatus(running,pid,"running",.2+round*.2)
                    pick(editor,round===1?"second":"first")
                }
            } finally {
                inspectorFixture.setEditJobStatus(running,pid,"")
            }
            studio.newProject("模型测试 B")
            tryCompare(button,"connectionId","picker-b")
            compare(button.selectedModel,"first")
            pick(editor,"second")
            studio.openProject(pid)
            tryCompare(button,"selectedModel","second")
            pick(editor,"first")
            studio.goHome()
            tryCompare(home,"selectedModel","second")
            studio.deleteConnection("picker-a")
            studio.deleteConnection("picker-b")
            tryCompare(home,"connectionId","local")
        }

        function test_stopDuringDispatch() {
            studio.newProject("中断准备中的消息")
            const draft = item("assistantDraft")
            const button = item("assistantSend")
            tryVerify(() => !!item("assistantStyleStarter").visible)
            stopDuringDispatch = true
            draft.text = "请准备这条剪辑任务"
            button.clicked()
            tryVerify(() => !stopDuringDispatch && !studio.busy)
            compare(studio.messages[0].status, "stopped")
            verify(!studio.activeJobsView.some(job => job.projectId === studio.project.id))
            draft.text = "稍后处理这条"
            button.clicked()
            compare(studio.messages[1].status, "pending")
            studio.goHome()
        }

        function test_sendKeepsRejectedDraftAndPreventsDuplicate() {
            studio.newProject("聊天发送验收")
            const draft = item("assistantDraft")
            const button = item("assistantSend")
            const thread = item("assistantConversation")
            tryVerify(() => !!item("assistantStyleStarter").visible)
            studio.attachUrls([fixtureFiles[0]])
            const attachment = studio.attachments[0].id
            const rejected = "API key: synthetic-test-only-001"
            draft.text = rejected
            button.clicked()
            compare(draft.text, rejected)
            compare(studio.attachments[0].id, attachment)
            compare(thread.count, 0)
            verify(studio.error.includes("首页"))

            studio.stopTask()
            const prompt = "给当前视频做个剪辑计划"
            draft.text = prompt
            button.clicked()
            button.clicked()
            compare(draft.text, "")
            compare(studio.attachments.length, 0)
            compare(thread.count, 1)
            const sent = JSON.parse(thread.model.get(0).payload)
            compare(sent.text, prompt)
            compare(sent.attachments[0].id, attachment)
            compare(studio.messages.length, 1)
            studio.goHome()
        }

        function test_livePlanningDisclosure() {
            studio.newProject("实时编排验收")
            const pid = studio.project.id
            const jobId = "live-planning-fixture"
            inspectorFixture.setEditJobStatus(jobId, pid, "running")
            try {
                const disclosure = item("chatDetails-live/" + jobId)
                tryCompare(disclosure, "checked", true)
                verify(item("chatExecution-live/" + jobId).visible)
                app.requestActivate()
                waitForPolish(app.contentItem)
                verify(waitForRendering(disclosure))
                mouseClick(disclosure)
                tryCompare(disclosure, "checked", false)
                inspectorFixture.setEditJobStatus(jobId, pid, "running")
                tryCompare(disclosure, "checked", false)
                mouseClick(disclosure)
                tryCompare(disclosure, "checked", true)
                verify(item("chatExecution-live/" + jobId).visible)
            } finally {
                inspectorFixture.setEditJobStatus(jobId, pid, "")
            }
        }

        function test_historicalAttachmentsBelongToTheirMessage() {
            studio.newProject("附件项目原名")
            const projectId = studio.project.id
            studio.goHome()
            studio.perform("addFolder", {name: "附件文件夹"})
            const folder = studio.folders.find(entry => entry.name === "附件文件夹")
            verify(!!folder)
            studio.attachProject(projectId)
            studio.attachFolder(folder.id)
            studio.attachUrls([fixtureFiles[0]])
            studio.setAttachmentRole(studio.attachments[2].id, "reference")
            studio.send("列出项目以验证消息附件")
            const sent = studio.messages.filter(entry => entry.role === "user").pop()
            compare(sent.attachments.length, 3)
            compare(studio.attachments.length, 0)
            const first = item("chatBubble-" + sent.id)
            tryVerify(() => !!findChild(first, "chatAttachment-0"), 2000)
            compare(attachmentText(first, 0), "项目 · 附件项目原名")
            compare(attachmentText(first, 1), "文件夹 · 附件文件夹")
            verify(attachmentText(first, 2).startsWith("视频 · ") && attachmentText(first, 2).endsWith(" · 参考"))
            tryVerify(() => !studio.busy, 10000)

            studio.openProject(projectId)
            studio.perform("rename", {name: "附件项目新名"})
            studio.goHome()
            studio.attachProject(projectId)
            studio.send("列出项目以验证第二条消息附件")
            const next = studio.messages.filter(entry => entry.role === "user").pop()
            const second = item("chatBubble-" + next.id)
            tryVerify(() => !!findChild(second, "chatAttachment-0"))
            compare(attachmentText(second, 0), "项目 · 附件项目新名")
            verify(!findChild(second, "chatAttachment-1"))
            compare(attachmentText(item("chatBubble-" + sent.id), 0), "项目 · 附件项目原名")
            tryVerify(() => !studio.busy, 10000)
        }

        function test_messageAlignmentAndExecutionDetails() {
            sawRunningStep = false
            studio.activeConnectionId = "local"
            studio.newProject("对话展示验收")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 12000)
            studio.selectedClipId = studio.project.clips[0].id

            const request = "在第1秒分割选中的视频"
            const draft = item("assistantDraft")
            waitForPolish(app.contentItem)
            app.requestActivate()
            mouseClick(draft)
            draft.forceActiveFocus()
            inspectorFixture.enterText(draft, request)
            compare(draft.text, request)
            mouseClick(item("assistantSend"))
            tryVerify(() => studio.project.clips.length === 2, 10000)
            tryVerify(() => studio.messages.some(m => m.role === "assistant" && m.execution?.steps?.length), 10000)
            verify(sawRunningStep, "执行过程中应提供实际进行中的任务步骤")

            const sent = studio.messages.find(m => m.text === request)
            const reply = studio.messages.find(m => m.role === "assistant" && m.execution?.steps?.length)
            compare(reply.replyTo, sent.id)
            verify(reply.execution.steps.some(s => s.label === "分割片段" && s.status === "completed"))
            verify(!JSON.stringify(reply.execution).includes("clipId"))
            const assistantBubble = item("chatBubble-" + reply.id)
            const thread = item("assistantConversation")
            thread.positionViewAtIndex(0, ListView.Contain)
            const userBubble = item("chatBubble-" + sent.id)
            compare(userBubble.x, assistantBubble.x)
            compare(userBubble.width, assistantBubble.width)
            verify(userBubble.color.toString() !== assistantBubble.color.toString())
            verify(item("assistantConversation").spacing >= 14)
            const copyMenu = findChild(assistantBubble, "textActionsMenu")
            verify(!!copyMenu)
            mouseClick(assistantBubble, 13, 10, Qt.RightButton)
            tryCompare(copyMenu, "visible", true)
            compare(copyMenu.count, 2)
            verify(copyMenu.height < 85 && copyMenu.width < 130, "复制和全选菜单没有贴合内容")
            copyMenu.close()
            tryCompare(copyMenu, "visible", false)

            const disclosure = item("chatDetails-" + reply.id)
            compare(disclosure.checked, false)
            waitForPolish(app.contentItem)
            verify(waitForRendering(disclosure))
            mouseClick(disclosure)
            tryCompare(disclosure, "checked", true)
            const execution = item("chatExecution-" + reply.id)
            tryCompare(execution, "visible", true)
            mouseClick(disclosure)
            tryCompare(disclosure, "checked", false)
            tryVerify(() => !findChild(app.contentItem, "chatExecution-" + reply.id))

            const projectId = studio.project.id
            studio.goHome()
            studio.openProject(projectId)
            compare(studio.messages.find(m => m.id === reply.id).execution.steps[0].status, "completed")
            studio.goHome()
        }

        function test_draftGrowsAndFollowsTheCaret() {
            studio.newProject("长文输入验收")
            const draft = item("assistantDraft")
            const scroll = item("assistantDraftScroll")
            draft.forceActiveFocus()
            const initial = scroll.height
            draft.text = "第一行\n第二行\n第三行\n第四行"
            tryVerify(() => scroll.height > initial + 20)
            const longDraft = "可编辑的剪辑要求\n".repeat(60) + "最后一行"
            draft.text = longDraft
            draft.cursorPosition = draft.length
            tryVerify(() => scroll.contentY > 300 &&
                draft.cursorRectangle.y + draft.cursorRectangle.height <= scroll.contentY + scroll.height + 1)
            draft.cursorPosition = 0
            tryCompare(scroll, "contentY", 0)
            compare(studio.draft(), draft.text)
            const pid = studio.project.id
            studio.goHome()
            studio.openProject(pid)
            tryCompare(item("assistantDraft"), "text", longDraft)
        }

        function test_readingPositionHoldsWhileAssistantUpdates() {
            studio.newProject("边执行边读历史")
            const pid = studio.project.id
            inspectorFixture.seedChatStartupHistory(46, pid)
            const thread = item("assistantConversation")
            tryVerify(() => thread.contentHeight > thread.height && thread.atYEnd)
            const jobId = "scroll-active-job"
            try {
                thread.flick(0, 1800)
                tryVerify(() => !thread.moving && !thread.atYEnd && !thread.followingLatest)
                const readingOffset = thread.contentY
                inspectorFixture.setEditJobStatus(jobId, pid, "running", .15)
                tryCompare(thread, "count", 31)
                for (let i = 2; i <= 8; ++i) {
                    inspectorFixture.setEditJobStatus(jobId, pid, "running", i / 10)
                    wait(55)
                }
                verify(Math.abs(thread.contentY - readingOffset) <= 2)
                verify(!thread.atYEnd)
                thread.showLatest()
                tryCompare(thread, "atYEnd", true)
                verify(item("chatBubble-live/" + jobId).visible)
                const send = item("assistantSend")
                const draftScroll = item("assistantDraftScroll")
                const sendRight = send.mapToItem(draftScroll, send.width, 0).x
                verify(sendRight <= draftScroll.width + 1, "执行期间发送按钮应留在输入框内")
                if (captureDirectory) {
                    waitForRendering(thread)
                    grabImage(app.contentItem).save(captureDirectory + "/chat.png")
                }
            } finally {
                inspectorFixture.setEditJobStatus(jobId, pid, "")
                studio.goHome()
            }
        }

        function test_filmVideoNotice() {
            studio.newProject("视频理解的模型切换")
            const api="fixture-video-openai", cli="fixture-video-codex"
            const dialog=findChild(app,"filmDialog")
            try {
                verify(studio.saveConnection({id:api,kind:"api",endpoint:"https://api.openai.com/v1",
                    model:"gpt-6.2-astra",visionAuto:false}))
                verify(studio.saveConnection({id:cli,kind:"codex",model:"gpt-6.2-astra"}))
                studio.importBinUrls([inspectorFixture.uncutFilmSource(false)])
                tryVerify(()=>studio.project.assets.length===1 && !studio.busy,20000)
                verify(studio.chooseChatModel(api,"gpt-6.3-astra"))
                mouseClick(item("assistantSmartStarter"))
                tryCompare(dialog,"opened",true)
                const notice=findChild(dialog.contentItem,"filmVideoNotice")
                tryCompare(notice,"visible",true)
                verify(notice.text.includes("OpenAI") && notice.text.includes("上传"))
                verify(studio.chooseChatModel(cli,"gpt-6.3-astra"))
                tryCompare(notice,"route","codex_video")
                verify(notice.text.includes("Codex"))
                verify(studio.chooseChatModel(cli,""))
                tryCompare(notice,"route","codex_default")
                verify(studio.chooseChatModel(api,"gpt-6.2-astra"))
                tryCompare(notice,"visible",false)
            } finally {
                if (dialog) dialog.close()
                studio.activeConnectionId="local"
                studio.deleteConnection(api)
                studio.deleteConnection(cli)
                studio.goHome()
            }
        }

        function test_filmUncutTimeline() {
            studio.newProject("单条原片智能剪辑")
            const pid=studio.project.id
            inspectorFixture.startLogFolderCheck()
            try {
                studio.activeConnectionId="local"
                studio.importBinUrls([inspectorFixture.uncutFilmSource(false)])
                tryVerify(()=>studio.project.assets.length===1 && !studio.busy,20000)
                studio.dropTimelineAsset(studio.project.assets[0].id,0)
                tryVerify(()=>studio.project.clips.length===1 && !studio.busy,20000)
                const original=Object.assign({},studio.project.clips[0])
                mouseClick(item("assistantSmartStarter"))
                const dialog=findChild(app,"filmDialog")
                tryCompare(dialog,"opened",true)
                compare(findChild(dialog.contentItem,"filmPreserve").checked,false)
                mouseClick(findChild(dialog.contentItem,"filmSubmit"))
                tryVerify(()=>studio.jobs.some(j=>j.projectId===pid && j.filmVersion===1))
                tryVerify(()=>!studio.busy,180000)
                const job=studio.jobs.find(j=>j.projectId===pid && j.filmVersion===1)
                compare(job.status,"completed",JSON.stringify([job.error,job.stage,job.filmPreserve]))
                verify(job.filmScanned)
                verify(inspectorFixture.projectLogContains("film.step","result","checked"))
                const shots=studio.project.clips.filter(c=>c.track==="video")
                verify(shots.length>1)
                verify(shots.every(c=>c.inMs>=0 && c.inMs+c.durationMs<=original.durationMs),JSON.stringify([original.durationMs,shots.map(c=>[c.inMs,c.durationMs])]))
                verify(shots.reduce((total,c)=>total+c.durationMs,0)<original.durationMs)
                studio.undoRound()
                tryVerify(()=>studio.project.clips.length===1)
                compare(studio.project.clips[0].id,original.id)
                compare(studio.project.clips[0].durationMs,original.durationMs)
            } finally {
                inspectorFixture.stopLogFolderCheck()
                studio.stopTask()
                studio.goHome()
            }
        }

        function test_filmPreserveNoEdits() {
            studio.newProject("保留剪辑不能空跑")
            const pid=studio.project.id
            inspectorFixture.startLogFolderCheck()
            try {
                studio.activeConnectionId="local"
                studio.importUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.clips.length===1 && !studio.busy,20000)
                studio.perform("addMarker",{atMs:300})
                const revision=studio.project.revision
                mouseClick(item("assistantSmartStarter"))
                const dialog=findChild(app,"filmDialog")
                tryCompare(dialog,"opened",true)
                verify(findChild(dialog.contentItem,"filmPreserve").checked)
                mouseClick(findChild(dialog.contentItem,"filmSubmit"))
                tryVerify(()=>studio.jobs.some(j=>j.projectId===pid && j.filmVersion===1))
                tryVerify(()=>!studio.busy,60000)
                const job=studio.jobs.find(j=>j.projectId===pid && j.filmVersion===1)
                compare(job.status,"failed")
                verify(job.error.includes("保留") && !job.filmScanned)
                verify(!findChild(app.contentItem,"retryChatJob-"+job.messageId))
                verify(inspectorFixture.projectLogContains("job.failed","reason","film_no_edits"))
                verify(!inspectorFixture.projectLogContains("film.step","result","preview_start"))
                compare(studio.project.revision,revision)
                compare(studio.project.markers[0].atMs,300)
            } finally {
                inspectorFixture.stopLogFolderCheck()
                studio.stopTask()
                studio.goHome()
            }
        }

        function test_filmSingleFrameRetry() {
            studio.newProject("单帧视觉模型重试")
            const pid=studio.project.id
            const route=inspectorFixture.configureSingleImageCloud()
            inspectorFixture.startLogFolderCheck()
            try {
                studio.activeConnectionId=route
                studio.importBinUrls([inspectorFixture.uncutFilmSource(true)])
                tryVerify(()=>studio.project.assets.length===1 && !studio.busy,20000)
                verify(studio.startFilm("none","AI 智能剪辑，剪成8秒，不加任何包装",{voice:false,captions:false}))
                tryVerify(()=>!studio.busy,90000)
                const job=studio.jobs.find(j=>j.projectId===pid && j.filmVersion===1)
                compare(job.status,"completed",JSON.stringify([job.stage,job.error,job.phase]))
                verify(inspectorFixture.projectLogContains("analysis.content_failed","action","film_vision_retry"))
                if (Qt.platform.os === "windows")
                    verify(inspectorFixture.projectLogContains("analysis.content_failed","filmReplyIssue","count_mismatch"))
                verify(inspectorFixture.projectLogContains("analysis.content_resolved","visionRoute","remote_model"))
                verify(inspectorFixture.projectLogContains("film.step","result","audio_reused"))
                compare(job.filmFrameRetries[studio.project.assets[0].id],2)
                compare(studio.project.clips.filter(c=>c.track==="video").length,2)
                verify(job.filmScanned)
            } finally {
                inspectorFixture.stopLogFolderCheck()
                studio.stopTask()
                studio.clearError()
                studio.activeConnectionId="local"
                studio.deleteConnection(route)
                studio.goHome()
            }
        }

        function test_filmBriefNoSilentLocalFallback() {
            studio.newProject("长文案与模型能力")
            const pid=studio.project.id
            inspectorFixture.startLogFolderCheck()
            try {
                verify(studio.saveConnection({id:"text-only",kind:"api",name:"文本测试",model:"text",
                    endpoint:"http://127.0.0.1:1/v1",visionAuto:false,vision:false}))
                studio.activeConnectionId="text-only"
                studio.importBinUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.assets.length===1 && !studio.busy,20000)
                const draft=item("assistantDraft")
                draft.text="这批是旅行素材，帮我剪成一个旅行短片，时长在30s左右。\n下面是初步的文案，记得加旁白。\n\n旅行草稿\n"+
                    "看看沿途的花，".repeat(24)+"最后一站叫导出视频。"
                mouseClick(item("assistantSend"))
                tryVerify(()=>studio.jobs.some(j=>j.projectId===pid && j.filmVersion===1))
                tryVerify(()=>!studio.busy,20000)
                const job=studio.jobs.find(j=>j.projectId===pid && j.filmVersion===1)
                compare(job.status,"failed")
                verify(job.error.includes("视觉"))
                verify(!job.wantsExport && !job.filmLocalObservation)
                compare(studio.project.clips.length,0)
                verify(inspectorFixture.projectLogContains("film.step","result","submitted"))
                verify(inspectorFixture.projectLogContains("film.step","result","vision_required"))
                const button = item("retryChatJob-" + job.messageId)
                waitForPolish(app.contentItem)
                mouseClick(button)
                tryVerify(()=>studio.jobs.some(j=>j.projectId===pid && j.id!==job.id && j.filmVersion===1),10000,studio.error)
                tryVerify(()=>!studio.busy,20000)
                const next=studio.jobs.find(j=>j.projectId===pid && j.id!==job.id)
                compare(next.status,"failed")
                verify(next.error.includes("视觉"))
                verify(inspectorFixture.projectLogContains("film.retry","result","submitted"))
            } finally {
                inspectorFixture.stopLogFolderCheck()
                studio.stopTask()
                studio.clearError()
                studio.activeConnectionId="local"
                studio.deleteConnection("text-only")
                studio.goHome()
            }
        }

        function test_filmScriptResumeAndExport() {
            const output = studio.outputDirectory
            studio.newProject("有声成片测试")
            const pid=studio.project.id
            try {
                studio.outputDirectory = decodeURIComponent(String(fixtureFiles[1]).replace("file://","").replace(/\/[^/]+$/, ""))
                studio.activeConnectionId = "local"
                studio.importBinUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.assets.length === 1 && !studio.busy,20000)
                verify(studio.send("AI 智能剪辑，文案：“今天见。”，使用系统语音。"))
                studio.stopTask()
                tryVerify(()=>studio.filmProgress().paused === true,5000)
                verify(studio.send("继续"))
                verify(studio.send("剪完帮我导出"))
                tryVerify(()=>!studio.busy,90000)
                const j=studio.jobs.find(job=>job.projectId===pid && job.filmVersion===1)
                compare(j.status,"completed",JSON.stringify([j.error,j.phase,j.stage,j.reply]))
                verify(j.filmScanned)
                verify(!!j.outputPath)
                verify(studio.project.clips.some(c=>c.track==="voice"))
                verify(studio.project.clips.some(c=>c.track==="subtitle" && c.text==="今天见。"))
                studio.undo()
                tryVerify(()=>!studio.project.clips.some(c=>c.track==="voice"))
                studio.redo()
                tryVerify(()=>studio.project.clips.some(c=>c.track==="voice"))
            } finally {
                studio.stopTask()
                studio.outputDirectory=output
                studio.goHome()
            }
        }

        function test_filmLatestGuideAfterManualEdit() {
            studio.newProject("继续后按最新要求剪辑")
            const pid=studio.project.id
            try {
                studio.activeConnectionId="local"
                studio.importUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.clips.length===1 && !studio.busy,20000)
                const primary=studio.project.clips[0]
                verify(studio.startFilm("none","保留画面，不加字幕，文案：“第一版。”",
                                        {preserve:true,voice:false,captions:false}))
                studio.stopTask()
                tryVerify(()=>studio.filmProgress().paused===true,5000)
                studio.perform("addMarker",{atMs:300})
                verify(studio.send("继续，恢复字幕，文案：“第二版。”"))
                verify(studio.send("剪完导出视频"))
                verify(studio.send("取消导出"))
                verify(studio.send("文案：“导出视频。”"))
                tryVerify(()=>!studio.busy,60000)
                const job=studio.jobs.find(j=>j.filmVersion===1 && j.projectId===pid)
                compare(job.status,"completed",job.error||"")
                verify(!job.wantsExport && !job.outputPath)
                verify(studio.project.markers.some(m=>m.atMs===300))
                compare(studio.project.clips[0].id,primary.id)
                const subtitles=studio.project.clips.filter(c=>c.track==="subtitle")
                compare(subtitles.length,1)
                compare(subtitles[0].text,"导出视频。")
                verify(!studio.project.clips.some(c=>c.track==="voice"))
            } finally {
                studio.stopTask()
                studio.goHome()
            }
        }

        function test_filmFillMissingTrackOnly() {
            studio.newProject("保留人工字幕补旁白")
            const pid=studio.project.id
            try {
                studio.activeConnectionId="local"
                studio.importUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.clips.length===1 && !studio.busy,20000)
                studio.perform("subtitle",{text:"手工校对过的字幕",startMs:200,durationMs:800})
                const caption=studio.project.clips.find(c=>c.track==="subtitle")
                verify(!!caption)
                verify(studio.startFilm("none","保留剪辑，添加旁白，使用系统语音，文案：“今天见。”",
                                        {preserve:true,voice:true,captions:true}))
                tryVerify(()=>!studio.busy,60000)
                const job=studio.jobs.find(j=>j.projectId===pid && j.filmVersion===1)
                compare(job.status,"completed",job.error||"")
                compare(studio.project.clips.filter(c=>c.track==="voice").length,1)
                const subtitles=studio.project.clips.filter(c=>c.track==="subtitle")
                compare(subtitles.length,1)
                compare(subtitles[0].id,caption.id)
                compare(subtitles[0].text,"手工校对过的字幕")
                compare(subtitles[0].startMs,200)
                studio.undoRound()
                tryVerify(()=>!studio.project.clips.some(c=>c.track==="voice"))
                verify(studio.project.clips.some(c=>c.id===caption.id))
            } finally {
                studio.stopTask()
                studio.goHome()
            }
        }

        function test_filmProjectsKeepIndependentTimelines() {
            const ids=[]
            const previousQuality=studio.filmQuality
            const previousCount=studio.filmParallel
            try {
                studio.setFilmSettings("balanced",2)
                studio.activeConnectionId="local"
                for (let i=0;i<3;i++) {
                    studio.newProject("并行剪辑"+i)
                    ids.push(studio.project.id)
                    if(i<2) {
                        studio.importBinUrls([fixtureFiles[i]])
                        tryVerify(()=>studio.project.assets.length===1 && !studio.busy,15000)
                    }
                    studio.goHome()
                }
                for(let i=0;i<2;i++) {
                    studio.openProject(ids[i])
                    verify(studio.startFilm("none","只加字幕，文案：草稿"+i,{voice:false}))
                    studio.goHome()
                }
                studio.openProject(ids[2])
                verify(!studio.editBlocked)
                studio.perform("subtitle",{text:"人工剪辑",startMs:0,durationMs:1000})
                tryVerify(()=>studio.project.clips.some(c=>c.text==="人工剪辑"))
                tryVerify(()=>ids.slice(0,2).every(pid=>studio.jobs.some(j=>j.projectId===pid &&
                    j.filmVersion===1 && j.status==="completed")),60000)
                compare(studio.project.id,ids[2])
                compare(studio.project.clips.length,1)
                for (let i=0;i<2;i++) {
                    studio.openProject(ids[i])
                    const lines=studio.project.clips.filter(c=>c.track==="subtitle")
                    compare(lines.length,1)
                    compare(lines[0].text,"草稿"+i)
                }
            } finally {
                studio.goHome()
                studio.setFilmSettings(previousQuality,previousCount)
            }
        }

        function test_filmManualHandoffAndPreference() {
            const style = studio.styles.find(s=>s.id==="plain")
            verify(!!style)
            const originalMemory = studio.autoMemory
            studio.perform("setAutoMemory",{enabled:true})
            studio.activeConnectionId = "local"
            studio.newProject("人工接手")
            const pid = studio.project.id
            try {
                studio.importUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.clips.length===1 && !studio.busy, 15000)
                const primary=studio.project.clips[0]
                verify(studio.startFilm(style.id, "保留剪辑，不加旁白，文案：第一句。", {preserve:true, voice:false}))
                tryVerify(()=>studio.busy && !studio.editBlocked, 3000)
                studio.perform("addMarker",{atMs:300})
                tryVerify(()=>studio.project.markers.some(m=>m.atMs===300))
                tryVerify(()=>!studio.busy, 60000)
                const done=studio.jobs.find(j=>j.filmVersion===1 && j.projectId===pid)
                compare(done.status, "completed", done.error || "")
                compare(studio.project.clips[0].id, primary.id)
                verify(studio.project.markers.some(m=>m.atMs===300))
                studio.perform("subtitle", {startMs:800, durationMs:600,text:"第二句",color:"#ffffff"})
                const subs=studio.project.clips.filter(c=>c.track==="subtitle")
                compare(subs.length,2)
                for (const sub of subs) studio.perform("subtitle",{clipId:sub.id,color:"#fb6321"})
                const pref = studio.memories.find(m=>m.scope===pid && m.filmField==="color")
                verify(!!pref)
                studio.goHome()
                studio.newProject("同风格新片")
                studio.importBinUrls([fixtureFiles[1]])
                tryVerify(()=>studio.project.assets.length===1 && !studio.busy,15000)
                verify(studio.startFilm(style.id, "只加字幕，文案：这条也一样。",{voice:false}))
                tryVerify(()=>!studio.busy,60000)
                verify(studio.project.clips.some(c=>c.track==="subtitle" && c.color==="#fb6321"))
                studio.deleteMemory(pref.id)
                verify(!studio.memories.some(m=>m.id===pref.id))
            } finally {
                studio.stopTask()
                studio.goHome()
                studio.perform("setAutoMemory",{enabled:originalMemory})
            }
        }

        function test_filmStyleNarrationJourney() {
            const previous = studio.activeStyleId
            studio.newProject("样片口吻与复审")
            const pid = studio.project.id
            const route = inspectorFixture.configureStyleCloud()
            let styleId = ""
            inspectorFixture.startLogFolderCheck()
            try {
                studio.activeConnectionId = route
                styleId = studio.learnNewStyleFiles("第一人称试剪", [inspectorFixture.referenceFixture(false)], ["writing"], route, "style")
                tryVerify(() => studio.referenceTasks[styleId]?.status === "saved", 15000)
                studio.activeStyleId = styleId
                studio.importBinUrls([inspectorFixture.captionedVideo()])
                tryVerify(() => studio.project.assets.length === 1 && !studio.busy, 20000)
                const starter = item("assistantStyleStarter")
                verify(waitForRendering(starter))
                mouseClick(starter)
                const dialog = findChild(app, "filmDialog")
                tryCompare(dialog, "opened", true)
                findChild(dialog.contentItem,"filmBrief").text = "用系统语音写旁白和字幕，不加任何包装"
                mouseClick(findChild(dialog.contentItem,"filmSubmit"))
                tryVerify(() => studio.jobs.some(j => j.projectId === pid && j.filmVersion === 1), 5000)
                tryVerify(() => !studio.busy, 60000)
                const job = studio.jobs.find(j => j.projectId === pid && j.filmVersion === 1)
                compare(job.status, "completed", JSON.stringify([job.stage,job.error,job.phase]))
                verify(inspectorFixture.filmReceivedNarrative(), "编排和复审都应收到文案习惯")
                verify(inspectorFixture.projectLogContains("film.step","result","narrative_applied"))
                verify(inspectorFixture.projectLogContains("film.step","result","cue_aligned"))
                const hasPayoff = () => studio.project.clips.some(c => c.track === "subtitle" && c.text === "叶子哥接手。" && c.startMs >= 4000)
                verify(hasPayoff())
                studio.undo()
                tryVerify(() => !hasPayoff())
                studio.redo()
                tryVerify(hasPayoff)
                studio.goHome()
                studio.openProject(pid)
                tryVerify(hasPayoff)
            } finally {
                inspectorFixture.stopLogFolderCheck()
                studio.stopTask()
                studio.clearError()
                studio.activeStyleId = previous
                studio.activeConnectionId = "local"
                studio.goHome()
                if (styleId) studio.deleteStyle(styleId)
                studio.deleteConnection(route)
            }
        }

        function test_filmFromTwoSources() {
            studio.newProject("双素材智能剪辑")
            const pid = studio.project.id
            try {
                studio.activeConnectionId = "local"
                studio.importBinUrls([inspectorFixture.filmSourceCopy(), fixtureFiles[1]])
                tryVerify(() => studio.project.assets.length === 2 && !studio.busy, 20000)
                verify(inspectorFixture.changeFilmFileTime())
                const starter = item("assistantStyleStarter")
                compare(starter.text, "使用别人的风格剪辑")
                verify(!findChild(app.contentItem, "editorSkillPicker"))
                verify(!findChild(app.contentItem, "editorStylePicker"))
                verify(item("assistantSmartStarter").enabled)
                item("assistantDraft").text = "稍后再发的备注"
                mouseClick(starter)
                const dialog = findChild(app,"filmDialog")
                verify(!!dialog)
                tryCompare(dialog, "opened", true)
                verify(dialog.choices.length > 0)
                const submit = findChild(dialog.contentItem, "filmSubmit")
                verify(submit && submit.enabled)
                mouseClick(submit)
                compare(studio.draft(), "稍后再发的备注")
                tryVerify(() => studio.busy && !studio.editBlocked)
                compare(item("assistantEditShield").blocksInput, false)
                tryVerify(() => studio.jobs.some(job => job.projectId === pid && job.filmVersion === 1), 4000)
                tryVerify(() => !studio.busy, 90000)
                const j = studio.jobs.find(job => job.projectId === pid && job.filmVersion === 1)
                compare(j.status, "completed", JSON.stringify([j.error,j.phase,j.stage,j.reply]))
                verify(j.filmScanned)
                verify(!j.outputPath)
                const shots = studio.project.clips.filter(c => c.track === "video")
                verify(shots.length >= 2)
                compare(new Set(shots.map(c=>c.assetId)).size, 2)
                studio.goHome()
                studio.openProject(pid)
                compare(studio.project.clips.filter(c => c.track === "video").length, shots.length)
            } finally {
                studio.stopTask()
                studio.goHome()
            }
        }

        function test_styleStarterRequiresSoleImportedAndStyle() {
            const previousStyle=studio.activeStyleId
            const style=studio.styles.find(entry=>entry.id!=="none")
            verify(!!style)
            const prompt="按照选择的风格剪辑视频"
            try {
                for(const noStyle of [true,false]) {
                    studio.newProject("风格范围负控")
                    const pid=studio.project.id
                    studio.activeStyleId=noStyle?"none":style.id
                    studio.importBinUrls(noStyle?[fixtureFiles[0]]:[fixtureFiles[0],fixtureFiles[1]])
                    tryVerify(()=>studio.project.assets.length===(noStyle?1:2)&&!studio.busy,20000,"实际素材导入完成")
                    compare(studio.project.clips.length,0)
                    const before=inspectorFixture.strictSavedSnapshot(pid)
                    studio.send(prompt)
                    tryVerify(()=>!studio.busy&&studio.jobs.some(job=>job.projectId===pid&&job.status==="awaiting_input"),15000)
                    compare(inspectorFixture.strictSavedSnapshot(pid).raw,before.raw)
                    compare(studio.project.clips.length,0)
                    studio.goHome()
                }
            } finally {studio.activeStyleId=previousStyle;studio.goHome()}
        }

        function test_styleStarterInEmptyProject() {
            const previousStyle = studio.activeStyleId
            const style = studio.styles.find(entry => entry.id !== previousStyle)
            verify(!!style)
            try {
                studio.newProject("风格快捷剪辑验收")
                const projectId = studio.project.id
                studio.activeStyleId = style.id

                const starter = item("assistantStyleStarter")
                tryCompare(starter, "visible", true)
                compare(starter.enabled, false)
                studio.importBinUrls([fixtureFiles[0]])
                tryCompare(starter, "enabled", true, 12000)
                compare(studio.project.clips.length, 0)
                const draft = item("assistantDraft")
                draft.text = "还没发送的剪辑备注"
                waitForPolish(app.contentItem)
                // Keep the legacy narrow text route covered independently.
                item("projectAssistantPane").submitMessage("按照选择的风格剪辑视频", false)
                tryCompare(starter, "visible", false)
                const message = studio.messages.find(entry => entry.role === "user")
                verify(!!message)
                compare(message.text, "按照选择的风格剪辑视频")
                compare(message.styleId, style.id)
                compare(studio.draft(), "还没发送的剪辑备注")
                const body = findChild(item("chatBubble-" + message.id), "chatMessageText")
                verify(!!body && body.text.includes(style.name))
                tryVerify(() => studio.jobs.some(job => job.messageId === message.id && job.projectId === projectId), 10000)
                tryVerify(() => !studio.busy && studio.project.clips.some(clip => clip.track === "video"), 15000)
                // Strengthen the old real starter oracle: the native public
                // result contains one authorized source and no added peers.
                compare(studio.project.assets.length,1)
                compare(studio.project.clips.length,1)
                compare(studio.project.clips[0].assetId,studio.project.assets[0].id)
                const job=studio.jobs.find(job=>job.messageId===message.id)
                compare(job.status,"completed")
                verify(job.savedTimelineEdit)
                verify(inspectorFixture.starterReceipt(projectId,job.id),"actual native atomic write receipt and source digest")
                const saved=JSON.stringify(inspectorFixture.journeySavedProject(projectId).clips)

                studio.goHome()
                studio.openProject(projectId)
                tryCompare(item("assistantStyleStarter"), "visible", false)
                compare(JSON.stringify(inspectorFixture.journeySavedProject(projectId).clips),saved)
            } finally {
                studio.activeStyleId = previousStyle
                studio.goHome()
            }
        }
    }
}
