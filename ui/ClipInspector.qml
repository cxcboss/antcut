import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Panel {
    id: root
    property var normalRolePopupOwner: null
    required property var host
    required property var clip
    property var selectedCut: null
    property string tab: ""
    property string recentKind: ""
    property string audioPage: "基础"
    readonly property string clipId: clip.id || ""
    readonly property var asset: host.assetFor(clip.assetId)
    readonly property var items: {
        const ids = studio.selectedClipIds
        if (!clipId) return []
        if (ids.length < 2 || !ids.includes(clipId)) return [clip]
        const chosen = new Set(ids)
        return (studio.project.clips || []).filter(c => chosen.has(c.id))
    }
    readonly property bool multiple: items.length > 1
    // The dB control bottoms out at -60 dB, which is not linear zero.
    readonly property bool originalAudioMuted: !!clipId && !multiple && !selectedCut &&
        clip.track === "video" && !clip.disabled && !clip.audioDetached &&
        asset.kind === "video" && asset.hasAudio === true && !asset.motion && !asset.missing && clip.volume === 0
    readonly property var selectionInfo: {
        const main = describe(clip, asset)
        if (!multiple) return main
        const info = items.map(c => describe(c, host.assetFor(c.assetId)))
        const videoCount = items.filter(c => c.track === "video").length
        const pages = main.pages.filter(page => {
            if (page === "朗读") return false
            if (page === "转场" && videoCount > 0 && videoCount < items.length) return false
            return info.every(entry => entry.pages.includes(page))
        })
        return {kind: info.every(entry => entry.kind === main.kind) ? main.kind : "mixed", pages: pages.concat(["片段"])}
    }
    function differs(read) {
        if (!multiple) return false
        const first = read(items[0])
        return items.some(c => read(c) !== first)
    }
    function mixedField(key, fallback) {
        return differs(c => c[key] ?? fallback)
    }
    readonly property string kind: selectionInfo.kind
    readonly property var tabs: selectionInfo.pages
    readonly property bool picture: ["video", "silentVideo", "image"].includes(kind)
    readonly property bool still: kind === "image"
    readonly property string activeTab: tabs.includes(tab) ? tab : (tabs[0] || "")
    readonly property alias audioPresets: effectPicker
    readonly property bool nativeColorDialogOpen: captionEditor.colorDialogOpen || stickerEditor.colorDialogOpen
    function showPropertyPage(command, key) {
        const page = ({setTransform:"画面", setAdjustments:"调节", setLook:"调节", setFade:"转场", subtitle:"文本",
                       volume:"音频", setAudioFade:"音频", setAudioEffects:"音频", setSpeed:"变速"})[command]
        if (!tabs.includes(page)) return
        tab = page
        if (page === "文本" && ["fontFamily", "italic", "underline", "horizontalAlign", "letterSpacing", "lineSpacing"].includes(key))
            captionEditor.layoutOpen = true
        if (page === "音频") audioPage = key === "audioEffects" ? "声音效果" : key === "audioTimbre" ? "换音色" : "基础"
    }
    function visibleControl(name, parentItem = bodyScroll) {
        if (!parentItem || !parentItem.visible) return null
        if (parentItem.objectName === name) return parentItem
        for (const item of parentItem.children) {
            const found = visibleControl(name, item)
            if (found) return found
        }
        return null
    }
    readonly property var pairedClip: {
        if (multiple || !clip.pairId || !["voice", "subtitle"].includes(kind)) return ({})
        const other = kind === "voice" ? "subtitle" : "voice"
        return (studio.project.clips || []).find(c => c.track === other && c.pairId === clip.pairId) || ({})
    }
    function describe(item, source) {
        if (item.track === "video") {
            if (source.motion) return {kind:"silentVideo", pages:["动效", "画面", "变速", "调节", "转场"]}
            if (source.kind === "image") return {kind:"image", pages:["画面", "调节", "转场"]}
            const hasAudio = source.hasAudio ?? source.audio
            const silent = item.audioDetached || hasAudio === false || (hasAudio === undefined && source.waveform?.length === 0)
            if (silent) return {kind:"silentVideo", pages:["画面", "变速", "调节", "转场"]}
            return {kind:"video", pages:["画面", "音频", "变速", "调节", "转场"]}
        }
        if (item.track === "audio" || item.track === "voice") return {kind:item.track, pages:["音频", "变速", "转场"]}
        if (item.track === "subtitle") return {kind:"subtitle", pages:["文本", "朗读"]}
        if (item.track === "sticker") return {kind:"sticker", pages:["贴纸"]}
        return {kind:"empty", pages:[]}
    }
    function selectPairedClip() {
        if (!pairedClip.id) return
        const other = pairedClip
        studio.selectedClipId = other.id
        media.seek(other.startMs)
    }
    property bool proportional: true
    property real inputSpanMs: clip.sourceDurationMs ?? Math.round((clip.durationMs || 0) * (clip.speed || 1))
    readonly property real fadeInMs: clip.audioFadeInMs ?? clip.fadeInMs ?? 0
    readonly property real fadeOutMs: clip.audioFadeOutMs ?? clip.fadeOutMs ?? 0
    readonly property var adjustmentGroups: [
        {name: "颜色", controls: [["色温","temperature"],["色调","tint"],["饱和度","saturation"]]},
        {name: "明度", controls: [["亮度","brightness"],["对比度","contrast"],["高光","highlights"],["阴影","shadows"],["白色","whites"],["黑色","blacks"]]},
        {name: "效果", controls: [["锐化","sharpness"],["暗角","vignette"]]}
    ]
    property bool canDetachAudio: false
    property bool canSeparateStems: false
    signal separateStems(string keep)
    signal editCanvas()
    signal trimClip()
    signal readingRequested(string clipId, var source)
    onSelectionInfoChanged: {
        if (recentKind !== selectionInfo.kind || !selectionInfo.pages.includes(tab))
            tab = selectionInfo.pages[0] || ""
        recentKind = selectionInfo.kind
    }
    onClipIdChanged: {
        proportional = Math.abs((clip.scaleX ?? 1) - (clip.scaleY ?? 1)) < .0001
        audioPage = "基础"
    }
    onTabChanged: {
        if (!selectionInfo.pages.includes(tab) && tab !== (selectionInfo.pages[0] || ""))
            tab = selectionInfo.pages[0] || ""
        if (bodyScroll && bodyScroll.contentItem) bodyScroll.contentItem.contentY = 0
    }
    function adjustment(key, item = clip) {
        if (item[key] !== undefined)
            return item[key]
        const legacy = item.look || {}
        if (key === "brightness")
            return Math.round((legacy.brightness ?? 0) * 100 / .3)
        if (key === "contrast")
            return Math.round(((legacy.contrast ?? 1) - 1) * 100 / .8)
        if (key === "saturation")
            return Math.round(((legacy.saturation ?? 1) - 1) * 100)
        return 0
    }
    function focusCaption() {
        if (activeTab === "文本") captionEditor.focusText()
    }
    function applyToEach(command, fieldsFor) {
        if (!clipId || studio.editBlocked) return
        if (!multiple) {
            studio.perform(command, Object.assign({clipId: clipId}, fieldsFor(clip)))
            return
        }
        studio.perform("batchClipProperties", {
            command: command, edits: items.map(c => Object.assign({clipId: c.id}, fieldsFor(c)))
        })
    }
    function apply(command, changes) {
        applyToEach(command, c => changes)
    }
    function sourceSpan(c) {
        return c.sourceDurationMs ?? Math.round((c.durationMs || 0) * (c.speed || 1))
    }
    function audioFade(c, incoming) {
        return incoming ? c.audioFadeInMs ?? c.fadeInMs ?? 0 : c.audioFadeOutMs ?? c.fadeOutMs ?? 0
    }
    function commonLimit(read, highest) {
        if (!items.length) return 0
        return items.reduce((value, c) => highest ? Math.max(value, read(c)) : Math.min(value, read(c)), read(items[0]))
    }
    readonly property bool mixedVisual: kind === "mixed" && items.some(c => c.track !== clip.track) && items.every(c => ["video", "subtitle", "sticker"].includes(c.track))
    readonly property bool videoAndSticker: mixedVisual && items.some(c => c.track === "sticker")
        && items.some(c => c.track === "video") && items.every(c => c.track !== "subtitle")
    function visualField(c, key) {
        const sticker = c.track === "sticker"
        if (key === "scale") return sticker ? "stickerScale" : "scaleX"
        if (key === "rotation") return sticker ? "stickerRotation" : "rotation"
        if (key === "opacity") return sticker ? "stickerOpacity" : "opacity"
        return (sticker ? "sticker" : c.track === "subtitle" ? "caption" : "position") + key
    }
    function dimension(axis) {
        return Math.max(1, (axis === "X" ? studio.project.width : studio.project.height) || 1)
    }
    function visualValue(c, key) {
        const value = c[visualField(c, key)]
        if (key === "rotation") return value ?? 0
        if (key === "scale" || key === "opacity") return (value ?? 1) * 100
        if (c.track === "video") return (0.5 + (value ?? 0) / dimension(key)) * 100
        if (c.track === "subtitle" && key === "Y")
            return (value ?? (c.verticalAlign === "top" ? .12 : c.verticalAlign === "center" ? .5 : .88)) * 100
        return (value ?? .5) * 100
    }
    function changeVisual(key, value) {
        applyToEach("visualProperty", c => {
            let fields = {}
            const field = visualField(c, key)
            if (key === "rotation") fields[field] = value
            else if (key === "X" || key === "Y")
                fields[field] = c.track === "video" ? Math.round((value / 100 - .5) * dimension(key)) : value / 100
            else fields[field] = value / 100
            if (key === "scale" && c.track === "video")
                fields.scaleY = value / 100 * (c.scaleY ?? 1) / (c.scaleX ?? 1)
            return fields
        })
    }
    function change(command, key, value) {
        let fields = {}
        fields[key] = value
        apply(command, fields)
    }
    function scaleHorizontal(percent) {
        const next = percent / 100
        if (!proportional) {
            change("setTransform", "scaleX", next)
            return
        }
        applyToEach("setTransform", c => {
            const ratio = (c.scaleY ?? 1) / (c.scaleX ?? 1)
            const x = Math.max(.01, Math.min(10, Math.max(.01 / ratio, Math.min(10 / ratio, next))))
            return {scaleX: x, scaleY: x * ratio}
        })
    }
    function alignPicture(axis, direction) {
        const w = studio.project.width, h = studio.project.height
        applyToEach("setTransform", c => {
            const source = host.assetFor(c.assetId)
            const imageWidth = source.width || w, imageHeight = source.height || h
            const fit = Math.min(w / imageWidth, h / imageHeight)
            const scaledW = imageWidth * fit * (c.scaleX ?? 1), scaledH = imageHeight * fit * (c.scaleY ?? 1)
            const angle = (c.rotation || 0) * Math.PI / 180
            const cos = Math.abs(Math.cos(angle)), sin = Math.abs(Math.sin(angle))
            const extent = axis === "X" ? cos * scaledW + sin * scaledH : sin * scaledW + cos * scaledH
            const offset = direction * ((axis === "X" ? w : h) - extent) / 2
            let changes = {}
            changes["position" + axis] = Math.max(-32768, Math.min(32768, Math.round(offset)))
            return changes
        })
    }
    function resetGrade() {
        let fields = {}
        for (const group of adjustmentGroups)
            for (const item of group.controls)
                fields[item[1]] = 0
        apply("setAdjustments", fields)
    }
    component Line: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: Theme.line
    }
    component SectionHead: RowLayout {
        required property string title
        property bool canReset: false
        signal resetRequested()
        Layout.fillWidth: true
        LabelText {
            text: parent.title
            font.pixelSize: 12
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        ActionButton {
            visible: parent.canReset
            text: "重置"
            plain: true
            implicitHeight: Theme.controlSm
            hint: "重置" + parent.title
            onClicked: parent.resetRequested()
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 2
            LabelText {
                visible: !root.clipId
                text: root.selectedCut ? "转场设置 · " + root.host.formatTimecode(root.selectedCut.atMs) : "草稿参数"
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            Repeater {
                model: root.tabs
                ActionButton {
                    required property string modelData
                    objectName: "inspectorTab-" + modelData
                    text: modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: Theme.controlSm
                    Layout.minimumWidth: Theme.controlSm
                    implicitHeight: Theme.controlSm
                    plain: true
                    active: root.activeTab === modelData
                    onClicked: {
                        if (root.activeTab === "文本") captionEditor.commitText()
                        root.tab = modelData
                    }
                }
            }
            ActionButton {
                objectName: "clipActions"
                visible: !!root.clipId && !root.selectedCut
                text: "⋯"
                plain: true
                implicitWidth: Theme.controlSm
                implicitHeight: Theme.controlSm
                hint: "片段操作"
                onClicked: options.popup()
                AntMenu {
                    id: options
                    normalRolePopupOwner: root.normalRolePopupOwner
                    AntMenuItem { visible: !root.multiple && root.picture; height: visible ? implicitHeight : 0; text: "片段前移"; onTriggered: root.apply("move", {direction: "left"}) }
                    AntMenuItem { visible: !root.multiple && root.picture; height: visible ? implicitHeight : 0; text: "片段后移"; onTriggered: root.apply("move", {direction: "right"}) }
                    AntMenuItem { visible: !root.multiple && !!root.clipId; height: visible ? implicitHeight : 0; text: "移动到播放头"; onTriggered: root.apply("move", {startMs: media.positionMs}) }
                    AntMenuItem { visible: !root.multiple && !!root.clipId && root.clip.track !== "subtitle"; height: visible ? implicitHeight : 0; text: "修剪片段…"; onTriggered: root.trimClip() }
                    AntMenuItem { text: "编辑历史"; onTriggered: root.host.showManager("编辑历史") }
                }
            }
        }
        Line {}
        RowLayout {
            visible: !!root.clipId
            Layout.fillWidth: true
            LabelText {
                objectName: root.activeTab === "音频" ? "audioSourceType" : ""
                text: root.multiple ? "已选 " + root.items.length + " 个片段" : root.activeTab === "音频" ? (root.kind === "voice" ? "配音" : root.kind === "video" ? "视频原声" : "音频片段")
                    : root.activeTab === "变速" ? "常规变速" : root.activeTab === "动效" ? "内容" : "基础"
                font.pixelSize: 12
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            LabelText {
                objectName: "selectedAssetName"
                visible: !root.multiple && root.kind !== "subtitle" && root.kind !== "sticker"
                text: root.asset.name || ""
                Layout.fillWidth: true
                Layout.preferredWidth: 20
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignRight
                color: Theme.secondary
                font.pixelSize: 10
            }
            ActionButton {
                objectName: "voiceToCaption"
                visible: root.activeTab === "音频" && root.kind === "voice" && !!root.pairedClip.id
                text: "定位字幕"
                plain: true
                implicitHeight: Theme.controlSm
                onClicked: root.selectPairedClip()
            }
            ActionButton {
                visible: !root.multiple && root.activeTab === "调节"
                text: "匹配全片色调"
                enabled: !studio.editBlocked
                plain: true
                implicitHeight: Theme.controlSm
                onClicked: studio.technicalEdit("unifyPicture")
            }
            ActionButton {
                visible: root.activeTab === "调节"
                text: "重置调节"
                plain: true
                implicitHeight: Theme.controlSm
                onClicked: root.resetGrade()
            }
        }
        ScrollView {
            id: bodyScroll
            objectName: "inspectorScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: bodyScroll.availableWidth
                spacing: 7
                ColumnLayout {
                    visible: root.activeTab === "片段"
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.fillWidth: true
                        LabelText { text: "启用片段"; Layout.fillWidth: true }
                        ActionButton {
                            objectName: "bulkEnabled"
                            readonly property bool mixed: root.mixedField("disabled", false)
                            text: mixed ? "多种状态" : active ? "已启用" : "已停用"
                            active: !mixed && !root.clip.disabled
                            onClicked: root.change("setClipEnabled", "enabled", !active)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        LabelText { text: "时长"; Layout.fillWidth: true }
                        InspectorNumber {
                            objectName: "bulkDuration"
                            label: "片段时长"
                            minimum: .001; maximum: 86400; decimals: 3; increment: .01; suffix: "s"
                            amount: (root.clip.durationMs || 0) / 1000
                            mixed: root.mixedField("durationMs", 0)
                            onEdited: n => root.change("clipDuration", "durationMs", Math.round(n * 1000))
                        }
                    }
                    Repeater {
                        model: root.mixedVisual ? [
                            {key:"X", label:"横向位置", min:0, max:100, unit:"%"},
                            {key:"Y", label:"纵向位置", min:0, max:100, unit:"%"}
                        ].concat(root.videoAndSticker ? [
                            {key:"scale", label:"等比缩放", unit:"%",
                             min: Math.max(10, root.commonLimit(c => c.track === "video" ? (c.scaleX ?? 1) / (c.scaleY ?? 1) : 10, true)),
                             max: Math.min(400, root.commonLimit(c => c.track === "video" ? 1000 * (c.scaleX ?? 1) / (c.scaleY ?? 1) : 400, false))},
                            {key:"rotation", label:"旋转", min:-180, max:180, unit:"°"},
                            {key:"opacity", label:"不透明度", min:0, max:100, unit:"%"}
                        ] : []) : []
                        InspectorSlider {
                            required property var modelData
                            objectName: "bulkVisual-" + modelData.key
                            Layout.fillWidth: true
                            label: modelData.label
                            amount: root.visualValue(root.clip, modelData.key)
                            mixed: root.items.some(c => Math.abs(root.visualValue(c, modelData.key) - amount) > .0001)
                            minimum: modelData.min; maximum: modelData.max
                            enabled: maximum >= minimum
                            decimals: 1; increment: .1; suffix: modelData.unit
                            onEdited: n => root.changeVisual(modelData.key, n)
                        }
                    }
                }
                ColumnLayout {
                    visible: !root.clipId && !root.selectedCut
                    Layout.fillWidth: true
                    spacing: 10
                    Repeater {
                        model: [["草稿名称", studio.project.name || ""],["分辨率", (studio.project.width || 0) + " × " + (studio.project.height || 0)],["帧率", (studio.project.fps || 0) + " fps"]]
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            LabelText { text: modelData[0]; color: Theme.secondary; font.pixelSize: 11; Layout.preferredWidth: 48 }
                            LabelText { text: modelData[1]; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.Wrap }
                        }
                    }
                    RowLayout {
                        ActionButton { text: "修改名称"; onClicked: root.host.prompt("修改草稿名称", studio.project.name, n => studio.perform("rename", {name:n})) }
                        ActionButton { text: "画布设置"; onClicked: root.editCanvas() }
                    }
                }
                ColumnLayout {
                    visible: root.activeTab === "画面"
                    Layout.fillWidth: true
                    spacing: 7
                    RowLayout {
                        visible: root.still
                        Layout.fillWidth: true
                        LabelText { text: "图片时长"; font.pixelSize: 11; Layout.fillWidth: true }
                        InspectorNumber {
                            objectName: "stillDuration"
                            mixed: root.mixedField("durationMs", 0)
                            label: "图片时长"; decimals: 2; increment: .01; suffix: "s"
                            minimum: .01; maximum: 86400
                            amount: (root.clip.durationMs || 0) / 1000
                            onEdited: n => root.change("trim", "durationMs", Math.round(n * 1000))
                        }
                    }
                    TailTrim {
                        Layout.fillWidth: true
                        durationMs: root.clip.durationMs || 0
                        visible: !root.multiple && !root.selectedCut && root.kind === "silentVideo" &&
                                 root.asset.hasAudio === false && !root.asset.motion && !root.clip.disabled &&
                                 !root.clip.videoLane && !root.clip.audioDetached && (root.clip.speed ?? 1) === 1
                    }
                    SectionHead {
                        title: "位置大小"
                        canReset: true
                        onResetRequested: {
                            root.proportional = true
                            root.apply("setTransform", {scaleX:1, scaleY:1, positionX:0, positionY:0, rotation:0, flipX:false})
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ActionButton { text: "适应画布"; enabled: !studio.editBlocked; onClicked: root.apply("framePicture", {mode: "fit"}) }
                        ActionButton { text: "填满画布"; enabled: !studio.editBlocked; onClicked: root.apply("framePicture", {mode: "fill"}) }
                    }
                    InspectorSlider {
                        objectName: "scaleX"
                        mixed: root.mixedField("scaleX", 1)
                        Layout.fillWidth: true
                        label: root.proportional ? "缩放" : "水平缩放"
                        amount: (root.clip.scaleX ?? 1) * 100
                        minimum: 1; maximum: 1000; pivot: 100; suffix: "%"
                        onEdited: n => root.scaleHorizontal(n)
                    }
                    InspectorSlider {
                        visible: !root.proportional
                        objectName: "scaleY"
                        mixed: root.mixedField("scaleY", 1)
                        Layout.fillWidth: true
                        label: "垂直缩放"
                        amount: (root.clip.scaleY ?? 1) * 100
                        minimum: 1; maximum: 1000; pivot: 100; suffix: "%"
                        onEdited: n => root.change("setTransform","scaleY",n / 100)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        LabelText { text: "等比缩放"; font.pixelSize: 11; Layout.fillWidth: true }
                        Switch {
                            id: scaleLock
                            objectName: "lockScale"
                            Accessible.name: "等比缩放"
                            checked: root.proportional
                            padding: 0
                            implicitWidth: 34
                            implicitHeight: Theme.controlSm
                            onToggled: root.proportional = checked
                            indicator: Rectangle {
                                width: 34; height: 18; radius: 9
                                anchors.centerIn: parent
                                color: Theme.buttonFill(scaleLock.checked ? Theme.primary : Theme.strongLine, scaleLock.down, scaleLock.hovered)
                                border.color: scaleLock.visualFocus ? Theme.focus : "transparent"
                                Rectangle {
                                    x: scaleLock.checked ? 18 : 2; y: 2
                                    width: 14; height: 14; radius: 7
                                    color: scaleLock.checked ? Theme.inverseText : Theme.surface
                                }
                            }
                        }
                    }
                    GridLayout {
                        id: positionFields
                        Layout.fillWidth: true
                        readonly property bool narrow: width < Theme.numericFieldMinimum * 2 + 32
                        readonly property bool compact: width < Theme.numericFieldMinimum * 2 + 76
                        columns: narrow ? 1 : compact ? 2 : 3
                        columnSpacing: 4
                        rowSpacing: 4
                        LabelText {
                            text: "位置"
                            font.pixelSize: 11
                            Layout.preferredWidth: 35
                            Layout.columnSpan: positionFields.compact ? positionFields.columns : 1
                        }
                        Repeater {
                            model: ["X","Y"]
                            RowLayout {
                                required property string modelData
                                Layout.fillWidth: true
                                spacing: 2
                                LabelText { text: modelData; color: Theme.secondary; font.pixelSize: 10 }
                                InspectorNumber {
                                    objectName: "position" + parent.modelData
                                    mixed: root.mixedField("position" + parent.modelData, 0)
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: Theme.numericFieldMinimum
                                    Layout.minimumWidth: Theme.numericFieldMinimum
                                    minimum: -32768; maximum: 32768
                                    label: "位置 " + parent.modelData
                                    amount: root.clip["position"+parent.modelData] || 0
                                    onEdited: n => root.change("setTransform","position"+parent.modelData,n)
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        LabelText { text: "旋转"; font.pixelSize: 11; Layout.preferredWidth: 42 }
                        InspectorNumber {
                            objectName: "rotation"
                            Layout.preferredWidth: Theme.numericFieldMinimum
                            mixed: root.mixedField("rotation", 0)
                            label: "旋转"; minimum:-360; maximum:360; decimals:2; suffix:"°"
                            amount: root.clip.rotation || 0
                            onEdited: n => root.change("setTransform","rotation",n)
                        }
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            objectName: "flipX"
                            readonly property bool mixed: root.mixedField("flipX", false)
                            text: mixed ? "水平镜像 · 混合" : "水平镜像"
                            active: !mixed && !!root.clip.flipX
                            implicitHeight: Theme.controlSm
                            onClicked: root.change("setTransform","flipX",!active)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Repeater {
                            model: [["左","X",-1,"左对齐"],["中","X",0,"水平居中"],["右","X",1,"右对齐"],["上","Y",-1,"顶对齐"],["中","Y",0,"垂直居中"],["下","Y",1,"底对齐"]]
                            ActionButton {
                                id: alignButton
                                required property var modelData
                                objectName: "align" + modelData[1] + modelData[2]
                                text: modelData[0]
                                hint: modelData[3]
                                Accessible.name: modelData[3]
                                Layout.preferredWidth: Theme.controlSm
                                Layout.minimumWidth: Theme.controlSm
                                Layout.fillWidth: true
                                implicitHeight: Theme.controlSm
                                contentItem: Item {
                                    Item {
                                        width: 14; height: 14
                                        anchors.centerIn: parent
                                        rotation: alignButton.modelData[1] === "Y" ? 90 : 0
                                        readonly property int direction: alignButton.modelData[2]
                                        Rectangle {
                                            x: parent.direction < 0 ? 0 : parent.direction > 0 ? 13 : 6
                                            y: 1; width: 1; height: 12
                                            color: Theme.secondary
                                        }
                                        Repeater {
                                            model: [8, 5]
                                            Rectangle {
                                                required property int index
                                                required property int modelData
                                                width: modelData; height: 2; y: 4 + index * 4
                                                x: parent.direction < 0 ? 2 : parent.direction > 0 ? 12 - width : (14 - width) / 2
                                                color: Theme.text
                                            }
                                        }
                                    }
                                }
                                onClicked: root.alignPicture(modelData[1],modelData[2])
                            }
                        }
                    }
                    Line {}
                    SectionHead { title: "混合"; canReset:true; onResetRequested: root.change("setTransform","opacity",1) }
                    InspectorSlider {
                        objectName:"opacity"
                        mixed: root.mixedField("opacity", 1)
                        Layout.fillWidth: true
                        label:"不透明度"; minimum:0; maximum:100; suffix:"%"; amount: (root.clip.opacity ?? 1) * 100
                        onEdited:n => root.change("setTransform","opacity",n / 100)
                    }
                }
                ColumnLayout {
                    visible: root.activeTab === "音频"
                    Layout.fillWidth: true
                    spacing: 9
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Repeater {
                            model: ["基础", "换音色", "声音效果"]
                            ActionButton {
                                required property string modelData
                                objectName: "audioPage-" + modelData
                                text: modelData
                                plain: true
                                active: root.audioPage === modelData
                                Layout.fillWidth: true
                                implicitHeight: Theme.controlSm
                                onClicked: root.audioPage = modelData
                            }
                        }
                    }
                    RowLayout {
                        visible: !root.multiple && root.audioPage === "基础" && (root.canDetachAudio || root.canSeparateStems)
                        Layout.fillWidth: true
                        ActionButton {
                            objectName: "inspectorDetachAudio"
                            text: "分离音频"
                            visible: root.canDetachAudio
                            enabled: !studio.busy
                            onClicked: root.apply("detachAudio", {})
                        }
                        ActionButton {
                            objectName: "inspectorSeparateStems"
                            text: "人声分离"
                            visible: root.canSeparateStems
                            enabled: !studio.busy && studio.stemTasks[root.clipId]?.status !== "running"
                            onClicked: stemMenu.popup()
                            AntMenu {
                                id: stemMenu
                                normalRolePopupOwner: root.normalRolePopupOwner
                                AntMenuItem { text: "仅保留人声"; onTriggered: root.separateStems("vocals") }
                                AntMenuItem { text: "仅保留背景声"; onTriggered: root.separateStems("backing") }
                                AntMenuItem { text: "分离为人声和背景声两轨"; onTriggered: root.separateStems("both") }
                            }
                        }
                    }
                    ClipSpeech {
                        objectName: "voiceSpeech"
                        visible: !root.multiple && root.audioPage === "换音色" && root.kind === "voice" && !!(root.clip.text || root.pairedClip.text)
                        Layout.fillWidth: true
                        clip: root.clip
                        onReadingRequested: (clipId, source) => root.readingRequested(clipId, source)
                    }
                    AudioFx {
                        id: effectPicker
                        visible: root.audioPage !== "基础"
                        Layout.fillWidth: true
                        clip: root.clip
                        items: root.items
                        onToggleEffect: (effect, add) => root.applyToEach("setAudioEffects", c => {
                            const effects = c.audioEffects || []
                            return {audioEffects: add ? (effects.includes(effect) ? effects : effects.concat([effect])) : effects.filter(e => e !== effect)}
                        })
                        timbrePage: root.audioPage === "换音色"
                        onApply: fields => root.apply("setAudioEffects", fields)
                    }
                    RowLayout {
                        visible: !root.multiple && root.audioPage === "基础"
                        Layout.fillWidth: true
                        ActionButton {
                            text: "平衡全片声音"
                            enabled: !studio.busy
                            onClicked: studio.technicalEdit("autoMixAudio")
                        }
                        LabelText {
                            visible: Math.abs(root.clip.mixDb || 0) > .05
                            text: "补偿 " + Number(root.clip.mixDb || 0).toFixed(1) + " dB"
                            font.pixelSize: 10
                            color: Theme.secondary
                        }
                    }
                    RowLayout {
                        // Preserve the existing edit-feedback anchor in either state.
                        objectName: root.originalAudioMuted ? "volumeDb" : "originalAudioMuteRow"
                        visible: root.audioPage === "基础" && root.originalAudioMuted
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 8
                        LabelText { text: "音量"; font.pixelSize: 11 }
                        LabelText {
                            objectName: "originalAudioMuteValue"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: "0（静音）"
                            color: Theme.secondary
                        }
                        ActionButton {
                            id: restoreOriginalAudio
                            objectName: "restoreOriginalAudio"
                            text: "设为 0 dB"
                            enabled: !studio.busy
                            onClicked: {
                                if (!root.visible || !root.originalAudioMuted || !root.host.editing ||
                                        root.host.editorObscured || studio.busy || studio.selectedClipId !== root.clipId ||
                                        root.activeTab !== "音频" || root.audioPage !== "基础") return
                                const project = studio.projectId, clipId = root.clipId
                                const hadFocus = activeFocus
                                root.change("volume", "volume", 1)
                                if (!hadFocus) return
                                const focusAtCommit = root.host.activeFocusItem
                                Qt.callLater(() => {
                                    if (studio.projectId !== project || root.clipId !== clipId ||
                                            root.clip.volume !== 1 || root.host.editorObscured ||
                                            root.host.activeFocusItem !== focusAtCommit) return
                                    const field = root.visibleControl("volumeDbNumber")
                                    if (field) field.forceActiveFocus(Qt.TabFocusReason)
                                })
                            }
                        }
                    }
                    InspectorSlider {
                        objectName: root.originalAudioMuted ? "originalAudioInactiveDb" : "volumeDb"
                        mixed: root.mixedField("volume", 1)
                        visible: root.audioPage === "基础" && !root.originalAudioMuted
                        Layout.fillWidth:true
                        label:"音量"; minimum:-60; maximum:12; increment:.1; decimals:1; suffix:"dB"
                        amount: Math.max(-60,20 * Math.log10(Math.max(.001,root.clip.volume ?? 1)))
                        onEdited:n => root.change("volume","volumeDb",n)
                    }
                    Repeater {
                        model: [["淡入时长","audioFadeInMs"],["淡出时长","audioFadeOutMs"]]
                        InspectorSlider {
                            required property var modelData
                            readonly property bool incoming: modelData[1] === "audioFadeInMs"
                            visible: root.audioPage === "基础"
                            objectName: modelData[1]
                            Layout.fillWidth: true
                            label: modelData[0]
                            mixed: root.differs(c => root.audioFade(c, incoming))
                            minimum: 0
                            maximum: Math.max(0, root.commonLimit(c => (c.durationMs - root.audioFade(c, !incoming)) / 1000, false))
                            increment: .01; decimals: 2; suffix: "s"
                            amount: (incoming ? root.fadeInMs : root.fadeOutMs) / 1000
                            onEdited: n => root.change("setAudioFade",modelData[1],Math.round(n * 1000))
                        }
                    }
                }
                Loader {
                    active: root.activeTab === "动效" && !!root.asset.motion
                    visible: active
                    Layout.fillWidth: true
                    sourceComponent: MotionInspector {
                        normalRolePopupOwner: root.normalRolePopupOwner
                        designs: studio.selectedClipIds.map(id => {
                            const clip = (studio.project.clips || []).find(item => item.id === id)
                            return root.host.assetFor(clip?.assetId).motion || ({})
                        })
                        clipIds: studio.selectedClipIds
                    }
                }
                ColumnLayout {
                    visible: root.activeTab === "变速"
                    Layout.fillWidth: true
                    spacing: 10
                    InspectorSlider {
                        objectName: "speed"
                        mixed: root.mixedField("speed", 1)
                        Layout.fillWidth: true
                        label:"倍数"; minimum:.1; maximum:10; increment:.01; decimals:2; suffix:"x"; pivot:1
                        amount:root.clip.speed ?? 1
                        onEdited:n => root.change("setSpeed","speed",n)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        LabelText { text:"时长"; font.pixelSize:11; Layout.preferredWidth:42 }
                        LabelText {
                            text:root.differs(c => root.sourceSpan(c)) ? "多种源时长 →" : (root.inputSpanMs / 1000).toFixed(2) + " s  →"
                            font.pixelSize:11; color:Theme.secondary; Layout.fillWidth:true
                        }
                        InspectorNumber {
                            objectName:"speedDuration"
                            label:"变速后时长"; decimals:2; suffix:"s"; increment:.01
                            minimum: Math.max(.01, root.commonLimit(c => root.sourceSpan(c) / 10000, true))
                            maximum: root.commonLimit(c => root.sourceSpan(c) / 100, false)
                            enabled: maximum >= minimum
                            mixed: root.mixedField("durationMs", 0)
                            amount:(root.clip.durationMs || 0) / 1000
                            onEdited:n => root.applyToEach("setSpeed", c => ({speed: Math.max(.1, Math.min(10, root.sourceSpan(c) / (n * 1000)))}))
                        }
                    }
                    ActionButton {
                        text:"重置变速"; plain:true; implicitHeight: Theme.controlSm
                        onClicked:root.change("setSpeed","speed",1)
                    }
                }
                CutInspector {
                    normalRolePopupOwner: root.normalRolePopupOwner
                    pinnedCut: root.selectedCut
                    visible: (!!pinnedCut || root.activeTab === "转场") && hasCuts
                    Layout.fillWidth: true
                }
                ClipEffects {
                    visible: root.activeTab === "调节" || root.activeTab === "转场"
                    Layout.fillWidth: true
                    selectedClip: root.clip
                    items: root.items
                    onApplyFields: (command, fields) => root.apply(command, fields)
                    transition: root.activeTab === "转场"
                }
                Repeater {
                    model: root.activeTab === "调节" ? root.adjustmentGroups : []
                    ColumnLayout {
                        id: group
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        SectionHead { title: group.modelData.name }
                        Repeater {
                            model: group.modelData.controls
                            InspectorSlider {
                                required property var modelData
                                objectName: "grade-" + modelData[1]
                                Layout.fillWidth: true
                                label: modelData[0]
                                minimum: group.modelData.name === "效果" ? 0 : -100
                                maximum: 100
                                amount: root.adjustment(modelData[1])
                                mixed: root.differs(c => root.adjustment(modelData[1], c))
                                onEdited: n => root.change("setAdjustments", modelData[1], n)
                            }
                        }
                        Line {}
                    }
                }
                ClipSpeech {
                    objectName: "captionSpeech"
                    visible: root.activeTab === "朗读"
                    Layout.fillWidth: true
                    clip: root.kind === "subtitle" ? root.clip : ({})
                    onReadingRequested: (clipId, source) => root.readingRequested(clipId, source)
                }
                CaptionInspector {
                    normalRolePopupOwner: root.normalRolePopupOwner
                    id: captionEditor
                    visible: root.activeTab === "文本"
                    Layout.fillWidth: true
                    caption: root.kind === "subtitle" ? root.clip : ({})
                    captions: root.kind === "subtitle" ? root.items : []
                    hasVoice: !!root.pairedClip.id
                    onGoToVoice: root.selectPairedClip()
                }
                StickerInspector {
                    id: stickerEditor
                    normalRolePopupOwner: root.normalRolePopupOwner
                    objectName: "stickerInspector"
                    visible: root.activeTab === "贴纸"
                    Layout.fillWidth: true
                    sticker: root.kind === "sticker" ? root.clip : ({})
                    stickers: root.kind === "sticker" ? root.items : []
                }
            }
        }
    }
}
