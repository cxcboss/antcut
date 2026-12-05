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

        Connections {
            target: studio
            function onJobsChanged() {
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
            const userBubble = item("chatBubble-" + sent.id)
            const assistantBubble = item("chatBubble-" + reply.id)
            verify(userBubble.x > assistantBubble.x)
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

        function test_styleStarterInEmptyProject() {
            const previousStyle = studio.activeStyleId
            const style = studio.styles.find(entry => entry.id !== previousStyle)
            verify(!!style)
            studio.newProject("风格快捷剪辑验收")
            const projectId = studio.project.id
            studio.activeStyleId = style.id

            const starter = item("assistantStyleStarter")
            tryCompare(starter, "visible", true)
            compare(starter.enabled, false)
            studio.importUrls([fixtureFiles[0]])
            tryCompare(starter, "enabled", true, 12000)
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
            if (studio.busy)
                studio.stopTask()
            tryVerify(() => !studio.busy, 10000)

            studio.goHome()
            studio.openProject(projectId)
            tryCompare(item("assistantStyleStarter"), "visible", false)
            studio.activeStyleId = previousStyle
            studio.goHome()
        }
    }
}
