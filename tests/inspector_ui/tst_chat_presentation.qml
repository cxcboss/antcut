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

            const disclosure = item("chatDetails-" + reply.id)
            compare(disclosure.checked, false)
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
