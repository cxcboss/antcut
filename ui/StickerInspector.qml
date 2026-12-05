import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import Ant.Media 1.0

ColumnLayout {
    id: root
    required property var sticker
    readonly property var artwork: StickerCatalog.templates.find(art => art.id === sticker.stickerId) || ({})
    readonly property string fillColor: sticker.stickerColor || artwork.color || "#ffffff"
    readonly property var graphic: sticker.graphic || ({})
    spacing: 9

    function change(key, value) {
        if (!sticker.id || sticker[key] === value) return
        const fields = {clipId: sticker.id}
        fields[key] = value
        studio.perform("setSticker", fields)
    }
    LabelText {
        text: root.artwork.name || ""
        font.weight: Font.DemiBold
    }
    AntField {
        id: stickerText
        objectName: "stickerText"
        Layout.fillWidth: true
        visible: root.artwork.editableText === true
        Accessible.name: "贴纸文字"
        placeholderText: "贴纸文字"
        maximumLength: 16
        text: root.sticker.stickerText ?? root.artwork.text ?? ""
        onEditingFinished: {
            if (text.trim() !== (root.sticker.stickerText ?? root.artwork.text ?? ""))
                root.change("stickerText", text)
        }
    }
    AntField {
        visible: !!root.graphic.title
        Layout.fillWidth: true
        Accessible.name: "图形标题"
        placeholderText: "图形标题"
        maximumLength: 42
        text: root.graphic.title || ""
        onEditingFinished: {
            const title = text.trim()
            if (title && title !== root.graphic.title)
                root.change("graphic", Object.assign({}, root.graphic, {title: title}))
        }
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText { text: "颜色"; Layout.fillWidth: true }
        ActionButton {
            objectName: "stickerColor"
            text: "选色"
            Accessible.name: "设置贴纸颜色"
            onClicked: {
                colors.ownerId = root.sticker.id
                colors.selectedColor = root.fillColor
                colors.open()
            }
        }
        Rectangle {
            width: 20; height: 20; radius: 5
            color: root.fillColor
            border.color: Theme.strongLine
        }
        ColorDialog {
            id: colors
            property string ownerId: ""
            title: "贴纸颜色"
            onAccepted: {
                if (ownerId === root.sticker.id) root.change("stickerColor", selectedColor.toString())
            }
        }
    }
    Repeater {
        model: [
            {key: "stickerX", label: "水平位置", min: 0, max: 100, unit: "%", factor: 100, fallback: .5},
            {key: "stickerY", label: "垂直位置", min: 0, max: 100, unit: "%", factor: 100, fallback: .5},
            {key: "stickerScale", label: "缩放", min: 10, max: 400, unit: "%", factor: 100, fallback: 1},
            {key: "stickerRotation", label: "旋转", min: -180, max: 180, unit: "°", factor: 1, fallback: 0},
            {key: "durationMs", label: "时长", min: .001, max: 2147483.647, unit: "s", factor: .001, fallback: 2200}
        ]
        RowLayout {
            required property var modelData
            Layout.fillWidth: true
            LabelText { text: modelData.label; Layout.fillWidth: true }
            InspectorNumber {
                objectName: "sticker-" + modelData.key
                Layout.preferredWidth: modelData.key === "durationMs" ? 120 : 105
                label: "贴纸" + modelData.label
                minimum: modelData.min
                maximum: modelData.max
                suffix: modelData.unit
                decimals: modelData.key === "durationMs" ? 3 : 0
                increment: modelData.key === "durationMs" ? .1 : 1
                amount: (root.sticker[modelData.key] ?? modelData.fallback) * modelData.factor
                onEdited: value => root.change(modelData.key,
                    modelData.key === "durationMs" ? Math.round(value / modelData.factor) : value / modelData.factor)
            }
        }
    }
}
