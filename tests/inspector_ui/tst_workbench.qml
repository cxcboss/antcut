import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; visible: true; width: 990; height: 700 }
    TestCase {
        name: "EditingWorkbench"
        when: windowShown

        function test_styleEditorPages() {
            studio.goHome()
            studio.saveStyle({id:"style-tabs", name:"分区编辑", writingStyleId:"plain", writing:"原文", pace:"镜头切换轻快",
                              captionStyle:{fontSize:42, captionX:0.467, captionY:0.812, fontSizeRatio:0.04}})
            app.showManager("剪辑风格")
            tryVerify(() => !!app.managerPanel && !!app.managerPanel.styleRecords.find(s => s.id === "style-tabs"))
            const openEditor = () => app.managerPanel.edit(app.managerPanel.styleRecords.find(s => s.id === "style-tabs"))
            openEditor()
            const editor = findChild(app.managerPanel, "managerEditor")
            tryCompare(editor, "opened", true)
            const field = name => findChild(editor.contentItem, name)
            wait(Ant.Theme.dialogMotionMs + 60)
            const page = index => {
                const tab = field("stylePage_" + index)
                tryCompare(tab, "visible", true)
                waitForPolish(app.contentItem)
                mouseClick(tab)
                tryCompare(editor, "page", index)
                waitForPolish(app.contentItem)
                verify(editor.height <= app.height)
                if (captureDirectory) {
                    wait(240)
                    grabImage(app.contentItem).save(captureDirectory + "/style-" + index + ".png")
                }
            }
            page(0)
            const writing = field("managerText")
            writing.text = "简洁口语"
            page(1)
            compare(writing.visible, false)
            const size = field("styleCaptionSize")
            tryCompare(size, "visible", true)
            size.value = 63
            page(2)
            tryCompare(field("editVoiceChoice"), "visible", true)
            page(3)
            const mix = field("styleMixOptions")
            verify(mix.checked)
            mouseClick(mix)
            compare(mix.checked, false)
            page(0)
            compare(writing.text, "简洁口语")
            editor.accept()
            tryCompare(editor, "visible", false)
            const saved = () => studio.styles.find(s => s.id === "style-tabs")
            tryVerify(() => saved().writing === "简洁口语")
            verify(!saved().writingStyleId)
            compare(saved().captionStyle.captionX, 0.467)
            compare(saved().captionStyle.captionY, 0.812)
            fuzzyCompare(saved().captionStyle.fontSizeRatio, 0.06, 0.00001)
            openEditor()
            tryCompare(editor, "opened", true)
            compare(writing.text, "简洁口语")
            writing.text = "不保存"
            editor.reject()
            compare(saved().writing, "简洁口语")
            app.closeManager()
            studio.deleteStyle("style-tabs")
        }

        function test_projectToolbarAndRetainedTools() {
            studio.newProject("剪辑工具验收")
            app.requestActivate()
            const button = findChild(app.contentItem, "editingToolsButton")
            const menu = findChild(button, "editingToolsMenu")
            compare(button.visible, false)
            verify(!findChild(app.contentItem, "shortcutSheetButton"))
            const names = ["saveStatusButton", "toggleAssistantDock", "appSettingsButton", "exportAction"]
            const actions = names.map(name => findChild(app.contentItem, name))
            tryVerify(() => actions.every(a => a && a.visible && a.width > 0))
            verify(waitForRendering(actions[0]))
            compare(actions[0].parent.children.filter(a => a.visible && a.glyph).map(a => a.objectName).join(), names.join())
            for (let i = 0; i < actions.length; ++i) {
                const a = actions[i]
                compare(a.glyphSize, 20)
                compare(a.text.length > 0, i === 3)
                if (i) verify(a.x >= actions[i-1].x + actions[i-1].width)
            }
            compare(actions[2].glyph, "titleSettings")
            if (captureDirectory) grabImage(app.contentItem).save(captureDirectory + "/toolbar.png")
            mouseClick(actions[0])
            tryCompare(app, "management", "编辑历史")
            app.closeManager()
            tryCompare(app, "editorObscured", false)
            // The menu is intentionally hidden. Exercise its original handlers directly.
            for (const [actionName, dialogName] of [
                     ["beatDraftAction", "beatDraftDialog"], ["shotSearchAction", "shotSearchTool"],
                     ["speechReviewAction", "speechReviewDialog"], ["finishToolsAction", "finishToolsDialog"]]) {
                const entry = Array.from({length: menu.count}, (_, i) => menu.itemAt(i)).find(item => item.objectName === actionName)
                verify(!!entry && entry.enabled, actionName)
                entry.triggered()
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
