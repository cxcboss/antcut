import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    readonly property bool colorDialogOpen: colorPicker.visible || appearanceColor.visible
    required property var caption
    property var captions: caption.id ? [caption] : []
    readonly property var ids: captions.map(c => c.id)
    readonly property bool bulk: ids.length > 1
    readonly property bool singleCaption: caption.track === "subtitle" && ids.length === 1 && ids[0] === caption.id
    readonly property bool captionDisplayed: caption.disabled !== true
    readonly property string selectionKey: JSON.stringify([studio.project.id, ids])
    readonly property bool mixedText: differs(c => c.text || "")
    readonly property string shownText: mixedText ? "" : (caption.text || "")
    required property bool hasVoice
    signal goToVoice()
    spacing: 7
    property var editingIds: []
    property string editingKey: ""
    property string editingProject: ""
    property bool syncing: false
    property bool dirty: false
    property bool layoutOpen: false
    readonly property real shortEdge: Math.min(studio.project.width || 0, studio.project.height || 0)
    readonly property int defaultSize: Math.max(14, Math.round(shortEdge * .048))
    readonly property bool precisePosition: captions.some(c => c.captionX !== undefined || c.captionY !== undefined)
    readonly property string textColor: (caption.color || "#ffffff").toLowerCase()
    function differs(read) {
        if (captions.length < 2) return false
        const first = read(captions[0])
        return captions.some(c => read(c) !== first)
    }
    function mixed(key, fallback) {
        return differs(c => c[key] ?? fallback)
    }
    function sizeOf(c) {
        return c.fontSizeRatio !== undefined ? Math.max(8, Math.min(512, Math.round(c.fontSizeRatio * shortEdge))) : c.fontSize || defaultSize
    }
    function strokeOf(c) {
        return c.outlineWidthRatio !== undefined ? Math.max(.5, Math.min(24, c.outlineWidthRatio * shortEdge)) : c.outlineWidth ?? 3
    }
    function verticalOf(c) {
        return c.captionY ?? (c.verticalAlign === "top" ? .12 : c.verticalAlign === "center" ? .5 : .88)
    }
    function updateInput(value) {
        syncing = true
        input.text = value
        syncing = false
        dirty = false
    }
    function syncCaption() {
        if (editingKey !== selectionKey) {
            const oldProject = editingProject, oldIds = editingIds
            const oldText = dirty ? input.text : ""
            editingKey = selectionKey
            editingIds = ids.slice()
            editingProject = studio.project.id || ""
            debounce.stop()
            updateInput(shownText)
            if (oldText.trim()) CaptionWrites.enqueue(oldProject, oldIds, oldText)
        } else if (!dirty && input.text !== shownText) {
            updateInput(shownText)
        }
    }
    function commitText() {
        if (!dirty || input.inputMethodComposing || !input.text.trim()) return
        dirty = false
        debounce.stop()
        CaptionWrites.write(editingProject, editingIds, input.text)
    }
    function focusText() {
        input.forceActiveFocus(Qt.OtherFocusReason)
        input.selectAll()
    }
    function setField(key, value) {
        if (!caption.id || studio.editBlocked) return
        let changes = {}
        if (dirty && input.text.trim() && !input.inputMethodComposing) {
            changes.text = input.text
            dirty = false
            debounce.stop()
        }
        changes[key] = value
        if (bulk)
            studio.perform("batchClipProperties", {command: "subtitle", edits: ids.map(id => Object.assign({clipId: id}, changes))})
        else
            studio.perform("subtitle", Object.assign({clipId: caption.id}, changes))
    }
    readonly property bool canToggleCaption: singleCaption && !studio.editBlocked && !dirty &&
        editingProject !== "" && studio.project.id === editingProject && editingKey === selectionKey &&
        studio.selectedClipIds.length === 1 && studio.selectedClipIds[0] === caption.id && studio.selectedClipId === caption.id &&
        !!input && !input.inputMethodComposing
    function toggleCaption(pressedKey, show) {
        // Do not save, discard or flush editor text as part of visibility.
        if (!visible || !canToggleCaption || pressedKey !== selectionKey) return
        const clipId = caption.id
        const row = (studio.project.clips || []).find(c => c.id === clipId && c.track === "subtitle")
        if (row && (row.disabled === true) === show)
            studio.perform("setClipEnabled", {projectId: editingProject, clipId: clipId, enabled: show})
    }
    onSelectionKeyChanged: {
        if (captionVisibility) captionVisibility.pressedKey = ""
        if (input) syncCaption()
    }
    onShownTextChanged: if (input) syncCaption()
    Component.onCompleted: syncCaption()
    Component.onDestruction: if (dirty && input) CaptionWrites.enqueue(editingProject, editingIds, input.text)
    Timer {
        id: debounce
        interval: 600
        onTriggered: root.commitText()
    }
    AntTextScroll {
        id: captionInputScroll
        objectName: "captionInputScroll"
        editor: input
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: implicitHeight
        background: Rectangle {
            radius: Theme.controlRadius
            color: Theme.inset
            border.color: input.activeFocus ? Theme.focus : input.hovered ? Theme.strongLine : Theme.line
        }
        AntTextArea {
            id: input
            objectName: "captionInlineText"
            padding: 8
            rightPadding: 16
            background: null
            verticalAlignment: TextEdit.AlignTop
            Accessible.name: "字幕文字"
            placeholderText: root.mixedText ? "多种字幕文字" : ""
            onTextChanged: {
                if (root.syncing || !root.editingIds.length) return
                root.dirty = text !== root.shownText
                if (root.dirty && !inputMethodComposing) debounce.restart()
            }
            onInputMethodComposingChanged: if (!inputMethodComposing && root.dirty) debounce.restart()
            onActiveFocusChanged: if (!activeFocus && root.dirty) root.commitText()
            Keys.onPressed: event => {
                if (inputMethodComposing) { event.accepted = false; return }
                if ((event.modifiers & Qt.ControlModifier) && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                    root.commitText()
                    event.accepted = true
                }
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
            Layout.preferredWidth: root.width < 268 ? Theme.numericFieldMinimum : Theme.numericFieldWidth
            label: "字幕字号"
            minimum: 8; maximum: 512; suffix: "px"
            mixed: root.differs(c => root.sizeOf(c))
            amount: root.sizeOf(root.caption)
            onEdited: n => root.setField("fontSize", n)
        }
        ActionButton {
            objectName: "captionBold"
            readonly property bool mixed: root.mixed("bold", true)
            text: "加粗" + (mixed ? " · 混合" : "")
            active: !mixed && (root.caption.bold ?? true)
            Accessible.checkable: true
            Accessible.checked: active
            implicitHeight: Theme.controlSm
            onClicked: root.setField("bold", !active)
        }
        ActionButton {
            objectName: "captionBackplate"
            readonly property bool mixed: root.mixed("backplate", true)
            text: "底板" + (mixed ? " · 混合" : "")
            active: !mixed && (root.caption.backplate ?? true)
            Accessible.checkable: true
            Accessible.checked: active
            implicitHeight: Theme.controlSm
            onClicked: root.setField("backplate", !active)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 5
        LabelText { text: root.mixed("color", "#ffffff") ? "字色 · 多值" : "字色"; font.pixelSize: 11; Layout.fillWidth: true }
        Repeater {
            model: [["白色", "#ffffff"], ["黑色", "#000000"], ["黄色", "#ffe063"]]
            AbstractButton {
                id: swatch
                required property var modelData
                objectName: "captionColor-" + modelData[1]
                Accessible.name: "字幕" + modelData[0]
                Accessible.checkable: true
                Accessible.checked: !root.mixed("color", "#ffffff") && root.textColor === modelData[1]
                Layout.preferredWidth: Theme.controlSm
                Layout.minimumWidth: Theme.controlSm
                implicitHeight: Theme.controlSm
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
            implicitHeight: Theme.controlSm
            background: Rectangle {
                radius: 4
                color: Theme.control
                border.color: parent.visualFocus ? Theme.focus : Theme.line
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 5
                    radius: 3
                    color: root.mixed("color", "#ffffff") ? "transparent" : root.textColor
                    border.color: Theme.strongLine
                }
            }
            onClicked: {
                colorPicker.ownerKey = root.selectionKey
                colorPicker.selectedColor = root.textColor
                colorPicker.open()
            }
        }
    }
    NormalRolePopupFence { target: colorPicker; nativeDialog: true; popupScope: root.normalRolePopupOwner }
    Dialogs.ColorDialog {
        id: colorPicker
        property string ownerKey
        title: "字幕颜色"
        onAccepted: if (ownerKey === root.selectionKey) root.setField("color", selectedColor.toString())
    }
    GridLayout {
        readonly property bool compact: root.width < Theme.inspectorMinimumWidth && !!root.caption.outlineEnabled
        columns: compact ? 3 : 4
        rowSpacing: 4
        columnSpacing: 4
        Layout.fillWidth: true
        LabelText {
            text: "描边"
            font.pixelSize: 11
            Layout.fillWidth: true
            Layout.columnSpan: parent.compact ? 3 : 1
        }
        ActionButton {
            objectName: "captionOutline"
            readonly property bool mixed: root.mixed("outlineEnabled", false)
            text: mixed ? "混合" : active ? "开启" : "关闭"
            active: !mixed && !!root.caption.outlineEnabled
            Accessible.name: "字幕描边"
            Accessible.checkable: true
            Accessible.checked: active
            onClicked: root.setField("outlineEnabled", !active)
        }
        InspectorNumber {
            objectName: "captionOutlineWidth"
            visible: !!root.caption.outlineEnabled && !root.mixed("outlineEnabled", false)
            label: "字幕描边粗细"
            minimum: .5; maximum: 24; decimals: 1; increment: .5; suffix: "px"
            mixed: root.differs(c => root.strokeOf(c))
            amount: root.strokeOf(root.caption)
            onEdited: n => root.setField("outlineWidth", n)
        }
        StyleColor {
            objectName: "captionOutlineColor"
            visible: !!root.caption.outlineEnabled && !root.mixed("outlineEnabled", false)
            field: "outlineColor"
            label: "描边颜色"
        }
    }
    RowLayout {
        visible: !!root.caption.outlineEnabled && !root.mixed("outlineEnabled", false)
        Layout.fillWidth: true
        LabelText { text: "描边样式"; font.pixelSize: 11; Layout.fillWidth: true }
        AntComboBox {
            normalRolePopupOwner: root.normalRolePopupOwner
            objectName: "captionOutlineJoin"
            Accessible.name: "字幕描边样式"
            implicitWidth: 100
            implicitHeight: Theme.controlSm
            textRole: "label"
            model: [{id: "round", label: "圆角"}, {id: "miter", label: "尖角"}, {id: "bevel", label: "斜角"}]
            currentIndex: root.mixed("outlineJoin", "round") ? -1 : Math.max(0, model.findIndex(style => style.id === (root.caption.outlineJoin || "round")))
            displayText: currentIndex < 0 ? "多种样式" : currentText
            onActivated: index => root.setField("outlineJoin", model[index].id)
        }
    }
    RowLayout {
        visible: (root.caption.backplate ?? true) && !root.mixed("backplate", true)
        Layout.fillWidth: true
        LabelText { text: "底板"; font.pixelSize: 11; Layout.fillWidth: true }
        InspectorNumber {
            objectName: "captionBackplateOpacity"
            label: "底板不透明度"
            minimum: 0; maximum: 100; suffix: "%"
            mixed: root.mixed("backplateOpacity", 160 / 255)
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
        text: root.mixed(field, "#000000") ? "多种颜色" : "颜色"
        hint: label + " " + (root.caption[field] || "#000000")
        Accessible.name: label
        Layout.preferredWidth: 56
        onClicked: {
            appearanceColor.ownerKey = root.selectionKey
            appearanceColor.field = field
            appearanceColor.title = label
            appearanceColor.selectedColor = root.caption[field] || "#000000"
            appearanceColor.open()
        }
    }
    NormalRolePopupFence { target: appearanceColor; nativeDialog: true; popupScope: root.normalRolePopupOwner }
    Dialogs.ColorDialog {
        id: appearanceColor
        property string ownerKey
        property string field
        onAccepted: if (ownerKey === root.selectionKey) root.setField(field, selectedColor.toString())
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        LabelText { text: root.differs(c => c.captionY === undefined ? (c.verticalAlign || "bottom") : c.captionY) ? "位置 · 多值" : "位置"; font.pixelSize: 11; Layout.fillWidth: true }
        Repeater {
            model: [["上", "top"], ["中", "center"], ["下", "bottom"]]
            ActionButton {
                required property var modelData
                objectName: "captionPosition-" + modelData[1]
                text: modelData[0]
                Accessible.name: "字幕位置：" + modelData[0]
                active: root.captions.length > 0 && root.captions.every(c => c.captionY === undefined && (c.verticalAlign || "bottom") === modelData[1])
                implicitHeight: Theme.controlSm
                onClicked: root.setField("verticalAlign", modelData[1])
            }
        }
    }
    GridLayout {
        id: captionPositionFields
        visible: root.precisePosition || root.layoutOpen
        Layout.fillWidth: true
        readonly property bool narrow: width < Theme.numericFieldMinimum * 2 + 4
        readonly property bool compact: width < Theme.numericFieldMinimum * 2 + 64
        columns: narrow ? 1 : compact ? 2 : 3
        columnSpacing: 4
        rowSpacing: 4
        LabelText {
            text: "精确位置"
            font.pixelSize: 11
            Layout.fillWidth: true
            Layout.columnSpan: captionPositionFields.compact ? captionPositionFields.columns : 1
        }
        InspectorNumber {
            objectName: "captionPositionX"
            Layout.fillWidth: captionPositionFields.compact
            label: "字幕横向位置"
            mixed: root.mixed("captionX", .5)
            amount: (root.caption.captionX ?? .5) * 100
            minimum: 0; maximum: 100; decimals: 1; increment: 1; suffix: "%"
            onEdited: n => root.setField("captionX", n / 100)
        }
        InspectorNumber {
            objectName: "captionPositionY"
            Layout.fillWidth: captionPositionFields.compact
            label: "字幕纵向位置"
            mixed: root.differs(c => root.verticalOf(c))
            amount: root.verticalOf(root.caption) * 100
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
                mixed: root.mixed(parent.modelData[1], 0)
                amount: (root.caption[parent.modelData[1]] || 0) / 1000
                onEdited: n => root.setField(parent.modelData[1], Math.round(1000 * n))
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 4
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
        Item { Layout.fillWidth: true; visible: captionVisibility.visible }
        ActionButton {
            id: captionVisibility
            objectName: "captionVisibility"
            property string pressedKey: ""
            property bool showOnClick: false
            visible: root.singleCaption
            enabled: root.canToggleCaption
            Layout.minimumWidth: Theme.controlSm
            focusPolicy: Qt.TabFocus
            text: root.captionDisplayed ? "隐藏本条字幕" : "显示本条字幕"
            Accessible.role: Accessible.CheckBox
            Accessible.name: "本条字幕可见"
            Accessible.checkable: true
            Accessible.checked: root.captionDisplayed
            Accessible.onPressAction: if (visible && enabled) click()
            Accessible.onToggleAction: if (visible && enabled) click()
            onVisibleChanged: if (!visible) pressedKey = ""
            onEnabledChanged: if (!enabled) pressedKey = ""
            onPressed: {
                pressedKey = root.selectionKey
                showOnClick = !root.captionDisplayed
            }
            onCanceled: pressedKey = ""
            onClicked: {
                const targetKey = pressedKey
                pressedKey = ""
                if (visible && enabled) root.toggleCaption(targetKey, showOnClick)
            }
        }
    }
    ColumnLayout {
        visible: root.layoutOpen
        Layout.fillWidth: true
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "字体"; font.pixelSize: 11 }
            AntComboBox {
                normalRolePopupOwner: root.normalRolePopupOwner
                id: fontChoice
                objectName: "captionFontFamily"
                Layout.fillWidth: true
                Layout.minimumWidth: 30
                model: root.layoutOpen ? ["系统默认"].concat(Qt.fontFamilies()) : []
                readonly property string family: root.caption.fontFamily || "system"
                currentIndex: root.mixed("fontFamily", "system") ? -1 : family === "system" ? 0 : model.indexOf(family)
                displayText: root.mixed("fontFamily", "system") ? "多种字体" : family === "system" ? "系统默认" : family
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
                    readonly property bool mixed: root.mixed(modelData[1], false)
                    text: modelData[0] + (mixed ? " · 混合" : "")
                    active: !mixed && (root.caption[modelData[1]] ?? false)
                    Accessible.checkable: true
                    Accessible.checked: active
                    onClicked: root.setField(modelData[1], !active)
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: root.mixed("horizontalAlign", "center") ? "水平对齐 · 多值" : "水平对齐"; font.pixelSize: 11; Layout.fillWidth: true }
            Repeater {
                model: [["左", "left"], ["中", "center"], ["右", "right"]]
                ActionButton {
                    required property var modelData
                    objectName: "captionAlign-" + modelData[1]
                    text: modelData[0]
                    active: !root.mixed("horizontalAlign", "center") && (root.caption.horizontalAlign || "center") === modelData[1]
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
                    mixed: root.mixed(parent.modelData[1], 0)
                    amount: root.caption[parent.modelData[1]] || 0
                    onEdited: n => root.setField(parent.modelData[1], n)
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: applyAll.available || root.hasVoice
        spacing: 4
        ActionButton {
            id: applyAll
            objectName: "captionApplyAll"
            // Both actions share one footer row. Keep 32px hit areas without
            // pushing the associated voice action below the normal viewport.
            readonly property bool available: !root.bulk && (studio.project.clips || []).filter(clip => clip.track === "subtitle").length > 1
            visible: available
            text: "样式应用到全部字幕"
            plain: true
            Layout.fillWidth: true
            Layout.minimumWidth: Theme.controlSm
            onClicked: {
                root.commitText()
                studio.perform("applyCaptionStyle", {clipId: root.caption.id})
            }
        }
        ActionButton {
            id: locateVoice
            visible: root.hasVoice
            objectName: "captionToVoice"
            text: "定位关联配音"
            plain: true
            Layout.fillWidth: true
            Layout.minimumWidth: Theme.controlSm
            implicitHeight: Theme.controlSm
            onClicked: root.goToVoice()
        }
    }
}
