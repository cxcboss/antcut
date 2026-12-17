import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

ApplicationWindow {
    id: app
    property var styleSnapshot: studio.styleSnapshot()
    width: 1370
    height: 850
    minimumWidth: 950
    minimumHeight: 640
    visible: true
    property bool macTitleBar: Qt.platform.os === "osx"
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint | (macTitleBar ? (Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint) : 0)
    topPadding: 0
    color: Theme.canvas
    palette: Theme.controlsPalette
    Connections {
        target: studio
        function onSettingsChanged() { app.styleSnapshot = studio.styleSnapshot() }
        function onAppearanceRequested(mode) { Theme.mode = mode }
        function onUpdateCheckRequested() { if (app.updateService) app.updateService.check() }
        function onProjectViewPrepared(id) {
            // Reopening this ID also retires the previous workspace.
            if (id === app.visibleProjectId) ++app.binImportWorkspaceGeneration
        }
        function onFeedbackPosted(message, error) {
            if (error) app.showNotice(message, "error", 6800)
            else if (message !== "已保存" && !message.startsWith("已保存 · ") &&
                     !message.startsWith("正在") && !studio.busy)
                app.showNotice(message)
        }
        function onFeedbackChanged() {
            if (notice.tone === "error" && !studio.error) notice.dismiss()
        }
    }
    title: editing ? studio.project.name + " · 剪辑蚁" : "项目文件 · 剪辑蚁"
    font.family: macTitleBar ? "PingFang SC" : "Microsoft YaHei UI"
    font.pixelSize: 13
    property var updateService: null
    readonly property bool hasUpdate: !!updateService && !!updateService.latestVersion
    readonly property bool editing: !!studio.projectId
    readonly property string visibleProjectId: workspaceLoader.visible ? studio.projectId : ""
    onVisibleProjectIdChanged: {
        ++binImportWorkspaceGeneration
        if (visibleProjectId) studio.projectWorkspaceReady(visibleProjectId)
        if (keepWorkspace && !Theme.reduceMotion && (visibleProjectId || !editing))
            workspaceEntrance.restart()
    }
    property bool keepWorkspace: false
    FrameAnimation {
        running: !app.keepWorkspace
        onTriggered: app.keepWorkspace = true
    }
    readonly property var exportSegments: studio.project.exportSegments || []
    readonly property bool editorObscured: editorKeys.blocked
    readonly property bool nativeVideoSheet: Qt.platform.os === "osx" && studio.manualVideoSheetOpen === true
    NormalRolePopupScope { id: normalApplicationMenus }
    // Opt-in presenter may never occupy a second app/global modal lane.
    // Use closure latches as well as the existing keyboard ownership gate.
    readonly property bool normalRoleOverlayBlocked: studio.normalRoleUiEnabled === true &&
        (editorObscured || normalApplicationMenus.engaged || editorKeys.normalRoleShortcutBlocked || normalSettings.engaged || normalModels.engaged ||
         normalManagement.engaged || normalName.engaged || normalExportSegments.engaged || normalBeat.engaged ||
         normalSearch.engaged || normalSpeech.engaged || normalFinish.engaged || normalFiles.engaged || normalSample.engaged ||
         normalOutput.engaged || normalFolderSource.engaged || normalFolderOutput.engaged || normalRelink.engaged)
    NormalRolePopupFence { id: normalSettings; target: settingsDialog }
    NormalRolePopupFence { id: normalModels; target: modelsDialog }
    NormalRolePopupFence { id: normalManagement; target: managementDialog }
    NormalRolePopupFence { id: normalName; target: nameDialog }
    NormalRolePopupFence { id: normalExportSegments; target: exportSegmentsDialog }
    NormalRolePopupFence { id: normalBeat; target: beatDialog.item }
    NormalRolePopupFence { id: normalSearch; target: searchDialog.item }
    NormalRolePopupFence { id: normalSpeech; target: speechDialog.item }
    NormalRolePopupFence { id: normalFinish; target: finishDialog.item }
    NormalRolePopupFence { id: normalFiles; target: files; nativeDialog: true }
    NormalRolePopupFence { id: normalSample; target: sample; nativeDialog: true }
    NormalRolePopupFence { id: normalOutput; target: output; nativeDialog: true }
    NormalRolePopupFence { id: normalFolderSource; target: folderSource; nativeDialog: true }
    NormalRolePopupFence { id: normalFolderOutput; target: folderOutput; nativeDialog: true }
    NormalRolePopupFence { id: normalRelink; target: replacementFile; nativeDialog: true }
    property string management: ""
    property bool loadManagerPanel: false
    readonly property var managerPanel: managerLoader.item
    property bool attaching: false
    property bool importIntoBin: false
    property double binImportWorkspaceGeneration: 0
    property var binImportRequest: null
    readonly property bool binImportProjectReady: visible && !!workspaceLoader.item && !!visibleProjectId &&
        studio.projectId === visibleProjectId && studio.project.id === visibleProjectId
    // These are keyboard admission rules only. A normal mouse import keeps
    // its original Studio rules, including concurrent scans or export.
    readonly property bool canPickIntoBinByShortcut: active && binImportProjectReady && !binImportRequest &&
        !editorKeys.binImportPopupOpen && !workspaceLoader.item.nativeInspectorDialogOpen &&
        !media.exporting && !studio.importActivity.some(row => row.projectId === visibleProjectId &&
            (row.stage === "scan" || row.stage === "read"))
    property string promptTitle: ""
    property bool optionalPrompt: false
    property var applyPrompt
    property string learnId: ""
    property var learnDimensions: []
    property string learnName: ""
    property string learnConnectionId: ""
    property string learnModel: ""
    // Expose the current visible notice without letting a preview action
    // overwrite the independently queued workspace notification.
    readonly property alias workspaceNotification: notice
    readonly property var notification: workspaceLoader.item?.douyinActionNotice?.presented
        ? workspaceLoader.item.douyinActionNotice : notice
    function showNotice(message, tone = "info", duration = 3300) {
        return notice.present(message, tone, duration)
    }
    function dismissNotice(id) { notice.dismiss(id) }
    function showSettings() { settingsDialog.open() }
    function showExportQuality(record) {
        managementDialog.close()
        toolDialog(finishDialog).openExport(record)
    }
    // Keep each tool's state after first use; its player and controls needn't
    // participate in startup or edit notifications before then.
    component ToolLoader: Loader {
        active: false
        anchors.fill: parent
    }
    ToolLoader { id: beatDialog; sourceComponent: BeatDraftTool { parent: app.contentItem } }
    ToolLoader { id: searchDialog; sourceComponent: ShotSearchTool { parent: app.contentItem } }
    ToolLoader { id: speechDialog; sourceComponent: SpeechReviewTool { parent: app.contentItem } }
    ToolLoader { id: finishDialog; sourceComponent: FinishTools {} }
    function toolDialog(loader) {
        loader.active = true
        return loader.item
    }
    readonly property bool editingToolOpen: !!(beatDialog.item?.visible || searchDialog.item?.visible ||
                                               speechDialog.item?.visible || finishDialog.item?.visible)
    Shortcut {
        sequences: [StandardKey.Preferences]
        context: Qt.ApplicationShortcut
        enabled: !editorKeys.blocked && !workspaceLoader.item?.modalOpen && !workspaceLoader.item?.normalRoleShortcutBlocked &&
                 !app.normalRoleOverlayBlocked && !nameDialog.visible && !managementDialog.visible && !files.visible && !sample.visible &&
                 !output.visible && !folderSource.visible && !folderOutput.visible && !replacementFile.visible
        onActivated: if (!workspaceLoader.item?.normalRoleShortcutBlocked && !app.normalRoleOverlayBlocked) app.showSettings()
    }
    function showShortcuts() { editorKeys.open() }
    function prompt(title, value, cb, optional = false) {
        promptTitle = title
        optionalPrompt = optional
        applyPrompt = cb
        promptField.text = value
        nameDialog.open()
        promptField.forceActiveFocus()
        promptField.selectAll()
    }
    function retireClosedBinImport(request) {
        if (!request) return
        // Accept/reject owns the current Qt signal turn. A bare close
        // cannot leave a usable bin request or clear a newer one.
        Qt.callLater(() => {
            if (!files.visible && binImportRequest === request) binImportRequest = null
        })
    }
    function pick(attach, toBin = false) {
        if (binImportRequest) return  // one owner for the shared chooser
        if (toBin) {
            if (attach || !binImportProjectReady || files.visible) return
            binImportRequest = {projectId: visibleProjectId, workspace: workspaceLoader.item,
                generation: binImportWorkspaceGeneration}
        }
        attaching = attach
        importIntoBin = toBin
        files.open()
        if (toBin && !files.visible) retireClosedBinImport(binImportRequest)
    }
    property string relinkId: ""
    function fileUrl(path) {
        const normalized = path.replace(/\\/g, "/")
        const parts = normalized.split("/").map(encodeURIComponent)
        if (/^[a-zA-Z]:\//.test(normalized))
            return "file:///" + normalized[0] + ":/" + parts.slice(1).join("/")
        if (Qt.platform.os === "windows" && normalized.startsWith("//"))
            return "file:" + parts.join("/")
        return "file://" + parts.join("/")
    }
    function relink(id) {
        relinkId = id
        const path = assetFor(id).path || ""
        if (path.lastIndexOf("/") > 0)
            replacementFile.currentFolder = fileUrl(path.substring(0, path.lastIndexOf("/")))
        replacementFile.open()
    }
    FileDialog {
        id: replacementFile
        objectName: "relinkDialog"
        title: "重新关联原片"
        onAccepted: studio.perform("relinkAsset", {
            assetId: app.relinkId,
            path: selectedFile
        })
    }
    function learn(id, dims, name, connectionId, model) {
        learnId = id
        learnName = name || ""
        learnDimensions = dims
        learnConnectionId = connectionId || ""
        learnModel = model || ""
        sample.open()
    }
    function learnFromVideo() {
        showManager("剪辑风格")
        Qt.callLater(() => managerPanel?.openLearning(""))
    }
    function showModels(id) { modelsDialog.show(id) }
    ModelSelection { id: modelsDialog }
    function closeManager() {
        managementDialog.close()
    }
    function showManager(name) {
        if (name === "用量统计" && !editing) {
            managementDialog.close()
            projectLibrary.enter(name)
            return
        }
        management = name
        if (name !== "用量统计") loadManagerPanel = true
        managementDialog.open()
    }
    function formatTime(ms) {
        let s = Math.floor(Math.max(0, ms || 0) / 1000)
        return Math.floor(s / 60).toString().padStart(2, "0") + ":" + (s % 60).toString().padStart(2, "0")
    }
    readonly property real timecodeFps: Math.max(1, Number(studio.project.fps) || 30)
    function formatTimecode(ms) {
        const fps = timecodeFps
        const nominal = Math.round(fps)
        const frame = Math.floor((Math.max(0, ms || 0) + .5) * fps / 1000)
        const seconds = Math.floor(frame / nominal)
        return [Math.floor(seconds / 3600), Math.floor(seconds / 60) % 60, seconds % 60, frame % nominal]
            .map(n => String(n).padStart(2, "0")).join(":")
    }
    function assetFor(id) { return id && studio.assetRevision ? studio.assetById(id) : {} }
    property bool onlyRegisterSource: false
    function pickFolder(registerOnly = false) {
        onlyRegisterSource = registerOnly
        folderSource.open()
    }
    function selectOutputDirectory() {
        if (studio.outputDirectory)
            folderOutput.currentFolder = fileUrl(studio.outputDirectory)
        folderOutput.open()
    }
    FolderDialog {
        id: folderSource
        title: "添加源文件夹"
        onAccepted: if (app.onlyRegisterSource) {
            studio.perform("addSource", {
                path: selectedFolder
            })
        } else {
            studio.attachUrls([selectedFolder])
        }
    }
    FolderDialog {
        id: folderOutput
        title: "选择默认导出位置"
        onAccepted: studio.perform("setOutputDirectory", {path: selectedFolder})
    }
    function newProject() {
        prompt("新建项目", "", name => studio.newProject(name), true)
    }
    function exportFile() {
        if (Qt.platform.os === "osx" && (nativeVideoSheet || output.visible ||
                (typeof studio.requestManualVideoSave === "function" && studio.requestManualVideoSave()))) return
        output.currentFile = fileUrl(studio.suggestedExportFile())
        output.open()
    }
    FileDialog {
        id: files
        objectName: "localMediaFilePicker"
        title: app.attaching ? "添加到对话" : "导入本地素材"
        fileMode: FileDialog.OpenFiles
        onAccepted: {
            if (app.importIntoBin) {
                const request = app.binImportRequest
                app.binImportRequest = null
                if (request && app.binImportProjectReady && request.projectId === app.visibleProjectId &&
                        request.workspace === workspaceLoader.item && request.generation === app.binImportWorkspaceGeneration)
                    studio.importBinUrls(selectedFiles)
            } else if (app.attaching) studio.attachUrls(selectedFiles)
            else studio.importUrls(selectedFiles)
        }
        onRejected: app.binImportRequest = null
        onVisibleChanged: if (!visible) app.retireClosedBinImport(app.binImportRequest)
    }
    FileDialog {
        id: sample
        objectName: "styleSamplePicker"
        title: "选择学习样片"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["视频、音频和文案 (*.mp4 *.mov *.m4v *.mkv *.webm *.mp3 *.wav *.m4a *.aiff *.srt *.vtt *.txt *.md)", "所有文件 (*)"]
        onAccepted: app.startStyleLearning(selectedFiles)
    }
    function startStyleLearning(files) {
        if (!files.length) return ""
        if (learnId) {
            studio.learnStyleFiles(learnId, files, learnDimensions, learnConnectionId, learnModel)
            return learnId
        }
        const id = studio.learnNewStyleFiles(learnName, files, learnDimensions, learnConnectionId, learnModel)
        if (id) managerPanel?.revealStyle(id)
        return id
    }
    FileDialog {
        id: output
        title: "导出视频"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "mp4"
        nameFilters: ["MP4 视频 (*.mp4)"]
        onAccepted: studio.exportTo(selectedFile)
    }
    AntDialog {
        id: exportSegmentsDialog
        objectName: "exportSegmentsDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "导出片段"
        width: Math.min(390, app.width - 50)
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, Math.max(36, count * 36))
                model: app.exportSegments
                clip: true
                delegate: RowLayout {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 36
                    LabelText {
                        Layout.fillWidth: true
                        text: String(index + 1).padStart(2, "0") + "  " + app.formatTimecode(modelData.inMs) + " – " + app.formatTimecode(modelData.outMs)
                    }
                    ActionButton {
                        text: "移除"
                        plain: true
                        onClicked: studio.perform("removeExportSegment", {segmentId: modelData.id})
                    }
                }
                LabelText { anchors.centerIn: parent; visible: !app.exportSegments.length; text: "暂无导出片段" }
                ScrollBar.vertical: ScrollBar {}
            }
            ActionButton {
                objectName: "clearExportSegmentsAction"
                text: "清空列表"
                enabled: app.exportSegments.length > 0
                onClicked: studio.perform("clearExportSegments", {})
            }
        }
    }
    AntDialog {
        id: nameDialog
        anchors.centerIn: parent
        modal: true
        acceptEnabled: app.optionalPrompt || !!promptField.text.trim()
        title: app.promptTitle
        width: 320
        standardButtons: Dialog.Ok | Dialog.Cancel
        AntField {
            id: promptField
            width: parent.width
            maximumLength: 128
            placeholderText: app.optionalPrompt ? "未命名项目" : ""
            onAccepted: if (nameDialog.acceptEnabled) nameDialog.accept()
        }
        onAccepted: if (nameDialog.acceptEnabled)
            app.applyPrompt(promptField.text.trim())
    }
    AntDialog {
        id: settingsDialog
        objectName: "applicationSettings"
        anchors.centerIn: parent
        modal: true
        width: 430
        title: "设置"
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 16
            RowLayout {
                Layout.fillWidth: true
                spacing: 18
                LabelText {
                    text: "外观"
                    font.weight: Font.Medium
                    Layout.fillWidth: true
                }
                Rectangle {
                    color: Theme.inset
                    border.color: Theme.line
                    radius: 7
                    implicitWidth: appearanceChoices.implicitWidth + 6
                    implicitHeight: appearanceChoices.implicitHeight + 6
                    Row {
                        id: appearanceChoices
                        anchors.centerIn: parent
                        spacing: 2
                        Repeater {
                            model: [{mode: "system", label: "跟随系统"}, {mode: "light", label: "浅色"}, {mode: "dark", label: "深色"}]
                            RadioButton {
                                id: choice
                                required property var modelData
                                objectName: "appearance-" + modelData.mode
                                text: modelData.label
                                Accessible.name: modelData.label
                                checked: Theme.mode === modelData.mode
                                onClicked: Theme.mode = modelData.mode
                                hoverEnabled: true
                                leftPadding: 10
                                rightPadding: 10
                                implicitHeight: Theme.controlSm
                                indicator: null
                                contentItem: LabelText {
                                    text: choice.text
                                    color: choice.checked ? Theme.text : Theme.secondary
                                    font.weight: choice.checked ? Font.DemiBold : Font.Normal
                                    horizontalAlignment: Text.AlignHCenter
                                }
                                background: Rectangle {
                                    radius: 5
                                    color: choice.down ? Theme.pressed : choice.checked ? Theme.raised : choice.hovered ? Theme.hover : "transparent"
                                    border.color: choice.visualFocus ? Theme.focus : choice.checked ? Theme.line : "transparent"
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                LabelText { text: "剪辑分析"; font.weight: Font.Medium; Layout.fillWidth: true }
                AntComboBox {
                    objectName: "filmQuality"
                    Accessible.name: "剪辑分析精度"
                    implicitWidth: 112
                    model: ["经济", "平衡", "精细"]
                    currentIndex: ["economy", "balanced", "fine"].indexOf(studio.filmQuality)
                    onActivated: index => studio.setFilmSettings(["economy", "balanced", "fine"][index], studio.filmParallel)
                }
                AntComboBox {
                    objectName: "filmParallel"
                    Accessible.name: "同时剪辑上限"
                    implicitWidth: 112
                    model: ["并发 1", "并发 2", "并发 3", "并发 4"]
                    currentIndex: studio.filmParallel - 1
                    onActivated: index => studio.setFilmSettings(studio.filmQuality, index + 1)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                LabelText { text: "语音处理"; font.weight: Font.Medium; Layout.fillWidth: true }
                AntComboBox {
                    objectName: "speechProcessingMode"
                    Accessible.name: "语音处理模式"
                    implicitWidth: 160
                    textRole: "label"
                    model: [{id: "performance", label: "性能模式"}, {id: "fast", label: "极速模式"}]
                    currentIndex: studio.speechMode === "fast" ? 1 : 0
                    onActivated: index => studio.speechMode = model[index].id
                }
            }
            LabelText {
                Layout.fillWidth: true
                text: studio.speechMode === "fast" ? "加快本地语音处理，占用更多内存。" : "降低本地语音处理的内存占用。"
                color: Theme.secondary
                font.pixelSize: 11
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    LabelText { text: "诊断日志"; font.weight: Font.Medium }
                    LabelText { text: "每次启动单独记录，保留 7 天。"; color: Theme.secondary; font.pixelSize: 11 }
                }
                ActionButton {
                    objectName: "openLogDirectory"
                    text: "打开日志目录"
                    onClicked: studio.openLogDirectory()
                }
            }
            Rectangle {
                visible: !!app.updateService
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.line
            }
            ColumnLayout {
                id: updatePane
                visible: !!app.updateService
                Layout.fillWidth: true
                spacing: 9
                readonly property var updater: app.updateService
                readonly property string state: updater ? updater.state : "idle"
                readonly property bool downloading: state === "downloading"
                RowLayout {
                    Layout.fillWidth: true
                    LabelText { text: "版本更新"; font.weight: Font.Medium; Layout.fillWidth: true }
                    LabelText { text: updatePane.updater ? "当前版本 " + updatePane.updater.version : ""; color: Theme.secondary }
                }
                AntReadOnlyText {
                    objectName: "updateStatusDetail"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!text
                    maximumHeight: Theme.diagnosticMaximumHeight
                    color: updatePane.state === "error" ? Theme.danger : Theme.secondary
                    text: {
                        if (!updatePane.updater) return ""
                        switch (updatePane.state) {
                        case "checking": return "正在检查更新…"
                        case "available": return "可下载 " + updatePane.updater.latestVersion + " · " + updatePane.updater.packageSize
                        case "downloading": return updatePane.updater.transferSize
                        case "downloaded": return "已下载 剪辑蚁_" + updatePane.updater.latestVersion + ".zip"
                        case "current": return "已是最新版本"
                        case "unpublished": return "这个平台暂无可下载的版本"
                        case "error": return updatePane.updater.error
                        default: return ""
                        }
                    }
                }
                AntProgressBar {
                    objectName: "updateProgress"
                    visible: updatePane.downloading
                    Layout.fillWidth: true
                    value: updatePane.updater ? updatePane.updater.progress : 0
                }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton {
                        text: "检查更新"
                        objectName: "checkForUpdates"
                        enabled: updatePane.state !== "checking" && !updatePane.downloading
                        onClicked: updatePane.updater.check()
                    }
                    ActionButton {
                        text: updatePane.downloading ? "取消下载" : "下载更新"
                        objectName: "downloadUpdate"
                        visible: app.hasUpdate && updatePane.state !== "downloaded"
                        enabled: updatePane.state !== "checking"
                        primary: !updatePane.downloading
                        onClicked: updatePane.downloading ? updatePane.updater.cancelDownload() : updatePane.updater.download()
                    }
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        text: "打开下载目录"
                        onClicked: updatePane.updater.openDownloads()
                    }
                }
            }
        }
    }
    AntDialog {
        id: managementDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(app.management === "用量统计" ? 970 : app.management === "模型连接" ? 720 : 800, app.width - 64)
        height: Math.min(650, app.height - 64, app.management === "模型连接" ? 210 + studio.connections.length * 80 : 650)
        objectName: "managementDialog"
        title: app.management === "模型连接" ? "模型设置" : app.management
        standardButtons: Dialog.Close
        Item {
            anchors.fill: parent
            Loader {
                id: managerLoader
                active: app.loadManagerPanel
                visible: managementDialog.visible && app.management !== "用量统计"
                anchors.fill: parent
                sourceComponent: Component { Manager { section: app.management; host: app } }
            }
            Loader {
                active: managementDialog.visible && app.management === "用量统计"
                anchors.fill: parent
                sourceComponent: Component { UsagePage {} }
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            color: Theme.surface
            MouseArea {
                anchors.fill: parent
                onPressed: app.startSystemMove()
                onDoubleClicked: if (app.visibility === Window.Maximized)
                    app.showNormal()
                else
                    app.showMaximized()
            }
            LabelText {
                anchors.centerIn: parent
                width: Math.min(parent.width * .35, Math.max(0, parent.width - 2 * (titleActions.width + 22)))
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                visible: !switchProject.visible
                text: app.editing ? studio.project.name : "项目文件"
                font.weight: Font.DemiBold
            }
            AntComboBox {
                id: switchProject
                anchors.centerIn: parent
                visible: app.editing && projectLibrary.openedGroup.length > 1
                width: Math.min(240, parent.width * .26)
                textRole: "name"
                valueRole: "id"
                model: projectLibrary.openedGroup
                currentIndex: model.findIndex(row => row.id === studio.projectId)
                displayText: studio.project.name || ""
                Accessible.name: "切换项目"
                onActivated: i => studio.openProjectFromLibrary(model[i].id)
            }
            ActionButton {
                objectName: "backToProjectLibrary"
                anchors.left: parent.left
                anchors.leftMargin: app.macTitleBar ? 82 : 12
                anchors.verticalCenter: parent.verticalCenter
                visible: app.editing
                text: "项目文件"
                glyph: "homeFolder"
                onClicked: studio.goHome()
            }
            Row {
                id: titleActions
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                readonly property int iconExtent: 20
                ActionButton {
                    objectName: "saveStatusButton"
                    visible: app.editing
                    plain: true
                    glyph: "titleSave"
                    glyphSize: titleActions.iconExtent
                    hint: (studio.saved ? "已保存" : "保存中") + " · 查看编辑历史"
                    opacity: studio.saved ? 1 : 0.55
                    onClicked: app.showManager("编辑历史")
                }
                ActionButton {
                    id: assistantToggle
                    objectName: "toggleAssistantDock"
                    visible: app.editing
                    glyph: "titleAssistant"
                    glyphSize: titleActions.iconExtent
                    plain: true
                    active: workspaceLoader.item?.assistantVisible ?? false
                    hint: active ? "收起剪辑助手" : "展开剪辑助手"
                    Accessible.name: hint
                    onClicked: {
                        workspaceLoader.item?.toggleAssistant()
                        if (!workspaceLoader.item?.assistantVisible) forceActiveFocus(Qt.ShortcutFocusReason)
                    }
                }
                ActionButton {
                    objectName: "appSettingsButton"
                    text: app.editing ? "" : app.hasUpdate ? "设置 · 有更新" : "设置"
                    glyph: "titleSettings"
                    glyphSize: titleActions.iconExtent
                    plain: true
                    hint: app.hasUpdate ? "有可用更新" : "设置"
                    Accessible.name: app.hasUpdate ? "设置 · 有可用更新" : "设置"
                    onClicked: app.showSettings()
                    Rectangle {
                        visible: app.hasUpdate
                        width: 6; height: 6; radius: 3
                        color: Theme.accent
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 4
                    }
                }
                ActionButton {
                    id: editingToolsButton
                    objectName: "editingToolsButton"
                    visible: false
                    text: "剪辑工具"
                    glyph: "editTune"
                    onClicked: editingToolsMenu.popup(editingToolsButton, 0, editingToolsButton.height)
                    AntMenu {
                        id: editingToolsMenu
                        normalRolePopupOwner: normalApplicationMenus
                        objectName: "editingToolsMenu"
                        popupType: Popup.Item
                        AntMenuItem { objectName: "beatDraftAction"; text: "卡点草稿"; onTriggered: app.toolDialog(beatDialog).open() }
                        AntMenuItem { objectName: "shotSearchAction"; text: "素材搜索"; onTriggered: app.toolDialog(searchDialog).open() }
                        AntMenuItem { objectName: "speechReviewAction"; text: "口播文稿"; onTriggered: app.toolDialog(speechDialog).open() }
                        AntMenuItem { objectName: "finishToolsAction"; text: "竖屏构图与质检"; onTriggered: app.toolDialog(finishDialog).open() }
                    }
                }
                ActionButton {
                    id: exportAction
                    objectName: "exportAction"
                    readonly property alias segmentsMenu: exportSegmentsMenu
                    visible: app.editing
                    enabled: media.exporting || (!studio.busy && !media.preparingTimeline && media.durationMs > 0)
                    primary: enabled
                    primaryColor: Theme.accent
                    glyph: "titleExport"
                    glyphSize: titleActions.iconExtent
                    text: media.exporting ? "取消导出 " + Math.round(media.exportProgress * 100) + "%"
                        : app.exportSegments.length ? "导出 · " + app.exportSegments.length : "导出"
                    onClicked: {
                        if (media.exporting) media.cancelExport()
                        else if (app.exportSegments.length) exportSegmentsMenu.popup(exportAction, 0, exportAction.height)
                        else app.exportFile()
                    }
                    AntMenu {
                        id: exportSegmentsMenu
                        normalRolePopupOwner: normalApplicationMenus
                        objectName: "exportSegmentsMenu"
                        popupType: Popup.Item
                        AntMenuItem {
                            objectName: "exportAllSegmentsAction"
                            text: "导出全部片段（" + app.exportSegments.length + "）"
                            onTriggered: studio.exportSavedSegments()
                        }
                        AntMenuItem { text: "管理导出片段…"; onTriggered: exportSegmentsDialog.open() }
                        AntMenuItem { text: "另存为视频…"; onTriggered: app.exportFile() }
                    }
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            visible: app.editing && (inspectionNote.text.length > 0 || !!stopInspection.operation)
            LabelText {
                id: inspectionNote
                objectName: "manualExportInspectionNote"
                text: Qt.platform.os === "osx" ? (studio.manualVideoNote || "") : ""
                visible: app.editing && text.length > 0
                height: Theme.controlSm
                color: Theme.secondary
            }
            ActionButton {
                id: stopInspection
                objectName: "stopManualExportInspection"
                readonly property var operation: Qt.platform.os === "osx" ? studio.manualVideoStopAction : null
                property var pressedOperation: null
                visible: app.editing && !!operation
                enabled: visible
                plain: true
                text: "停止核验"
                onPressed: pressedOperation = operation
                onCanceled: pressedOperation = null
                onClicked: {
                    const original = pressedOperation
                    pressedOperation = null
                    if (original && original === operation) original.trigger()
                }
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            id: workspaceSurface
            property real progress: 1
            opacity: 0.80 + progress * 0.20
            transform: Translate { y: (1 - workspaceSurface.progress) * (app.editing ? 7 : -5) }
            NumberAnimation {
                id: workspaceEntrance
                target: workspaceSurface
                property: "progress"
                from: 0
                to: 1
                duration: 230
                easing.type: Easing.BezierSpline
                easing.bezierCurve: [0.22, 1, 0.36, 1, 1, 1]
            }
            Connections {
                target: Theme
                function onReduceMotionChanged() {
                    if (Theme.reduceMotion) workspaceEntrance.complete()
                }
            }
            Library {
                id: projectLibrary
                objectName: "projectLibrary"
                anchors.fill: parent
                visible: !app.editing
                enabled: visible
                host: app
            }
            Loader {
                id: workspaceLoader
                anchors.fill: parent
                active: app.editing || app.keepWorkspace
                asynchronous: app.keepWorkspace
                visible: app.editing && status === Loader.Ready
                enabled: visible
                onLoaded: app.keepWorkspace = true
                sourceComponent: editor
            }
            LabelText {
                anchors.centerIn: parent
                visible: app.editing && !workspaceLoader.visible
                text: "正在打开项目…"
                color: Theme.secondary
            }
        }
    }
    Component {
        id: editor
        Editor {
            host: app
        }
    }
    NoticeCard {
        id: notice
        objectName: "appNotification"
        parent: app.contentItem
        suspended: app.editorObscured || !!workspaceLoader.item?.modalOpen || !!workspaceLoader.item?.playerFocused
        topOffset: Theme.noticeTopClearance + (workspaceLoader.item?.assistantStatusHeight || 0)
        // Do not overlay the pending proposal's review/apply controls. Preserve
        // the normal notice position when the assistant dock is not visible.
        x: Math.max(12, (parent?.width || 0) - width - 12 -
                    (workspaceLoader.visible ? (workspaceLoader.item?.proposalNoticeInset || 0) : 0))
        onCloseRequested: (message, tone) => {
            if (tone === "error" && studio.error === message) studio.clearError()
        }
    }
    EditorKeys {
        id: editorKeys
        host: app
        editor: workspaceLoader.visible ? workspaceLoader.item : null
        blocked: app.editingToolOpen || settingsDialog.visible || managementDialog.visible || modelsDialog.visible || nameDialog.visible || files.visible || sample.visible || exportSegmentsDialog.visible ||
                 output.visible || app.nativeVideoSheet || folderSource.visible || folderOutput.visible || replacementFile.visible
    }
}
