import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    readonly property int savedMessages: 38

    Loader {
        id: application
        active: false
        sourceComponent: Ant.Main { width: 1120; height: 720; visible: true }
    }
    Component.onCompleted: {
        inspectorFixture.seedChatStartupHistory(savedMessages)
        application.active = true
    }

    TestCase {
        name: "ChatStartup"
        when: windowShown

        function test_libraryOpensWithSavedMessages() {
            const window = application.item
            verify(window.visible && !window.editing)
            const thread = findChild(window.contentItem, "assistantConversation")
            verify(!!thread)
            compare(thread.boundsBehavior, Flickable.DragAndOvershootBounds)
            const lastId = "chatBubble-startup-message-" + (savedMessages - 1)
            tryVerify(() => thread.contentHeight > thread.height && thread.atYEnd &&
                !!findChild(thread, lastId), 3000, "首页应显示最新一条已保存的对话")
            const loadEarlier = findChild(thread, "loadEarlierChatMessages")
            verify(!!loadEarlier && loadEarlier.visible && loadEarlier.enabled)
            verify(!findChild(thread, "chatBubble-startup-message-0"))
            thread.contentY = 0
            loadEarlier.clicked()
            tryVerify(() => thread.contentY > 0 && !thread.atYEnd, 3000, "加载后保持当前阅读位置")
            const firstSaved = studio.messages.findIndex(message => message.id === "startup-message-0")
            verify(firstSaved >= 0)
            thread.positionViewAtIndex(firstSaved, ListView.Beginning)
            tryVerify(() => !!findChild(thread, "chatBubble-startup-message-0"), 3000, "可以查看早期记录")
        }

        function cleanupTestCase() {
            application.active = false
            inspectorFixture.removeChatStartupHistory(savedMessages)
        }
    }
}
