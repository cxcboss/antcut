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
                mouseClick(starter)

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
