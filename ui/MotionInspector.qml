import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    required property var designs
    required property var clipIds
    property var changes: ({})
    readonly property string designKey: JSON.stringify([clipIds, designs])
    onDesignKeyChanged: changes = ({})
    readonly property bool canEditValue: designs.length > 0 && designs.every(d => d.kind === "metric")
    readonly property bool canEditUnit: designs.length > 0 && designs.every(d => ["metric","bars"].includes(d.kind))
    readonly property bool canEditPattern: designs.length > 0 && designs.every(d => d.mode === "insert")
    readonly property bool insertOnly: designs.length > 0 && designs.every(d => d.mode === "insert")
    readonly property int rowCount: designs.length ? Math.min(...designs.map(d => d.items?.length || 0)) : 0
    spacing: 6

    function value(key, fallback) {
        if (key in changes) return changes[key]
        const first = designs[0]?.[key] ?? fallback
        return designs.every(d => (d[key] ?? fallback) === first) ? first : undefined
    }
    function update(key, value) {
        changes = Object.assign({}, changes, {[key]:value})
    }
    function updateRow(index, key, value) {
        const patches = changes.itemChanges || {}
        const row = Object.assign({}, patches[index], {[key]:value})
        update("itemChanges", Object.assign({}, patches, {[index]:row}))
    }
    function rowValue(index, key) {
        const edit = changes.itemChanges?.[index]?.[key]
        if (edit !== undefined) return edit
        const first = designs[0]?.items?.[index]?.[key]
        return designs.every(d => d.items?.[index]?.[key] === first) ? first : undefined
    }
    function apply() {
        studio.reviseMotionGraphics(clipIds, changes)
    }
    component Entry: AntField {
        required property string key
        required property string caption
        property var fallback: ""
        Accessible.name: caption
        Layout.fillWidth: true
        text: root.value(key, fallback) ?? ""
        placeholderText: root.value(key, fallback) === undefined ? "多个值" : caption
        onTextEdited: root.update(key, text)
    }
    component Choice: RowLayout {
        required property string key
        required property string caption
        required property var options
        required property string fallback
        Layout.fillWidth: true
        LabelText { text: parent.caption; Layout.preferredWidth: 55 }
        AntComboBox {
            normalRolePopupOwner: root.normalRolePopupOwner
            id: picker
            Layout.fillWidth: true
            Accessible.name: parent.caption
            objectName: "motionChoice-" + parent.key
            model: parent.options
            textRole: "label"
            valueRole: "value"
            currentIndex: model.findIndex(item => item.value === root.value(parent.key, parent.fallback))
            displayText: currentIndex < 0 ? "多个值" : currentText
            onActivated: index => root.update(parent.key, model[index].value)
        }
    }
    LabelText { text: "标题" }
    Entry { key: "title"; caption: "标题"; objectName: "motionTitle"; maximumLength: root.insertOnly ? 38 : 30 }
    LabelText { text: "副标题" }
    Entry { key: "subtitle"; caption: "副标题"; objectName: "motionSubtitle"; maximumLength: root.insertOnly ? 66 : 50 }
    Choice {
        key: "theme"; caption: "风格"; fallback: "editorial"
        options: [{label:"自然纪实",value:"documentary"}, {label:"暖色叙事",value:"editorial"},
                  {label:"清晰数据",value:"technical"}, {label:"活泼明亮",value:"playful"},
                  {label:"电影氛围",value:"cinematic"}, {label:"简洁",value:"minimal"}]
    }
    Choice {
        key: "placement"; caption: "对齐"; fallback: "center"
        options: [{label:"靠左",value:"left"}, {label:"居中",value:"center"}, {label:"靠右",value:"right"}]
    }
    Choice {
        visible: root.designs.length > 0 && root.designs.every(d => d.mode === "overlay")
        key: "verticalPlacement"; caption: "位置"; fallback: "bottom"
        options: [{label:"上方",value:"top"}, {label:"下方",value:"bottom"}]
    }
    Choice {
        key: "animation"; caption: "入场动画"; fallback: "rise"
        options: [{label:"上移",value:"rise"}, {label:"擦入",value:"wipe"}, {label:"逐项出现",value:"step"}]
    }
    Choice {
        visible: root.canEditPattern
        key: "pattern"; caption: "背景纹理"; fallback: ""
        options: [{label:"跟随风格",value:""}, {label:"纯色",value:"none"}, {label:"网格",value:"grid"},
                  {label:"斜线",value:"lines"}, {label:"圆点",value:"dots"}]
    }
    InspectorSlider {
        Layout.fillWidth: true
        label: "字号"; suffix: "%"; minimum: 85; maximum: 125
        amount: 100 * (root.value("fontScale",1) ?? 1)
        mixed: root.value("fontScale",1) === undefined
        onEdited: n => root.update("fontScale", n / 100)
    }
    LabelText { visible: root.canEditValue; text: "数值" }
    Entry { visible: root.canEditValue; key: "value"; caption: "数值"; fallback: 0 }
    LabelText { visible: root.canEditUnit; text: "单位" }
    Entry { visible: root.canEditUnit; key: "unit"; caption: "单位"; maximumLength: 10 }
    Repeater {
        model: root.rowCount
        RowLayout {
            required property int index
            Layout.fillWidth: true
            AntField {
                Accessible.name: "第 " + (index + 1) + " 项名称"
                Layout.fillWidth: true
                Layout.preferredWidth: 80
                objectName: "motionRowLabel-" + index
                placeholderText: "多个值"
                text: root.rowValue(index,"label") ?? ""
                maximumLength: 14
                onTextEdited: root.updateRow(index, "label", text)
            }
            AntField {
                Accessible.name: "第 " + (index + 1) + " 项数值或说明"
                Layout.fillWidth: true
                Layout.preferredWidth: 80
                objectName: "motionRowValue-" + index
                placeholderText: "多个值"
                text: root.rowValue(index,"value") ?? ""
                maximumLength: 24
                onTextEdited: root.updateRow(index, "value", text)
            }
        }
    }
    ActionButton {
        objectName: "applyMotionDesign"
        text: "重新渲染"
        enabled: !studio.busy && Object.keys(root.changes).length > 0 &&
                 (!("title" in root.changes) || !!root.changes.title.trim())
        onClicked: root.apply()
    }
}
