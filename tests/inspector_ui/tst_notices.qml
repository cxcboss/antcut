import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }
    TestCase {
        name: "TemporaryNotices"
        when: windowShown

        function test_notificationFollowsThemeAndCanBeClosed() {
            const previousMode = Ant.Theme.mode
            studio.newProject("临时通知验收")
            try {
                Ant.Theme.mode = "light"
                studio.dropTimelineAsset("unknown", 0, {})
                const notice = app.notification
                verify(!!notice, "错误应通过右上角的应用通知显示")
                tryCompare(notice, "visible", true)
                compare(notice.message, "找不到指定素材")
                verify(notice.x + notice.width > notice.parent.width - 24)
                verify(notice.y < 115)
                compare(notice.color, Ant.Theme.raised)
                const light = notice.color.toString()
                Ant.Theme.mode = "dark"
                tryVerify(() => notice.color.toString() !== light)
                compare(notice.color, Ant.Theme.raised)
                if (captureDirectory) grabImage(notice.contentItem.parent).save(captureDirectory + "/深色通知.png")
                const close = findChild(notice.contentItem, "dismissNotification")
                verify(!!close)
                verify(close.mapToItem(notice.contentItem, close.width, 0).x > notice.contentItem.width - 4)
                mouseClick(close)
                tryCompare(notice, "visible", false)
            } finally {
                studio.clearError()
                Ant.Theme.mode = previousMode
                studio.goHome()
            }
        }

        function test_shortNotificationsExpireWithoutInteraction() {
            app.showNotice("这是一条临时消息")
            const notice = app.notification
            verify(!!notice)
            tryCompare(notice, "visible", true)
            compare(notice.message, "这是一条临时消息")
            tryCompare(notice, "visible", false, 4200)
        }

        function test_notificationLeavesEditorShortcutsAvailable() {
            studio.newProject("通知快捷键验收")
            try {
                const timeline = findChild(app.contentItem, "timelinePane")
                verify(!!timeline)
                timeline.forceActiveFocus()
                const before = timeline.magnetic
                const focused = app.activeFocusItem
                app.showNotice("临时通知显示时继续剪辑")
                compare(app.activeFocusItem, focused)
                keyClick(Qt.Key_P)
                tryCompare(timeline, "magnetic", !before)
                verify(app.notification.visible)
                timeline.magnetic = before
            } finally {
                app.dismissNotice()
                studio.goHome()
            }
        }
    }
}
