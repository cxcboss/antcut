import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 990; height: 700 }
    SignalSpy { id: toolbarClick; signalName: "clicked" }
    TestCase {
        name: "EditingWorkbench"
        when: windowShown

        function test_toolsOpenFromProjectToolbar() {
            studio.newProject("剪辑工具验收")
            app.requestActivate()
            const button = findChild(app.contentItem, "editingToolsButton")
            const menu = findChild(button, "editingToolsMenu")
            tryCompare(button, "visible", true)
            verify(waitForRendering(button))
            toolbarClick.target = button
            for (const [actionName, dialogName] of [
                     ["beatDraftAction", "beatDraftDialog"], ["shotSearchAction", "shotSearchTool"],
                     ["speechReviewAction", "speechReviewDialog"], ["finishToolsAction", "finishToolsDialog"]]) {
                toolbarClick.clear()
                mouseClick(button)
                tryCompare(toolbarClick, "count", 1)
                tryVerify(() => menu.visible, 5000, actionName)
                const entry = Array.from({length: menu.count}, (_, i) => menu.itemAt(i)).find(item => item.objectName === actionName)
                verify(!!entry && entry.enabled, actionName)
                mouseClick(entry)
                const dialog = findChild(app, dialogName)
                verify(!!dialog, dialogName)
                tryVerify(() => dialog.visible, 5000, dialogName)
                tryCompare(app, "editorObscured", true)
                dialog.close()
                tryCompare(dialog, "visible", false)
                tryCompare(app, "editorObscured", false)
            }
            studio.goHome()
        }
    }
}
