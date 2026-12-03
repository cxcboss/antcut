import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    readonly property alias choiceControl: control
    required property var options
    required property string presetId
    property string alternateName: ""
    property bool cloudPreview: false
    property bool canPreview: true
    property bool previewing: false
    signal chosen(string presetId)
    signal previewRequested()
    spacing: 6

    AntComboBox {
        id: control
        objectName: root.objectName + "Choice"
        Layout.fillWidth: true
        Layout.minimumWidth: 95
        model: root.options
        textRole: "name"
        valueRole: "id"
        currentIndex: root.options.findIndex(v => v.id === root.presetId)
        displayText: currentIndex >= 0 ? currentText : root.alternateName || "选择音色"
        Accessible.name: "配音音色"
        onActivated: index => root.chosen(model[index].id)
        delegate: ItemDelegate {
            id: option
            objectName: root.objectName + "-" + modelData.id
            required property var modelData
            required property int index
            width: control.popup.availableWidth
            leftPadding: 10
            rightPadding: 10
            topPadding: 6
            bottomPadding: 6
            highlighted: control.highlightedIndex === index
            Accessible.name: modelData.name + " " + (modelData.detail || "")
            contentItem: ColumnLayout {
                spacing: 2
                LabelText {
                    Layout.fillWidth: true
                    text: option.modelData.name
                    font.weight: option.modelData.id === root.presetId ? Font.DemiBold : Font.Normal
                }
                LabelText {
                    Layout.fillWidth: true
                    visible: !!text
                    text: option.modelData.detail || ""
                    color: Theme.secondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }
            background: Rectangle {
                color: option.down ? Theme.pressed : option.highlighted || option.hovered ? Theme.hover : Theme.surface
            }
        }
    }
    ActionButton {
        objectName: root.objectName + "Preview"
        Layout.preferredWidth: 54
        text: root.previewing ? "停止" : root.cloudPreview ? "云试听" : "试听"
        active: root.previewing
        enabled: root.canPreview
        hint: root.cloudPreview ? "通过所选配音服务生成试听" : ""
        Accessible.name: root.previewing ? "停止试听" : root.cloudPreview ? "通过云端配音服务试听" : "试听配音音色"
        onClicked: root.previewRequested()
    }
}
