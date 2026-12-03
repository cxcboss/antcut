import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

ColumnLayout {
    id: root
    required property var caption
    required property bool hasVoice
    signal goToVoice()
    spacing: 7
    property string editingId: ""
    property string editingProject: ""
    property bool syncing: false
    property bool dirty: false
    property bool layoutOpen: false
    readonly property real shortEdge: Math.min(studio.project.width || 0, studio.project.height || 0)
    readonly property int defaultSize: Math.max(14, Math.round(shortEdge * .048))
    readonly property bool precisePosition: caption.captionX !== undefined || caption.captionY !== undefined
    readonly property string textColor: (caption.color || "#ffffff").toLowerCase()
    function updateInput(value) {
        syncing = true
        input.text = value
        syncing = false
        dirty = false
    }
    function syncCaption() {
        const next = caption.id || ""
        if (editingId !== next || editingProject !== studio.project.id) {
            const oldProject = editingProject, oldId = editingId
            const oldText = dirty ? input.text : ""
            editingId = next
            editingProject = studio.project.id || ""
            debounce.stop()
            updateInput(caption.text || "")
            if (oldText.trim()) CaptionWrites.enqueue(oldProject, oldId, oldText)
        } else if (!dirty && input.text !== (caption.text || "")) {
            updateInput(caption.text || "")
        }
    }
    function commitText() {
        if (!dirty || input.inputMethodComposing || !input.text.trim()) return
        dirty = false
        debounce.stop()
        CaptionWrites.write(editingProject, editingId, input.text)
    }
    function focusText() {
        input.forceActiveFocus(Qt.OtherFocusReason)
        input.selectAll()
    }
    function setField(key, value) {
        if (!caption.id || studio.busy) return
        let changes = { clipId: caption.id }
        if (dirty && input.text.trim() && !input.inputMethodComposing) {
            changes.text = input.text
            dirty = false
            debounce.stop()
        }
        changes[key] = value
        studio.perform("subtitle", changes)
    }
    onCaptionChanged: if (input) syncCaption()
    Component.onCompleted: syncCaption()
    Component.onDestruction: if (dirty && input) CaptionWrites.enqueue(editingProject, editingId, input.text)
    Timer {
        id: debounce
        interval: 600
        onTriggered: root.commitText()
    }
    AntTextArea {
        id: input
        objectName: "captionInlineText"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(64, contentHeight + topPadding + bottomPadding)
        padding: 8
        Accessible.name: "字幕文字"
        onTextChanged: {
            if (root.syncing || !root.editingId) return
            root.dirty = text !== (root.caption.text || "")
            if (root.dirty && !inputMethodComposing) debounce.restart()
        }
        onInputMethodComposingChanged: if (!inputMethodComposing && root.dirty) debounce.restart()
        onActiveFocusChanged: if (!activeFocus && root.dirty) root.commitText()
        Keys.onPressed: event => {
            if ((event.modifiers & Qt.ControlModifier) && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                root.commitText()
                event.accepted = true
            }
        }
    }
    LabelText {
        visible: root.dirty && !input.text.trim()
        Layout.fillWidth: true
        text: "请输入字幕文字"
        color: Theme.secondary
        font.pixelSize: 11
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 5
        LabelText { text: "字号"; font.pixelSize: 11; Layout.fillWidth: true }
        InspectorNumber {
            objectName: "captionFontSize"
            label: "字幕字号"
            minimum: 8; maximum: 512; suffix: "px"
            amount: root.caption.fontSizeRatio !== undefined
                    ? Math.max(8, Math.min(512, Math.round(root.caption.fontSizeRatio * root.shortEdge)))
                    : root.caption.fontSize || root.defaultSize
            onEdited: n => root.setField("fontSize", n)
        }
        ActionButton {
            objectName: "captionBold"
            text: "加粗"
            active: root.caption.bold ?? true
            Accessible.checkable: true
            Accessible.checked: active
            implicitHeight: 26
            onClicked: root.setField("bold", !active)
        }
        ActionButton {
            objectName: "captionBackplate"
            text: "底板"
            active: root.caption.backplate ?? true
            Accessible.checkable: true
            Accessible.checked: active
            implicitHeight: 26
            onClicked: root.setField("backplate", !active)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 5
        LabelText { text: "字色"; font.pixelSize: 11; Layout.fillWidth: true }
        Repeater {
            model: [["白色", "#ffffff"], ["黑色", "#000000"], ["黄色", "#ffe063"]]
            AbstractButton {
                id: swatch
                required property var modelData
                objectName: "captionColor-" + modelData[1]
                Accessible.name: "字幕" + modelData[0]
                Accessible.checkable: true
                Accessible.checked: root.textColor === modelData[1]
                Layout.preferredWidth: 24
                implicitHeight: 26
                background: Rectangle {
                    radius: 4
                    color: "transparent"
                    border.color: swatch.Accessible.checked || swatch.visualFocus ? Theme.focus : "transparent"
                    Rectangle {
                        anchors.centerIn: parent
                        width: 15; height: 15; radius: 4
                        color: swatch.modelData[1]
                        border.color: Theme.strongLine
                    }
                }
                onClicked: root.setField("color", modelData[1])
            }
        }
        AbstractButton {
            objectName: "captionCustomColor"
            Accessible.name: "自定义字幕颜色 " + root.textColor
            implicitWidth: 32
            implicitHeight: 26
            background: Rectangle {
                radius: 4
                color: Theme.control
                border.color: parent.visualFocus ? Theme.focus : Theme.line
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 5
                    radius: 3
                    color: root.textColor
                    border.color: Theme.strongLine
                }
            }
            onClicked: {
                colorPicker.selectedColor = root.textColor
                colorPicker.open()
            }
        }
    }
    Dialogs.ColorDialog {
        id: colorPicker
        title: "字幕颜色"
        onAccepted: root.setField("color", selectedColor.toString())
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText { text: "描边"; font.pixelSize: 11; Layout.fillWidth: true }
        ActionButton {
            objectName: "captionOutline"
            text: active ? "开启" : "关闭"
            active: !!root.caption.outlineEnabled
            Accessible.name: "字幕描边"
            Accessible.checkable: true
            Accessible.checked: active
            onClicked: root.setField("outlineEnabled", !active)
        }
        InspectorNumber {
            objectName: "captionOutlineWidth"
            visible: !!root.caption.outlineEnabled
            label: "字幕描边粗细"
            minimum: .5; maximum: 24; decimals: 1; increment: .5; suffix: "px"
            amount: root.caption.outlineWidthRatio !== undefined
                    ? Math.max(.5, Math.min(24, root.caption.outlineWidthRatio * root.shortEdge))
                    : root.caption.outlineWidth ?? 3
            onEdited: n => root.setField("outlineWidth", n)
        }
        StyleColor {
            objectName: "captionOutlineColor"
            visible: !!root.caption.outlineEnabled
            field: "outlineColor"
            label: "描边颜色"
        }
    }
    RowLayout {
        visible: !!root.caption.outlineEnabled
        Layout.fillWidth: true
        LabelText { text: "描边样式"; font.pixelSize: 11; Layout.fillWidth: true }
        AntComboBox {
            objectName: "captionOutlineJoin"
            Accessible.name: "字幕描边样式"
            implicitWidth: 100
            implicitHeight: 26
            textRole: "label"
            model: [{id: "round", label: "圆角"}, {id: "miter", label: "尖角"}, {id: "bevel", label: "斜角"}]
            currentIndex: Math.max(0, model.findIndex(style => style.id === (root.caption.outlineJoin || "round")))
            onActivated: index => root.setField("outlineJoin", model[index].id)
        }
    }
    RowLayout {
        visible: root.caption.backplate ?? true
        Layout.fillWidth: true
        LabelText { text: "底板"; font.pixelSize: 11; Layout.fillWidth: true }
        InspectorNumber {
            objectName: "captionBackplateOpacity"
            label: "底板不透明度"
            minimum: 0; maximum: 100; suffix: "%"
            amount: (root.caption.backplateOpacity ?? (160 / 255)) * 100
            onEdited: n => root.setField("backplateOpacity", n / 100)
        }
        StyleColor {
            objectName: "captionBackplateColor"
            field: "backplateColor"
            label: "底板颜色"
        }
    }
    component StyleColor: ActionButton {
        id: swatch
        required property string field
        required property string label
        text: "颜色"
        hint: label + " " + (root.caption[field] || "#000000")
        Accessible.name: label
        Layout.preferredWidth: 56
        onClicked: {
            appearanceColor.field = field
            appearanceColor.title = label
            appearanceColor.selectedColor = root.caption[field] || "#000000"
            appearanceColor.open()
        }
    }
    Dialogs.ColorDialog {
        id: appearanceColor
        property string field
        onAccepted: root.setField(field, selectedColor.toString())
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        LabelText { text: "位置"; font.pixelSize: 11; Layout.fillWidth: true }
        Repeater {
            model: [["上", "top"], ["中", "center"], ["下", "bottom"]]
            ActionButton {
                required property var modelData
                objectName: "captionPosition-" + modelData[1]
                text: modelData[0]
                Accessible.name: "字幕位置：" + modelData[0]
                active: root.caption.captionY === undefined && (root.caption.verticalAlign || "bottom") === modelData[1]
                implicitHeight: 26
                onClicked: root.setField("verticalAlign", modelData[1])
            }
        }
    }
    GridLayout {
        id: captionPositionFields
        visible: root.precisePosition || root.layoutOpen
        Layout.fillWidth: true
        readonly property bool compact: width < 270
        columns: compact ? 2 : 3
        columnSpacing: 4
        rowSpacing: 4
        LabelText {
            text: "精确位置"
            font.pixelSize: 11
            Layout.fillWidth: true
            Layout.columnSpan: captionPositionFields.compact ? 2 : 1
        }
        InspectorNumber {
            objectName: "captionPositionX"
            Layout.fillWidth: captionPositionFields.compact
            label: "字幕横向位置"
            amount: (root.caption.captionX ?? .5) * 100
            minimum: 0; maximum: 100; decimals: 1; increment: 1; suffix: "%"
            onEdited: n => root.setField("captionX", n / 100)
        }
        InspectorNumber {
            objectName: "captionPositionY"
            Layout.fillWidth: captionPositionFields.compact
            label: "字幕纵向位置"
            amount: (root.caption.captionY ?? (root.caption.verticalAlign === "top" ? .12 :
                                              root.caption.verticalAlign === "center" ? .5 : .88)) * 100
            minimum: 0; maximum: 100; decimals: 1; increment: 1; suffix: "%"
            onEdited: n => root.setField("captionY", n / 100)
        }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
    Repeater {
        model: [["开始", "startMs"], ["时长", "durationMs"]]
        RowLayout {
            required property var modelData
            Layout.fillWidth: true
            LabelText { text: parent.modelData[0]; font.pixelSize: 11; Layout.fillWidth: true }
            InspectorNumber {
                objectName: "caption-" + parent.modelData[1]
                label: "字幕" + parent.modelData[0]
                minimum: parent.modelData[1] === "startMs" ? 0 : .001
                maximum: 86400; decimals: 3; increment: .01; suffix: "s"
                amount: (root.caption[parent.modelData[1]] || 0) / 1000
                onEdited: n => root.setField(parent.modelData[1], Math.round(1000 * n))
            }
        }
    }
    ActionButton {
        objectName: "captionLayout"
        text: "字体与排版"
        glyph: "homeRight"
        active: root.layoutOpen
        plain: true
        Accessible.checkable: true
        Accessible.checked: active
        onClicked: root.layoutOpen = !root.layoutOpen
    }
    ColumnLayout {
        visible: root.layoutOpen
        Layout.fillWidth: true
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "字体"; font.pixelSize: 11 }
            AntComboBox {
                id: fontChoice
                objectName: "captionFontFamily"
                Layout.fillWidth: true
                Layout.minimumWidth: 30
                model: root.layoutOpen ? ["系统默认"].concat(Qt.fontFamilies()) : []
                readonly property string family: root.caption.fontFamily || "system"
                currentIndex: family === "system" ? 0 : model.indexOf(family)
                displayText: family === "system" ? "系统默认" : family
                onActivated: index => root.setField("fontFamily", index === 0 ? "system" : model[index])
            }
        }
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "字形"; font.pixelSize: 11; Layout.fillWidth: true }
            Repeater {
                model: [["斜体", "italic", "captionItalic"], ["下划线", "underline", "captionUnderline"]]
                ActionButton {
                    required property var modelData
                    objectName: modelData[2]
                    text: modelData[0]
                    active: root.caption[modelData[1]] ?? false
                    Accessible.checkable: true
                    Accessible.checked: active
                    onClicked: root.setField(modelData[1], !active)
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "水平对齐"; font.pixelSize: 11; Layout.fillWidth: true }
            Repeater {
                model: [["左", "left"], ["中", "center"], ["右", "right"]]
                ActionButton {
                    required property var modelData
                    objectName: "captionAlign-" + modelData[1]
                    text: modelData[0]
                    active: (root.caption.horizontalAlign || "center") === modelData[1]
                    Accessible.name: "字幕水平对齐：" + text
                    onClicked: root.setField("horizontalAlign", modelData[1])
                }
            }
        }
        Repeater {
            model: [["字间距", "letterSpacing"], ["行间距", "lineSpacing"]]
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                LabelText { text: parent.modelData[0]; font.pixelSize: 11; Layout.fillWidth: true }
                InspectorNumber {
                    objectName: "caption-" + parent.modelData[1]
                    label: parent.modelData[0]; minimum: 0; maximum: 128; suffix: "px"
                    amount: root.caption[parent.modelData[1]] || 0
                    onEdited: n => root.setField(parent.modelData[1], n)
                }
            }
        }
    }
    ActionButton {
        objectName: "captionApplyAll"
        visible: (studio.project.clips || []).filter(clip => clip.track === "subtitle").length > 1
        text: "样式应用到全部字幕"
        plain: true
        onClicked: {
            root.commitText()
            studio.perform("applyCaptionStyle", {clipId: root.caption.id})
        }
    }
    ActionButton {
        visible: root.hasVoice
        objectName: "captionToVoice"
        text: "定位关联配音"
        plain: true
        implicitHeight: 25
        onClicked: root.goToVoice()
    }
}
