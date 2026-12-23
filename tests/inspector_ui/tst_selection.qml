import QtQuick
import QtTest
import "../../ui" as Ant

Item {
    Ant.Main { id: app; width: 1370; height: 850; visible: true }

    TestCase {
        id: inspectorTests
        SignalSpy { id: exported; target: media; signalName: "exportFinished" }
        name: "TimelineInspector"
        when: windowShown
        function cleanup() {
            app.closeManager()
            studio.clearError()
        }

        function findVisible(item, name) {
            if (!item || !item.visible) return null
            if (item.objectName === name) return item
            for (const child of item.children || []) {
                const found = findVisible(child, name)
                if (found) return found
            }
            return null
        }
        function item(name) {
            const found = findVisible(app.contentItem, name)
            verify(!!found, name)
            return found
        }
        function clip(id) {
            return studio.project.clips.find(c => c.id === id)
        }
        function pick(id, pages, first) {
            const block = item("timelineClip-" + id)
            waitForPolish(app.contentItem)
            wait(40)
            mouseClick(block)
            tryCompare(studio, "selectedClipId", id)
            const inspector = item("inspectorPane")
            verify(!!item("clipActions"))
            compare(inspector.tabs.join(","), pages.join(","))
            compare(inspector.tab, first)
            compare(inspector.activeTab, first)
            for (const page of pages) verify(!!item("inspectorTab-" + page))
            return inspector
        }
        function clickTab(title) {
            const button = item("inspectorTab-" + title)
            waitForPolish(app.contentItem)
            wait(45)
            mouseClick(button)
            tryCompare(item("inspectorPane"), "activeTab", title, 1000, title + " (" + button.width + "," + button.height + ")")
        }
        function clickAudioChoice(name) {
            const button = item(name)
            waitForPolish(app.contentItem)
            wait(45)
            mouseClick(button)
        }
        function writeNumber(name, value) {
            const field = item(name)
            app.requestActivate()
            waitForPolish(app.contentItem)
            wait(55)
            mouseClick(field.contentItem)
            field.contentItem.forceActiveFocus()
            field.contentItem.selectAll()
            inspectorFixture.enterText(field.contentItem, String(value))
            inspectorFixture.confirm(field.contentItem)
            wait(40)
        }
        function capture(name) {
            if (captureDirectory)
                grabImage(app.contentItem).save(captureDirectory + "/" + name + ".png")
        }
        SignalSpy { id: referenceSaved; target: studio; signalName: "referenceSaved" }
        property bool recordingStages: false
        property var observedStages: []
        Connections {
            target: studio
            function onReferenceTasksChanged() {
                const task = studio.referenceTasks.plain
                if (inspectorTests.recordingStages && task && task.clonedVoice && task.status === "running" &&
                    !inspectorTests.observedStages.includes(task.progress))
                    inspectorTests.observedStages.push(task.progress)
            }
        }
        function test_styleCardAudition() {
            studio.goHome()
            studio.saveStyle({id:"plain", voicePreset:"system"})
            const selected = studio.activeStyleId
            app.showManager("剪辑风格")
            const dialog = findChild(app, "managementDialog")
            tryCompare(dialog, "opened", true)
            if (!studio.reduceMotion) tryVerify(() => dialog.opacity > 0 && dialog.opacity < 1)
            dialog.close()
            app.showManager("剪辑风格")
            tryCompare(dialog, "opened", true)
            tryCompare(dialog, "opacity", 1)
            const listen = findVisible(dialog.contentItem, "styleListen_plain")
            verify(!!listen && listen.enabled)
            mouseClick(listen)
            tryCompare(listen, "text", "停止")
            compare(studio.previewVoiceId, "system")
            mouseClick(listen)
            tryCompare(studio, "previewVoiceId", "")
            compare(studio.activeStyleId, selected)
        }
        function test_referenceLearning() {
            studio.goHome()
            const route = inspectorFixture.configureStyleCloud()
            const voice = inspectorFixture.referenceFixture(true)
            const script = inspectorFixture.referenceFixture(false)
            const learnWriting = id => studio.learnStyleFiles(id, [script], ["writing"], route, "style")
            studio.saveStyle({id:"parallel-style", name:"并行参考测试"})
            app.showManager("剪辑风格")
            const dialog = findChild(app, "managementDialog")
            const control = name => findVisible(dialog.contentItem, name)
            tryVerify(() => !!control("edit_plain"), 5000, "打开风格管理面板")
            const style = () => studio.styles.find(s => s.id === "plain")
            const task = () => studio.referenceTasks.plain
            const busy = () => !!control("learningSpinner_plain") && !!control("learningLabel_plain")
            const ready = () => !!control("edit_plain") && !busy()
            observedStages = []
            recordingStages = true
            referenceSaved.clear()
            const initialVersion = style().version
            const selected = studio.activeStyleId
            studio.importVoiceReference("plain", voice)
            const taskId = task().taskId
            compare(task().status, "running")
            verify(busy() && !control("edit_plain"))
            studio.importVoiceReference("plain", voice)
            compare(task().taskId, taskId)
            learnWriting("parallel-style")
            verify(control("learningSpinner_parallel-style") && !control("edit_parallel-style"))
            verify(busy())
            tryVerify(() => task().status === "saved", 25000, studio.error)
            recordingStages = false
            // A voice-only sample with a companion transcript runs locally.
            compare(observedStages.join(","), "0,8,76,90,95")
            compare(style().version, initialVersion + 1)
            const voiceId = style().voicePreset
            verify(voiceId.startsWith("learned:"))
            const voiceOption = studio.voiceOptions.find(option => option.id === voiceId)
            verify(!!voiceOption && !!voiceOption.name)
            compare(studio.activeStyleId, selected)
            tryCompare(referenceSaved, "count", 2, 10000)
            tryVerify(ready)
            tryVerify(() => !!control("edit_parallel-style"))
            mouseClick(control("edit_plain"))
            const editor = findChild(app.managerPanel, "managerEditor")
            tryCompare(editor, "visible", true)
            tryVerify(() => !!findVisible(editor.contentItem, "importVoice_plain"))
            tryCompare(editor, "opened", true)
            mouseClick(findVisible(editor.contentItem, "stylePage_2"))
            tryCompare(findChild(editor.contentItem, "editVoiceChoice"), "displayText", voiceOption.name)
            editor.reject()
            tryCompare(editor, "visible", false)
            learnWriting("plain")
            studio.saveStyle({id:"new-style-during-learning", name:"新增风格"})
            verify(busy() && !control("edit_plain"))
            tryCompare(referenceSaved, "count", 3, 10000)
            tryVerify(ready)

            mouseClick(control("edit_plain"))
            tryCompare(editor, "visible", true)
            tryCompare(editor, "opened", true)
            mouseClick(findVisible(editor.contentItem, "stylePage_4"))
            const notes = findChild(editor.contentItem, "styleSceneStudy")
            tryCompare(notes, "visible", true)
            capture("学习分析")
            tryVerify(() => notes.text.includes("叙述人称与视角") && notes.text.includes("第一人称参与者")
                      && notes.text.includes("角色取名与称呼") && notes.text.includes("按角色的动作起绰号"))
            editor.reject()
            tryCompare(editor, "visible", false)
            const committed = style().version
            studio.importVoiceReference("plain", script)
            tryVerify(() => task().status === "failed", 10000)
            verify(ready() && control("styleDescription_plain").text.includes("人声"))
            compare(referenceSaved.count, 3)
            compare(style().version, committed)
            studio.clearError()
            learnWriting("plain")
            studio.saveStyle({id:"plain", name:"学习期间改名"})
            tryVerify(() => task().status === "failed", 10000)
            verify(ready() && control("styleDescription_plain").text.includes("修改"))
            compare(style().name, "学习期间改名")
            compare(referenceSaved.count, 3)
            studio.clearError()

            learnWriting("plain")
            app.closeManager()
            tryVerify(() => !busy())
            tryCompare(referenceSaved, "count", 4, 10000)
            app.showManager("剪辑风格")
            tryVerify(ready)
            verify(task().phase.startsWith("已保存参考风格"))
            learnWriting("plain")
            app.showManager("本地记忆")
            tryCompare(referenceSaved, "count", 5, 10000)
            app.showManager("剪辑风格")
            tryVerify(ready)
            verify(task().phase.startsWith("已保存参考风格"))
            app.closeManager()
            studio.deleteStyle("parallel-style")
            studio.deleteStyle("new-style-during-learning")
            studio.deleteConnection(route)
            studio.newProject("学习音色在朗读中可选")
            tryVerify(() => studio.project.name === "学习音色在朗读中可选")
            verify(studio.addCaption("试一试刚学习的音色。", 0))
            tryVerify(() => !!findVisible(app.contentItem, "inspectorTab-朗读"))
            clickTab("朗读")
            const picker = item("captionSpeechPickerChoice")
            const optionIndex = picker.model.findIndex(option => option.id === voiceId)
            verify(optionIndex >= 0)
            picker.activated(optionIndex)
            compare(picker.displayText, voiceOption.name)
            studio.goHome()
        }
        function test_newStyleFromVideo() {
            let id = ""
            let dialog
            const originalWidth = app.width, originalHeight = app.height
            const fillers = []
            try {
                app.width = app.minimumWidth
                app.height = app.minimumHeight
                for (let i=0; i<16; ++i) {
                    const key = "test-style-long-list-" + i
                    fillers.push(key)
                    studio.saveStyle({id:key, name:"风格 " + (i+1)})
                }
                app.learnFromVideo()
                tryVerify(() => !!app.managerPanel && !!findChild(app.managerPanel, "learnVideoStyleDialog"))
                dialog = findChild(app.managerPanel, "learnVideoStyleDialog")
                tryCompare(dialog, "visible", true)
                const route = inspectorFixture.configureStyleCloud()
                const field = name => findVisible(dialog.contentItem, name)
                const fits = name => {
                    const input = field(name)
                    verify(!!input, name)
                    const x = input.mapToItem(dialog.contentItem, 0, 0).x
                    verify(x >= 0 && input.width >= 200 && x + input.width <= dialog.availableWidth + 1,
                           name + ": " + x + " + " + input.width + " / " + dialog.availableWidth)
                }
                const picker = field("referenceLearningModel")
                field("newStyleSampleName").text = "样片新风格".repeat(64)
                picker.currentIndex = picker.count - 1
                waitForPolish(app.contentItem)
                wait(80)
                field("learningModelId").text = "custom-model-".repeat(16)
                for (const name of ["newStyleSampleName","referenceLearningModel","learningConnection","learningModelId"])
                    fits(name)
                capture("自定义学习模型")
                picker.currentIndex = 0
                field("newStyleSampleName").text = "样片新风格"
                wait(80)
                fits("newStyleSampleName")
                fits("referenceLearningModel")
                capture("从视频学习风格")
                dialog.reject()
                tryCompare(dialog, "visible", false)
                const url = inspectorFixture.captionedVideo()
                app.learnId = ""
                app.learnName = "样片新风格"
                app.learnDimensions = ["writing","caption"]
                app.learnConnectionId = route
                app.learnModel = "style"
                const before = app.managerPanel.styleRecords.length
                id = app.startStyleLearning([url, inspectorFixture.referenceFixture(false)])
                verify(!!id)
                compare(app.managerPanel.styleRecords.length, before + 1)
                compare(app.managerPanel.styleRecords[before].id, id)
                const rowControl = key => findVisible(app.managerPanel, key + "_" + id)
                tryVerify(() => !!rowControl("learningSpinner"))
                verify(/^正在学习中 (?:100|[0-9]{1,2})%$/.test(rowControl("learningLabel").text))
                verify(!rowControl("edit"))
                waitForPolish(app.contentItem)
                const view = findChild(app.managerPanel, "managerList")
                const label = rowControl("learningLabel")
                const y = label.mapToItem(view, 0, 0).y
                verify(view.contentY > 0 && y >= 0 && y + label.height <= view.height, "新风格应滚动到可见位置")
                capture("正在学习中")
                tryVerify(() => ["saved", "failed"].includes(studio.referenceTasks[id]?.status), 15000)
                compare(studio.referenceTasks[id].status, "saved", studio.referenceTasks[id].phase)
                tryVerify(() => !!rowControl("edit"))
                verify(!rowControl("learningLabel") && !rowControl("learningSpinner"))
                compare(app.managerPanel.styleRecords.length, before + 1)
                tryVerify(() => rowControl("styleCover")?.status === Image.Ready)
                verify(rowControl("styleExample").text.length > 2)
                verify(findVisible(app.managerPanel, "styleTrait_" + id + "_视角").text.includes("第一人称参与者"))
                verify(findVisible(app.managerPanel, "styleTrait_" + id + "_称呼").text.includes("绰号"))
                tryVerify(() => rowControl("styleExample").mapToItem(view, 0, rowControl("styleExample").height).y <= view.height)
                capture("学习完成")
                const style = studio.styles.find(row => row.id === id)
                compare(style.name, "样片新风格")
                compare(style.features.references.length, 2)
                compare(style.captionStyle.verticalAlign, "bottom")
                verify(Math.abs(style.captionStyle.captionX - .66) < .025, JSON.stringify(style.captionStyle))
                verify(Math.abs(style.captionStyle.captionY - .77) < .025, JSON.stringify(style.captionStyle))
                verify(Math.abs(style.captionStyle.fontSize - 51) <= 9, JSON.stringify(style.captionStyle))
                verify(Math.abs(style.captionStyle.outlineWidth - 4) <= 2, JSON.stringify(style.captionStyle))
                const near = (actual, expected) => actual && [1, 3, 5].every(i =>
                    Math.abs(parseInt(actual.slice(i, i + 2), 16) - parseInt(expected.slice(i, i + 2), 16)) < 24)
                verify(near(style.captionStyle.color, "#ffe063"), JSON.stringify(style.captionStyle))
                verify(near(style.captionStyle.outlineColor, "#783566"), JSON.stringify(style.captionStyle))
                verify(style.learnedWritingExample.includes("paint the leaf"))
                verify(style.learnedWritingExample.includes("公园散步"))
                studio.newProject("竖屏字幕验收")
                studio.importUrls([fixtureFiles[2]])
                tryVerify(() => studio.project.clips.length === 1)
                studio.perform("resize", {width:360, height:640, fps:24})
                studio.activeConnectionId = "local"
                studio.activeStyleId = id
                studio.send("在0秒添加字幕「PORTABLE」，持续2秒")
                tryVerify(() => studio.project.clips.some(c => c.track === "subtitle"), 10000, studio.error)
                tryVerify(() => !studio.busy)
                const caption = studio.project.clips.find(c => c.track === "subtitle")
                compare(caption.captionX, style.captionStyle.captionX)
                compare(caption.fontSizeRatio, style.captionStyle.fontSizeRatio)
                const verifyPixels = pixels => {
                    verify(pixels.width < pixels.height, JSON.stringify(pixels))
                    verify(Math.abs(pixels.x - .66) < .035 && Math.abs(pixels.y - .77) < .025, JSON.stringify(pixels))
                    verify(pixels.inkHeight > pixels.width * .045 && pixels.inkHeight < pixels.width * .10, JSON.stringify(pixels))
                    verify(pixels.outline > 25, JSON.stringify(pixels))
                }
                if (nativePlaybackAvailable) {
                    media.seek(500)
                    tryVerify(() => inspectorFixture.learnedPreviewStats().inkHeight > 0)
                    verifyPixels(inspectorFixture.learnedPreviewStats())
                }
                exported.clear()
                studio.exportTo(inspectorFixture.learnedPortraitOutput())
                tryCompare(exported, "count", 1, 18000)
                compare(exported.signalArguments[0][1], "")
                verifyPixels(inspectorFixture.learnedExportStats())
                studio.perform("subtitle", {clipId:caption.id, text:"新字幕", fontSize:30, verticalAlign:"top"})
                const edited = studio.project.clips.find(c => c.id === caption.id)
                compare(edited.text, "新字幕")
                compare(edited.fontSize, 30)
                compare(edited.fontSizeRatio, undefined)
                compare(edited.captionY, undefined)
            } finally {
                dialog?.close()
                app.closeManager()
                app.width = originalWidth
                app.height = originalHeight
                for (const key of fillers) studio.deleteStyle(key)
                if (id) studio.deleteStyle(id)
                if (studio.connections.some(c => c.id === "sample-style-cloud")) studio.deleteConnection("sample-style-cloud")
                studio.clearError()
                studio.goHome()
            }
        }
        function test_learnCurrentTimelineStyle() {
            studio.newProject("苔藓观察")
            let id = ""
            const route = inspectorFixture.configureStyleCloud()
            try {
                studio.selectChatModel(route, "style", false)
                studio.importUrls([inspectorFixture.captionedVideo()])
                tryVerify(() => studio.project.clips.length === 1)
                studio.perform("subtitle", {text:"应该已删去", startMs:0, durationMs:1500})
                studio.perform("remove", {clipId:studio.project.clips.find(c => c.track === "subtitle").id})
                studio.perform("subtitle", {text:"你看，苔藓冒出嫩芽了！", startMs:1500, durationMs:2000,
                                           fontSize:46, color:"#ffe063", outlineWidth:4,
                                           outlineEnabled:true, outlineColor:"#783566", verticalAlign:"top"})
                const before = JSON.stringify(studio.project.clips)
                studio.send("学习这个剪辑风格")
                tryVerify(() => studio.styles.some(s => s.name === "轻快手作"), 10000, studio.error)
                const style = studio.styles.find(s => s.name === "轻快手作")
                id = style.id
                compare(studio.activeStyleId, id)
                compare(JSON.stringify(studio.project.clips), before)
                compare(style.referenceStudy.model, "style")
                verify(style.learnedWritingExample.includes("paint the leaf"))
                verify(!style.learnedWritingExample.includes("应该已删去"))
                compare(style.captionStyle.fontSize, 46)
                compare(style.captionStyle.outlineColor, "#783566")
                verify(style.editNotes.includes("镜头"))
                studio.saveStyle({id, learnedWritingExample:"观察叶尖上的露水。", editNotes:"用停顿留出观察的时间。"})
                const updated = studio.styles.find(s => s.id === id)
                compare(updated.learnedWritingExample, "观察叶尖上的露水。")
                compare(updated.editNotes, "用停顿留出观察的时间。")
                studio.newProject("未命名项目 2")
                studio.importUrls([inspectorFixture.captionedVideo()])
                tryVerify(() => studio.project.clips.length === 1)
                studio.send("从当前项目提取剪辑风格")
                tryVerify(() => studio.styles.some(s => s.name === "俯拍巧作"), 10000)
                const inferred = studio.styles.find(s => s.name === "俯拍巧作")
                compare(studio.activeStyleId, inferred.id)
                studio.deleteStyle(inferred.id)
                studio.send("学习当前项目的风格，并保存为「手工旁白」")
                tryVerify(() => studio.styles.some(s => s.name === "手工旁白"), 10000)
                studio.deleteStyle(studio.styles.find(s => s.name === "手工旁白").id)
            } finally {
                if (id) studio.deleteStyle(id)
                studio.selectChatConnection("local", false)
                studio.deleteConnection(route)
                studio.clearError()
                studio.goHome()
            }
        }
        function test_providerPresetsAndSavedModels() {
            const manager = findChild(app, "managementDialog")
            const models = findChild(app, "connectionModelSelection")
            let editor
            verify(!!manager && !!models)
            try {
                app.showManager("模型连接")
                tryVerify(() => !!app.managerPanel && !!findChild(app.managerPanel, "connectionEditor"))
                editor = findChild(app.managerPanel, "connectionEditor")
                tryVerify(() => !!findVisible(manager.contentItem, "addConnection"))
                mouseClick(findVisible(manager.contentItem, "addConnection"))
                tryCompare(editor, "visible", true)
                const kind = findVisible(editor.contentItem, "connectionKind")
                const entries = kind.model.join(",")
                verify(kind.model.includes("OpenAI"))
                kind.currentIndex = kind.model.indexOf("OpenAI")
                kind.activated(kind.currentIndex)
                compare(findVisible(editor.contentItem, "managerName").text, "OpenAI")
                verify(findVisible(editor.contentItem, "refreshConnectionModels").enabled)
                const modelField = findVisible(editor.contentItem, "connectionModel")
                const videoHint = findChild(editor.contentItem, "videoConnectionHint")
                modelField.text = "gpt-6.3-astra"
                tryCompare(videoHint, "visible", true)
                verify(videoHint.text.includes("OpenAI"))
                modelField.text = "gpt-6.2-astra"
                tryCompare(videoHint, "visible", false)
                modelField.clear()
                verify(studio.saveConnection({id:"fixture-openai-name", kind:"api", provider:"openai",
                    endpoint:"http://127.0.0.1:1/v1", name:"我的连接", visionAuto:false}))
                kind.activated(kind.currentIndex)
                compare(findVisible(editor.contentItem, "managerName").text, "OpenAI 2")
                studio.deleteConnection("fixture-openai-name")
                verify(entries.includes("小米 MiMo · 按量 API") && entries.includes("小米 MiMo · Token 套餐") &&
                       entries.includes("OpenCode Console / Zen") && entries.includes("OpenCode Go") && entries.includes("DeepSeek"))
                kind.currentIndex = kind.model.indexOf("OpenCode Go")
                kind.activated(kind.currentIndex)
                compare(findVisible(editor.contentItem, "connectionEndpoint").text, "https://opencode.ai/inference/go/openai/v1")
                waitForPolish(app.contentItem)
                wait(120)
                capture("OpenCode-Go-连接预设")
                kind.currentIndex = kind.model.indexOf("小米 MiMo · 按量 API")
                kind.activated(kind.currentIndex)
                compare(findVisible(editor.contentItem, "connectionEndpoint").text, "https://api.xiaomimimo.com/v1")
                kind.currentIndex = kind.model.indexOf("小米 MiMo · Token 套餐")
                kind.activated(kind.currentIndex)
                compare(findVisible(editor.contentItem, "connectionEndpoint").text, "https://token-plan-cn.xiaomimimo.com/v1")
                compare(findVisible(editor.contentItem, "connectionModel").text, "mimo-v2.6-flash")
                verify(findVisible(editor.contentItem, "connectionKey").visible)
                verify(findVisible(editor.footer, "saveConnection").enabled)
                waitForPolish(app.contentItem)
                capture("MiMo-Token-套餐连接预设")
                editor.reject()
                tryCompare(editor, "visible", false)
                verify(studio.saveConnection({id:"fixture-models", kind:"api", name:"模型选择验收",
                    endpoint:"http://127.0.0.1:1/v1", model:"已有模型"}))
                app.showModels("fixture-models")
                tryCompare(models, "visible", true)
                const field = findVisible(models.contentItem, "addManualModelId")
                field.text = "manual-a"
                findVisible(models.contentItem, "addManualModel").clicked()
                field.text = "manual-b"
                findVisible(models.footer, "saveSelectedModels").clicked()
                tryCompare(models, "visible", false)
                const connection = studio.connections.find(row => row.id === "fixture-models")
                compare(connection.savedModels.join(","), "manual-a,manual-b")
                compare(connection.model, "已有模型")
            } finally {
                models.close()
                editor?.close()
                app.closeManager()
                if (studio.connections.some(row => row.id === "fixture-models"))
                    studio.deleteConnection("fixture-models")
                studio.clearError()
            }
        }
        function test_libraryChatAndSpeechSetting() {
            studio.goHome()
            const chat = findVisible(app.contentItem, "projectLibraryChat")
            verify(!!chat)
            const conversation = findVisible(chat, "assistantConversation")
            verify(!!conversation && conversation.height > 100)
            waitForPolish(app.contentItem)
            capture("项目管理完整对话")
            app.showSettings()
            const settings = findChild(app, "applicationSettings")
            tryCompare(settings, "visible", true)
            const mode = findVisible(settings.contentItem, "speechProcessingMode")
            verify(!!mode)
            mode.activated(1)
            compare(studio.speechMode, "fast")
            mode.activated(0)
            compare(studio.speechMode, "performance")
            settings.close()
        }
        function test_inlineCaption() {
            studio.newProject("面板内添加字幕")
            studio.saveStyle({id:"plain", voicePreset:"system"})
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 12000)
            mouseClick(item("binTab-字幕"))
            const insert = item("insertCaption")
            verify(insert.enabled)
            app.requestActivate()
            waitForPolish(app.contentItem)
            media.seek(740)
            tryCompare(media, "positionMs", 740)
            mouseClick(insert)
            tryVerify(() => !!studio.selectedClipId)
            const initial = clip(studio.selectedClipId)
            const initialDuration = initial.durationMs
            compare(initial.text, "默认字幕")
            compare(initial.startMs, 740)
            const input = item("captionInlineText")
            tryCompare(input, "activeFocus", true)
            compare(input.selectedText, "默认字幕")
            inspectorFixture.enterText(input, "第一行写完以后，")
            inspectorFixture.confirm(input)
            inspectorFixture.enterText(input, "第二行也继续写完整。")
            inspectorFixture.confirm(input, Qt.ControlModifier)
            tryVerify(() => clip(initial.id).text.includes("第二行"))
            const caption = clip(initial.id)
            compare(caption.text, "第一行写完以后，\n第二行也继续写完整。")
            verify(caption.durationMs > initialDuration)
            const menu = findChild(input, "textActionsMenu")
            verify(!!menu)
            mouseClick(input, 12, 12, Qt.RightButton)
            tryCompare(menu, "visible", true)
            menu.close()
            compare(media.positionMs, 740)
            clickTab("朗读")
            compare(item("captionSpeechPickerChoice").displayText, "风格 · 自然解说")
            const audition = item("captionSpeechPickerPreview")
            verify(audition.enabled)
            mouseClick(audition)
            tryCompare(audition, "text", "停止")
            verify(studio.previewVoiceId.startsWith(caption.id + "/"))
            mouseClick(audition)
            tryCompare(studio, "previewVoiceId", "")
            compare(studio.project.clips.length, 2)
            mouseClick(item("captionSpeechGenerate"))
            tryVerify(() => studio.project.clips.some(c => c.track === "voice"), 18000)
            const voice = studio.project.clips.find(c => c.track === "voice")
            compare(voice.pairId, clip(caption.id).pairId)
            compare(voice.text, caption.text)
            compare(voice.startMs, caption.startMs)
            compare(item("captionSpeechGenerate").text, "重新生成配音")
            studio.saveStyle({id:"meijia-ui", name:"美佳", voicePreset:"system", systemVoice:"Meijia"})
            pick(voice.id, ["音频", "变速", "转场"], "音频")
            mouseClick(item("audioPage-换音色"))
            const picker = item("voiceSpeechPickerChoice")
            mouseClick(picker)
            tryVerify(() => !!findVisible(picker.popup.contentItem, "voiceSpeechPicker-style:meijia-ui"))
            mouseClick(findVisible(picker.popup.contentItem, "voiceSpeechPicker-style:meijia-ui"))
            tryCompare(picker, "displayText", "风格 · 美佳")
            tryCompare(picker.popup, "visible", false)
            waitForPolish(app.contentItem)
            const changeSpeaker = item("voiceSpeechGenerate")
            verify(changeSpeaker.enabled)
            const originalId = String(voice.assetId)
            mouseClick(changeSpeaker)
            tryVerify(() => studio.speakingClipIds.includes(voice.id) || clip(voice.id).assetId !== originalId, 2000, studio.error)
            tryVerify(() => clip(voice.id).assetId !== originalId, 18000, studio.error)
            compare(clip(voice.id).speechChoice, "style:meijia-ui")
            compare(clip(caption.id).pairId, voice.pairId)
            compare(studio.project.clips.length, 3)
            mouseClick(item("insertCaption"))
            compare(clip(studio.selectedClipId).text, "默认字幕")
            compare(studio.project.clips.length, 4)
            compare(studio.error, "")
            studio.goHome()
        }
        function test_videoTrackVisibilityAndSingleSelection() {
            studio.newProject("视频轨道")
            studio.importUrls([fixtureFiles[0]])
            tryVerify(() => studio.project.clips.length === 1, 12000)
            const original = studio.project.clips[0]
            studio.perform("addClip", {assetId: original.assetId, newVideoLane: true, startMs: 0})
            const overlay = studio.project.clips.find(c => !!c.videoLane)
            verify(!!overlay)
            compare(overlay.startMs, original.startMs)
            const first = item("timelineClip-" + original.id)
            const second = item("timelineClip-" + overlay.id)
            mouseClick(first)
            mouseClick(second, 10, 10, Qt.LeftButton, Qt.ShiftModifier)
            compare(studio.selectedClipId, overlay.id)
            const eyeName = "timelineVisibility-video-" + overlay.videoLane
            const eye = item(eyeName)
            mouseClick(eye)
            compare(clip(overlay.id).disabled, true)
            verify(!clip(original.id).disabled)
            studio.perform("remove", {clipId: overlay.id, ripple: true})
            tryVerify(() => !findVisible(app.contentItem, eyeName))
            compare(clip(original.id).startMs, original.startMs)
            studio.undo()
            verify(!!item(eyeName))
            compare(clip(overlay.id).disabled, true)
        }
        function test_assistantAudioEffects() {
            studio.newProject("助手编辑音频")
            studio.importUrls([fixtureFiles[3]])
            tryVerify(() => studio.project.clips.length === 1, 12000)
            const id = studio.project.clips[0].id
            studio.selectedClipId = id
            studio.send("将选中音频换成机器人，加上水下和延迟回声")
            tryVerify(() => clip(id)?.audioTimbre === "robot" && clip(id)?.audioEffects?.length === 2, 15000, studio.error)
            tryVerify(() => !studio.busy)
            const projectId = studio.project.id
            studio.goHome()
            studio.openProject(projectId)
            tryVerify(() => clip(id)?.audioTimbre === "robot" && clip(id)?.audioEffects?.includes("underwater"))
            studio.undoRound()
            tryVerify(() => !clip(id)?.audioTimbre && !clip(id)?.audioEffects)
            studio.goHome()
        }
        function test_inspectorDetachAudio() {
            studio.newProject("属性面板分离原声")
            waitForPolish(app.contentItem)
            verify(!findVisible(app.contentItem, "clipActions"), "草稿参数不应显示片段菜单")
            studio.importUrls(fixtureFiles)
            tryVerify(() => (studio.project.clips || []).length === 4, 16000)
            const asset = studio.assets.find(a => a.name === "有声.mp4")
            const id = studio.project.clips.find(c => c.assetId === asset.id).id
            pick(id, ["画面", "音频", "变速", "调节", "转场"], "画面")
            clickTab("音频")
            verify(item("inspectorSeparateStems").enabled)
            clickAudioChoice("inspectorDetachAudio")
            tryVerify(() => clip(id).audioDetached && studio.project.clips.some(c => c.separatedFrom === id), 2000, studio.error || "未拆出音轨")
            studio.undo()
            tryVerify(() => !clip(id).audioDetached && !studio.project.clips.some(c => c.separatedFrom === id))
        }
        function test_selection_data() {
            return [{tag:"light", mode:"light"}, {tag:"dark", mode:"dark"}]
        }
        function test_selection(data) {
            Ant.Theme.mode = data.mode
            compare(Ant.Theme.dark, data.mode === "dark")
            studio.newProject(data.mode === "light" ? "时间线属性 · 浅色" : "时间线属性 · 深色")
            studio.importUrls(fixtureFiles)
            tryVerify(() => (studio.project.clips || []).length === 4, 16000)
            function findAsset(name) { return studio.assets.find(a => a.name === name) }
            function idFor(name) { return studio.project.clips.find(c => c.assetId === findAsset(name).id).id }
            const video = idFor("有声.mp4"), silent = idFor("无声.mp4"), still = idFor("图片.png")
            const audio = idFor("音频.wav")
            compare(findAsset("有声.mp4").hasAudio, true)
            compare(findAsset("无声.mp4").hasAudio, false)
            studio.perform("voiceClip", {asset: findAsset("音频.wav"), startMs: 0, durationMs: 2200,
                text: "第一条字幕", caption: true})
            const voice = studio.project.clips.find(c => c.track === "voice").id
            const caption = studio.project.clips.find(c => c.track === "subtitle").id
            studio.perform("subtitle", {text: "第二条字幕", startMs: 2800, durationMs: 1600})
            const second = studio.project.clips.find(c => c.text === "第二条字幕").id
            tryVerify(() => !!findVisible(app.contentItem, "timelineClip-" + second))

            pick(video, ["画面", "音频", "变速", "调节", "转场"], "画面")
            clickTab("音频")
            compare(item("audioSourceType").text, "视频原声")
            writeNumber("volumeDbNumber", -6)
            tryVerify(() => Math.abs(clip(video).volume - Math.pow(10, -6 / 20)) < .001)
            clickTab("调节")
            writeNumber("grade-temperatureNumber", 25)
            tryVerify(() => clip(video).temperature === 25)
            capture(data.mode + "-adjustments")
            clickTab("音频")
            pick(silent, ["画面", "变速", "调节", "转场"], "画面")
            verify(!findVisible(app.contentItem, "inspectorTab-音频"))
            clickTab("变速")
            const inspector = pick(still, ["画面", "调节", "转场"], "画面")
            compare(inspector.kind, "image")
            compare(inspector.describe({track:"video"}, {kind:"video", waveform:[]}).kind, "silentVideo")
            compare(inspector.describe({track:"video"}, {kind:"video", waveform:[0, 0]}).kind, "video")
            item("editingWorkspace").inspectorTab = "变速"
            compare(inspector.tab, "画面")
            writeNumber("stillDuration", 2)
            tryVerify(() => clip(still).durationMs === 2000)

            pick(audio, ["音频", "变速", "转场"], "音频")
            compare(item("audioSourceType").text, "音频片段")
            verify(!findVisible(app.contentItem, "voiceToCaption"))
            writeNumber("audioFadeInMsNumber", .30)
            tryVerify(() => clip(audio).audioFadeInMs === 300)
            clickAudioChoice("audioPage-换音色")
            verify(!findVisible(app.contentItem, "voiceSpeech"))
            clickAudioChoice("audioPreset-deep")
            tryVerify(() => clip(audio).audioTimbre === "deep", 1500, studio.error || "未应用低沉音色")
            compare(item("audioPreset-deep").active, true)
            clickAudioChoice("audioFxPlayback")
            tryCompare(media, "playing", true)
            clickAudioChoice("audioFxPlayback")
            tryCompare(media, "playing", false)
            clickAudioChoice("audioPage-声音效果")
            clickAudioChoice("audioPreset-echo")
            clickAudioChoice("audioPreset-room")
            tryVerify(() => clip(audio).audioEffects.join(",") === "echo,room")
            studio.undo()
            tryVerify(() => clip(audio).audioEffects.join(",") === "echo")
            studio.redo()
            tryVerify(() => clip(audio).audioEffects.join(",") === "echo,room")
            clickTab("变速")
            pick(voice, ["音频", "变速", "转场"], "音频")
            compare(item("audioSourceType").text, "配音")
            writeNumber("volumeDbNumber", -3)
            tryVerify(() => Math.abs(clip(voice).volume - Math.pow(10, -3 / 20)) < .001)
            verify(clip(audio).volume !== clip(voice).volume)
            mouseClick(item("voiceToCaption"))
            tryCompare(studio, "selectedClipId", caption)
            pick(caption, ["文本", "朗读"], "文本")
            const input = item("captionInlineText")
            compare(input.text, "第一条字幕")
            compare(input.color.toString(), Ant.Theme.text.toString())
            mouseClick(input)
            input.forceActiveFocus()
            input.selectAll()
            inspectorFixture.enterText(input, "新字幕")
            compare(input.text, "新字幕")
            // Select the next subtitle before the save timer fires.
            pick(second, ["文本", "朗读"], "文本")
            tryVerify(() => clip(caption).text === "新字幕")
            compare(item("captionInlineText").text, "第二条字幕")
            verify(!findVisible(app.contentItem, "captionToVoice"))
            pick(caption, ["文本", "朗读"], "文本")
            writeNumber("captionFontSize", 16)
            mouseClick(item("captionBold"))
            mouseClick(item("captionBackplate"))
            mouseClick(item("captionColor-#ffe063"))
            mouseClick(item("captionPosition-top"))
            tryVerify(() => clip(caption).verticalAlign === "top")
            compare(clip(caption).fontSize, 16)
            compare(clip(caption).bold, false)
            compare(clip(caption).backplate, true)
            compare(clip(caption).color.toLowerCase(), "#ffe063")
            compare(clip(caption).text, "新字幕")
            compare(clip(second).text, "第二条字幕")
            media.seek(600)
            wait(250)
            capture(data.mode + "-subtitle")
            mouseClick(item("captionToVoice"))
            tryCompare(studio, "selectedClipId", voice)
            const lane = item("timelineClip-" + caption).parent
            mouseClick(lane, lane.width - 12, lane.height / 2)
            tryCompare(studio, "selectedClipId", "")
            compare(item("inspectorPane").kind, "empty")
            compare(item("inspectorPane").tabs.length, 0)
            compare(item("inspectorPane").activeTab, "")
            verify(!findVisible(app.contentItem, "captionInlineText"))
            if (data.mode === "dark") {
                // Put this edited caption over a known, solid-colour picture. Yellow
                // pixels in the top half can then come only from the subtitle.
                const start = clip(still).startMs
                studio.perform("resize", {width:320, height:180, fps:25})
                studio.perform("subtitle", {clipId:caption, startMs:start, durationMs:1800, fontSize:23,
                                           outlineEnabled:true, outlineWidth:3, outlineColor:"#ff00ff"})
                studio.perform("setWorkRange", {inMs:start, outMs:start + 1800})
                pick(caption, ["文本", "朗读"], "文本")
                media.seek(start + 500)
                if (nativePlaybackAvailable)
                    tryVerify(() => inspectorFixture.previewHasTopCaption(), 10000)
                exported.clear()
                studio.exportTo(inspectorFixture.outputFile())
                tryCompare(exported, "count", 1, 18000)
                compare(exported.signalArguments[0][1], "")
                verify(inspectorFixture.exportHasTopCaption(), "导出 MP4 缺少顶部黄色字幕或紫色描边")
                capture("dark-caption-over-solid")
            }
            pick(second, ["文本", "朗读"], "文本")
            const pending = item("captionInlineText")
            mouseClick(pending)
            pending.forceActiveFocus()
            pending.selectAll()
            inspectorFixture.enterText(pending, "离开草稿前保存")
            const projectId = studio.project.id
            studio.goHome()
            tryVerify(() => !app.editing)
            wait(60)
            studio.openProject(projectId)
            tryVerify(() => clip(second).text === "离开草稿前保存")
            compare(studio.error, "")
            studio.goHome()
        }
    }
}
