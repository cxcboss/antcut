import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    required property var host
    required property var editor
    required property bool blocked
    readonly property bool normalRoleShortcutBlocked: normalShortcutFence.engaged
    readonly property bool binImportPopupOpen: {
        // Local Qt Quick overlay only, including non-opt-in popup owners.
        const layer = Overlay.overlay
        if (!layer) return true
        for (let i = 0; i < layer.children.length; ++i)
            if (layer.children[i].visible) return true
        return false
    }
    NormalRolePopupFence { id: normalShortcutFence; target: sheet }
    readonly property var timeline: editor ? editor.timelineView : null
    readonly property var clip: timeline ? timeline.selected : ({})
    readonly property bool typing: {
        let item = host.activeFocusItem
        while (item) {
            // A selectable read-only chat message is also a text context.
            // Cmd+A/C/Delete must not operate on the timeline while it owns focus.
            if (item.cursorPosition !== undefined && item.readOnly !== undefined &&
                    (!item.readOnly || item.selectByMouse))
                return true
            item = item.parent
        }
        return false
    }
    readonly property var groups: ["时间线", "播放器", "基础"]
    readonly property var bindings: [
        ["时间线","分离音频",["Ctrl+Alt+S"],"detachAudio"],
        ["时间线","分割",["Ctrl+B"],"split"], ["时间线","批量分割",["Ctrl+Shift+B"],"all"],
        ["时间线","鼠标选择模式",["A"],"select"], ["时间线","鼠标分割模式",["B"],"blade"],
        ["时间线","全选时间线片段",["Ctrl+A"],"selectAll"],
        ["时间线","向左裁剪",["Q"],"leftTrim"], ["时间线","向右裁剪",["W"],"rightTrim"],
        ["时间线","主轨磁吸",["P"],"magnetic"], ["时间线","吸附开关",["N"],"snap"],
        ["时间线","轨道放大",["Ctrl++","Ctrl+="],"zoomIn"], ["时间线","轨道缩小",["Ctrl+-"],"zoomOut"],
        ["时间线","全局预览缩放",["Shift+Z"],"fit"], ["时间线","显示 / 隐藏轨道",["V"],"enable"],
        ["时间线","添加标记",["M"],"mark"], ["时间线","下一标记",["Shift+M"],"nextMark"],
        ["时间线","上一标记",["Alt+Shift+M"],"prevMark"], ["时间线","区域入点",["I"],"in"],
        ["时间线","区域出点",["O"],"out"], ["时间线","以片段选定区域",["Shift+X"],"clipRange"],
        ["时间线","取消选定区域",["Alt+X"],"clearRange"], ["时间线","唤起变速面板",["Ctrl+R"],"speed"],
        ["时间线","上一帧",["Left"],"prevFrame"], ["时间线","下一帧",["Right"],"nextFrame"],
        ["时间线","上一个分割点",["Up"],"prevCut"], ["时间线","下一个分割点",["Down"],"nextCut"],
        ["时间线","定位到首帧",["Home"],"start"], ["时间线","定位到尾帧",["End"],"end"],
        ["时间线","音量 +0.1 dB",["Ctrl+Alt+."],"louder"], ["时间线","音量 −0.1 dB",["Ctrl+Alt+,"],"softer"],
        ["播放器","播放 / 暂停",["Space"],"play"], ["播放器","播放器全屏 / 退出",["Ctrl+Shift+F"],"playerFull"],
        ["基础","复制",["Ctrl+C"],"copy"], ["基础","剪切",["Ctrl+X"],"cut"], ["基础","粘贴",["Ctrl+V"],"paste"],
        ["基础","复制属性",["Ctrl+Shift+C"],"copyAttrs"], ["基础","粘贴属性",["Ctrl+Shift+V"],"pasteAttrs"],
        ["基础","删除",["Backspace","Delete"],"delete"], ["基础","撤销",["Ctrl+Z"],"undo"],
        ["基础","重做",(Qt.platform.os === "windows" ? ["Ctrl+Shift+Z","Ctrl+Y"] : ["Ctrl+Shift+Z"]),"redo"], ["基础","导入媒体",["Ctrl+I"],"import"],
        ["基础","导入到素材库",["Ctrl+Shift+I"],"importBin"],
        ["基础","导出",["Ctrl+E"],"export"], ["基础","新建草稿",["Ctrl+N"],"new"],
        ["基础","切换素材面板",["Alt+1"],"material"], ["基础","返回草稿页",["Ctrl+Alt+Q"],"home"],
        ["基础","全屏",["Ctrl+F"],"full"], ["基础","取消选择 / 退出预览或全屏",["Escape"],"escape"]
    ]
    function enabledFor(action) {
        if (blocked || sheet.visible || editor?.modalOpen || typing || editor?.assistantFocused || editor?.normalRoleShortcutBlocked ||
                host.normalRoleOverlayBlocked === true) return false
        // Navigation and creation do not write the current protected timeline.
        // Studio.busy is scoped by the current project (including dispatch), not all jobs.
        if (action === "export" && Qt.platform.os === "osx" && media.exporting) return false
        if (action === "home") return host.editing
        if (action === "new") return true
        if (host.editing && (editor?.interactionLocked || studio.busy)) {
            return !!editor?.readOnlyPreview && ["play","prevFrame","nextFrame","start","end"].includes(action)
        }
        if (editor?.playerFocused && !["play","prevFrame","nextFrame","playerFull","escape"].includes(action)) return false
        if (!host.editing || !editor || !timeline) return false
        if (action === "importBin") return !!host.activeFocusItem && host.canPickIntoBinByShortcut
        if (action === "delete") return !!timeline.selectedCut || timeline.selectedIds.length > 0 || editor.canDeleteBinSelection
        if (action === "cut" && timeline.selectedIds.length > 1) return false
        if (["copy","cut","copyAttrs","pasteAttrs","delete","leftTrim","rightTrim","clipRange","enable"].includes(action))
            return !!clip.id
        if (action === "detachAudio") return timeline.canDetach
        if (["louder","softer"].includes(action)) return !!clip.id && clip.track !== "subtitle" && !clip.audioDetached
        return true
    }
    function run(key) {
        const t = timeline, at = media.positionMs
        switch (key) {
        case "new": host.newProject(); break
        case "detachAudio": studio.perform("detachAudio", {clipId: clip.id}); break
        case "undo": studio.undo(); break
        case "redo": studio.redo(); break
        case "import": host.pick(false); break
        case "importBin":
            if (enabledFor(key)) host.pick(false, true)
            break
        case "export": if (media.durationMs > 0) host.exportFile(); break
        case "home": studio.goHome(); break
        case "play": editor.togglePreviewPlayback(); break
        case "playerFull": editor.togglePlayerFocus(); break
        case "full": host.visibility === Window.FullScreen ? host.showNormal() : host.showFullScreen(); break
        case "escape":
            if (editor.playerFocused) editor.togglePlayerFocus()
            else if (editor.showSource || editor.canDeleteBinSelection) {
                editor.clearSourcePreview()
                editor.clearBinSelection()
            }
            else if (host.visibility === Window.FullScreen) host.showNormal()
            else { t.selectOne(""); t.blade = false }
            break
        case "selectAll": t.selectAllClips(); break
        case "material": editor.showToolPane("media",true); studio.panel = "素材"; break
        case "speed": editor.showToolPane("inspector",true); editor.inspectorTab = "变速"; break
        case "copy": case "cut": case "copyAttrs": studio.copyTimeline(key === "cut", key === "copyAttrs", t.magnetic); break
        case "paste": case "pasteAttrs": studio.pasteTimeline(key === "pasteAttrs"); break
        case "delete":
            if (t.selectedCut || t.selectedIds.length > 0) t.remove()
            else editor.deleteBinSelection()
            break
        case "split": t.split(); break
        case "all": studio.perform("splitAll", {atMs: at}); break
        case "leftTrim": case "rightTrim":
            if (at > clip.startMs && at < clip.startMs + clip.durationMs)
                studio.perform(key === "leftTrim" ? "trimLeft" : "trimRight", {clipId: clip.id, atMs: at, ripple: t.magnetic})
            break
        case "enable": t.toggleSelectedTrack(); break
        case "select": case "blade": t.blade = key === "blade"; break
        case "magnetic": t.magnetic = !t.magnetic; break
        case "snap": t.snapping = !t.snapping; break
        case "zoomIn": case "zoomOut": t.stepZoom(key === "zoomIn" ? 1.5 : 1/1.5); break
        case "fit": t.stepZoom(0); break
        case "mark": studio.perform("addMarker", {atMs: at}); break
        case "prevMark": case "nextMark": t.jump(key === "nextMark" ? 1 : -1, true); break
        case "prevCut": case "nextCut": t.jump(key === "nextCut" ? 1 : -1, false); break
        case "prevFrame": case "nextFrame": t.seekFrame(key === "nextFrame" ? 1 : -1); break
        case "start": media.seek(0); break
        case "end": {
            const fps = studio.project.fps || 30
            media.seek(Math.max(0, Math.round((Math.ceil(media.durationMs * fps / 1000) - 1) * 1000 / fps)))
            break
        }
        case "in": studio.perform("setWorkRange", {inMs: at}); break
        case "out": studio.perform("setWorkRange", {outMs: at}); break
        case "clipRange": studio.perform("setWorkRange", {inMs: clip.startMs, outMs: clip.startMs + clip.durationMs}); break
        case "clearRange": studio.perform("setWorkRange", {clear: true}); break
        case "louder": case "softer": {
            const db = clip.volumeDb === undefined ? Math.max(-60,20 * Math.log10(Math.max(0.001,clip.volume ?? 1))) : clip.volumeDb
            studio.perform("volume", {clipId: clip.id, volumeDb: Math.max(-60,Math.min(12, Math.round((db + (key === "louder" ? .1 : -.1))*10)/10))})
            break
        }
        }
    }
    function open() { sheet.open() }
    Instantiator {
        model: root.bindings
        delegate: Shortcut {
            required property var modelData
            sequences: modelData[2]
            objectName: "editorShortcut-" + modelData[3]
            context: Qt.WindowShortcut
            autoRepeat: ["prevFrame","nextFrame"].includes(modelData[3])
            enabled: root.enabledFor(modelData[3])
            onActivated: if (studio.normalRoleUiEnabled !== true || root.enabledFor(modelData[3])) root.run(modelData[3])
        }
    }
    AntDialog {
        id: sheet
        objectName: "shortcutSheet"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(590, root.host.width - 60)
        height: Math.min(560, root.host.height - 72)
        modal: true
        title: "快捷键"
        standardButtons: Dialog.Close
        property int group: 0
        ColumnLayout {
            anchors.fill: parent
            RowLayout {
                Repeater {
                    model: root.groups
                    ActionButton {
                        required property int index
                        required property string modelData
                        text: modelData
                        active: sheet.group === index
                        onClicked: sheet.group = index
                    }
                }
                Item { Layout.fillWidth: true }
            }
            LabelText {
                visible: sheet.group === 0
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "从轨道空白处拖动可框选片段。" + (Qt.platform.os === "osx" ? "⌘" : "Ctrl") +
                    " 点击增减片段，按住拖动追加框选。Shift 点击扩选，Shift 拖时间尺或 Alt 拖轨道可选导出范围。"
                color: Theme.secondary
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.bindings.filter(b => b[0] === root.groups[sheet.group])
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width - 14
                    height: 33
                    LabelText { text: modelData[1]; Layout.fillWidth: true }
                    LabelText {
                        text: {
                            let sequence = modelData[2][0]
                            if (Qt.platform.os === "osx")
                                sequence = sequence.replace("Ctrl+", "⌘ ").replace("Alt+", "⌥ ")
                                    .replace("Shift+", "⇧ ").replace("Backspace", "⌫")
                            return sequence.replace("Right", "→").replace("Left", "←").replace("Up", "↑")
                                .replace("Down", "↓").replace("Space", "空格")
                        }
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }
}
