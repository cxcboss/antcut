import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import Ant.Media 1.0

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    readonly property bool colorDialogOpen: colors.visible
    required property var sticker
    property var stickers: sticker.id ? [sticker] : []
    readonly property string selectionKey: JSON.stringify(stickers.map(c => c.id))
    readonly property bool allGenerated: every(c => c.stickerId === "generated")
    readonly property bool allText: every(c => c.stickerId === "generated" || templateFor(c).editableText)
    readonly property bool allPanels: every(c => c.stickerId === "generated"
        ? !["arrow", "highlight"].includes(c.graphic?.kind) : templateFor(c).editableText)
    readonly property bool allTemplateText: every(c => templateFor(c).editableText)
    readonly property bool allCharts: graphicKinds(["bar", "line", "donut"])
    readonly property int pointCount: allCharts ? Math.min(...stickers.map(c => c.graphic.data.length)) : 0
    spacing: 9

    function templateFor(clip) {
        return StickerCatalog.templates.find(art => art.id === clip.stickerId) || ({})
    }
    function every(predicate) {
        return stickers.length > 0 && stickers.every(predicate)
    }
    function mixed(read) {
        return stickers.length > 1 && stickers.some(c => read(c) !== read(stickers[0]))
    }
    function graphicKinds(kinds) {
        return every(c => kinds.includes(c.graphic?.kind))
    }
    function valueOf(clip, key) {
        if (clip[key] !== undefined) return clip[key]
        const generated = clip.stickerId === "generated"
        switch (key) {
        case "stickerX": case "stickerY": return .5
        case "stickerScale": case "stickerOpacity": case "stickerTextOpacity": return 1
        case "stickerExitMode": return clip.stickerExit ? 1 : (templateFor(clip).autoExit && !clip.stickerMotion ? 1 : 0)
        case "stickerMotion": return 0
        case "stickerMotionMs": return 600
        case "stickerWidth": return 72
        case "stickerHeight": return 44
        case "stickerPadding": return 12
        case "stickerFontSize": return 21
        case "stickerRadius": return ["bubble","bounce-bubble","mint-callout","lilac-say"].includes(clip.stickerId) ? 21 : 9
        case "stickerRotation": return 0
        case "durationMs": return 2200
        case "stickerColor": return generated ? "#65d9c1" : (templateFor(clip).color || "#ffffff")
        case "stickerText": return templateFor(clip).text || ""
        case "stickerTextColor": return generated ? "#f6fafc" : "#18262d"
        case "stickerBackgroundColor": return generated ? "#0e1924" : valueOf(clip, "stickerColor")
        case "stickerBackgroundOpacity": return generated ? 237 / 255 : 1
        }
    }
    function applyToEach(fieldsFor) {
        if (!stickers.length || studio.editBlocked) return
        const edits = stickers.map(c => Object.assign({clipId: c.id}, fieldsFor(c)))
        if (edits.length === 1) studio.perform("setSticker", edits[0])
        else studio.perform("batchClipProperties", {command: "setSticker", edits: edits})
    }
    function change(key, value) {
        const fields = {}
        fields[key] = value
        applyToEach(c => fields)
    }
    function editGraphic(key, value) {
        const patch = {}
        patch[key] = value
        change("graphicPatch", patch)
    }
    function editPoint(index, key, value) {
        const point = {index: index}
        point[key] = value
        change("graphicPoint", point)
    }

    LabelText {
        text: root.stickers.length > 1 ? "已选 " + root.stickers.length + " 个贴纸"
             : root.allGenerated ? "生成图形" : root.templateFor(root.sticker).name || ""
        font.weight: Font.DemiBold
    }

    component TextProperty: ColumnLayout {
        id: row
        required property string caption
        required property string fieldName
        required property var readValue
        required property int limit
        property bool numeric: false
        property bool allowEmpty: true
        signal acceptedValue(var value)
        readonly property bool different: root.mixed(readValue)
        readonly property string display: different || !root.stickers.length ? ""
                                          : String(readValue(root.stickers[0]) ?? "")
        Layout.fillWidth: true
        spacing: 3
        LabelText { text: row.caption }
        AntField {
            id: input
            objectName: row.fieldName
            Layout.fillWidth: true
            Accessible.name: row.caption
            placeholderText: row.different ? "多个值" : row.caption
            maximumLength: row.limit
            text: row.display
            property string editSelection: ""
            onActiveFocusChanged: { if (activeFocus) editSelection = root.selectionKey }
            onEditingFinished: {
                const val = text.trim()
                if (editSelection === root.selectionKey && val !== row.display
                        && (row.allowEmpty || val.length) && (!row.numeric || (val.length && Number.isFinite(Number(val)))))
                    row.acceptedValue(row.numeric ? Number(val) : val)
                text = Qt.binding(() => row.display)
            }
        }
    }
    TextProperty {
        visible: root.allTemplateText
        caption: "贴纸文字"; fieldName: "stickerText"; limit: 32
        readValue: c => root.valueOf(c, "stickerText")
        onAcceptedValue: value => root.change("stickerText", value)
    }
    TextProperty {
        visible: root.allGenerated
        caption: "图形标题"; fieldName: "graphicTitle"; limit: 42
        allowEmpty: root.graphicKinds(["arrow", "highlight"])
        readValue: c => c.graphic?.title
        onAcceptedValue: value => root.editGraphic("title", value)
    }
    TextProperty {
        visible: root.allText && !root.allGenerated && !root.allTemplateText
        caption: "贴纸文字"; fieldName: "sharedStickerText"; limit: 32
        allowEmpty: root.every(c => !c.graphic || ["arrow", "highlight"].includes(c.graphic.kind))
        readValue: c => c.graphic ? c.graphic.title : root.valueOf(c, "stickerText")
        onAcceptedValue: value => root.applyToEach(c => c.graphic ? {graphicPatch: {title: value}} : {stickerText: value})
    }
    TextProperty {
        visible: root.graphicKinds(["label", "badge", "stat"])
        caption: "说明文字"; fieldName: "graphicDetail"; limit: 32
        readValue: c => c.graphic?.detail
        onAcceptedValue: value => root.editGraphic("detail", value)
    }
    TextProperty {
        visible: root.graphicKinds(["stat", "progress"])
        caption: root.graphicKinds(["progress"]) ? "进度（0–100）" : "数值"
        fieldName: "graphicValue"; limit: 24; numeric: true; allowEmpty: false
        readValue: c => c.graphic?.value
        onAcceptedValue: value => root.editGraphic("value", value)
    }
    TextProperty {
        visible: root.graphicKinds(["stat", "bar", "line", "donut"])
        caption: "单位"; fieldName: "graphicUnit"; limit: 12
        readValue: c => c.graphic?.unit
        onAcceptedValue: value => root.editGraphic("unit", value)
    }
    Repeater {
        model: root.pointCount
        RowLayout {
            id: pointRow
            required property int index
            Layout.fillWidth: true
            TextProperty {
                caption: "标签 " + (pointRow.index + 1); fieldName: "graphicLabel-" + pointRow.index; limit: 14
                allowEmpty: false
                readValue: c => c.graphic?.data?.[pointRow.index]?.label
                onAcceptedValue: value => root.editPoint(pointRow.index, "label", value)
            }
            TextProperty {
                caption: "数值 " + (pointRow.index + 1); fieldName: "graphicValue-" + pointRow.index; limit: 24
                numeric: true; allowEmpty: false
                readValue: c => c.graphic?.data?.[pointRow.index]?.value
                onAcceptedValue: value => root.editPoint(pointRow.index, "value", value)
            }
        }
    }

    component ColorProperty: RowLayout {
        id: colorRow
        required property string field
        required property string caption
        readonly property bool different: root.mixed(c => root.valueOf(c, field))
        Layout.fillWidth: true
        LabelText { text: colorRow.caption; Layout.fillWidth: true }
        ActionButton {
            objectName: colorRow.field
            text: colorRow.different ? "多个值" : "选色"
            Accessible.name: "设置" + colorRow.caption
            onClicked: {
                colors.field = colorRow.field
                colors.title = colorRow.caption
                colors.ownerSelection = root.selectionKey
                colors.selectedColor = root.valueOf(root.stickers[0], colorRow.field)
                colors.open()
            }
        }
        Rectangle {
            width: 20; height: 20; radius: 5
            color: colorRow.different || !root.stickers.length ? "transparent" : root.valueOf(root.stickers[0], colorRow.field)
            border.color: Theme.strongLine
        }
    }
    NormalRolePopupFence { target: colors; nativeDialog: true; popupScope: root.normalRolePopupOwner }
    ColorDialog {
        id: colors
        objectName: "stickerColorDialog"
        property string field: ""
        property string ownerSelection: ""
        onAccepted: {
            const color = selectedColor.toString()
            if (ownerSelection === root.selectionKey && !root.every(c => root.valueOf(c, field) === color))
                root.change(field, color)
        }
    }
    ColorProperty {
        visible: root.every(c => !root.templateFor(c).editableText)
        caption: root.allGenerated ? "强调色" : "贴纸颜色"; field: "stickerColor"
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText { text: "入场动效"; Layout.fillWidth: true }
        AntComboBox {
            objectName: "stickerMotionChoice"
            normalRolePopupOwner: root.normalRolePopupOwner
            Accessible.name: "入场动效"
            model: ["模板默认", "静止", "弹性放大", "回弹", "向上滑入", "横向揭示", "数据增长"]
            currentIndex: root.mixed(c => root.valueOf(c,"stickerMotion")) ? -1 : root.valueOf(root.sticker,"stickerMotion")
            onActivated: index => root.change("stickerMotion", index)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText { text: "退场动效"; Layout.fillWidth: true }
        AntComboBox {
            objectName: "stickerExitChoice"
            normalRolePopupOwner: root.normalRolePopupOwner
            Accessible.name: "退场动效"
            model: ["无", "淡出", "收拢", "向上滑出"]
            currentIndex: root.mixed(c => root.valueOf(c,"stickerExitMode")) ? -1 : root.valueOf(root.sticker,"stickerExitMode")
            onActivated: index => root.change("stickerExitMode", index)
        }
    }
    ColorProperty { visible: root.allText; caption: "文字颜色"; field: "stickerTextColor" }
    ColorProperty { visible: root.allPanels; caption: "背景颜色"; field: "stickerBackgroundColor" }

    Repeater {
        model: [
            {key: "stickerTextOpacity", label: "文字不透明度", min: 0, max: 100, unit: "%", factor: 100},
            {key: "stickerBackgroundOpacity", label: "背景不透明度", min: 0, max: 100, unit: "%", factor: 100},
            {key: "stickerMotionMs", label: "入场时长", min: 100, max: 3000, unit: "ms", factor: 1},
            {key: "stickerWidth", label: "最小宽度", min: 54, max: 320, unit: "", factor: 1, lettering: true},
            {key: "stickerHeight", label: "最小高度", min: 28, max: 140, unit: "", factor: 1, lettering: true},
            {key: "stickerPadding", label: "内边距", min: 4, max: 24, unit: "", factor: 1, lettering: true},
            {key: "stickerFontSize", label: "字号", min: 10, max: 48, unit: "", factor: 1, lettering: true},
            {key: "stickerRadius", label: "圆角", min: 0, max: 32, unit: "", factor: 1, lettering: true},
            {key: "stickerOpacity", label: "整体不透明度", min: 0, max: 100, unit: "%", factor: 100},
            {key: "stickerX", label: "水平位置", min: 0, max: 100, unit: "%", factor: 100},
            {key: "stickerY", label: "垂直位置", min: 0, max: 100, unit: "%", factor: 100},
            {key: "stickerScale", label: "缩放", min: 10, max: 400, unit: "%", factor: 100},
            {key: "stickerRotation", label: "旋转", min: -180, max: 180, unit: "°", factor: 1},
            {key: "durationMs", label: "时长", min: .001, max: 2147483.647, unit: "s", factor: .001}
        ]
        RowLayout {
            id: numberRow
            required property var modelData
            visible: modelData.key === "stickerMotionMs" ? root.every(c => c.stickerMotion >= 2) : modelData.lettering ? root.allTemplateText : modelData.key === "stickerTextOpacity" ? root.allText
                   : modelData.key === "stickerBackgroundOpacity" ? root.allPanels : true
            Layout.fillWidth: true
            LabelText { text: numberRow.modelData.label; Layout.fillWidth: true }
            InspectorNumber {
                objectName: "sticker-" + numberRow.modelData.key
                Layout.preferredWidth: implicitWidth
                label: "贴纸" + numberRow.modelData.label
                minimum: numberRow.modelData.min
                maximum: numberRow.modelData.max
                suffix: numberRow.modelData.unit
                decimals: numberRow.modelData.key === "durationMs" ? 3 : 0
                increment: numberRow.modelData.key === "durationMs" ? .1 : 1
                amount: root.valueOf(root.sticker, numberRow.modelData.key) * numberRow.modelData.factor
                mixed: root.mixed(c => root.valueOf(c, numberRow.modelData.key))
                onEdited: value => root.change(numberRow.modelData.key, numberRow.modelData.key === "durationMs"
                    ? Math.round(value / numberRow.modelData.factor) : value / numberRow.modelData.factor)
            }
        }
    }
}
