import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    readonly property var ids: studio.selectedClipIds
    property var pinnedCut: null
    readonly property var cuts: pinnedCut ? [pinnedCut] : studio.transitionCuts.filter(c =>
        ids.length === 1 ? c.leftClipId === ids[0] || c.rightClipId === ids[0] :
                          ids.includes(c.leftClipId) && ids.includes(c.rightClipId))
    readonly property bool hasCuts: cuts.length > 0
    readonly property bool canGroup: ids.length > 1 && cuts.length > 1
    property string chosen: ""
    readonly property var targets: {
        const cut = cuts.find(c => c.rightClipId === chosen)
        if (cut) return [cut]
        if (canGroup) return cuts
        const around = cuts.find(c => !!c.transitionId) || cuts[0]
        return around ? [around] : []
    }
    readonly property var presets: [{name:"无", id:"none"}].concat(studio.transitions)
    readonly property var choices: (canGroup ? [{id:"",name:"全部所选切点"}] : []).concat(cuts.map(c =>
        ({id:c.rightClipId, name:"切点 " + (c.atMs / 1000).toFixed(2) + " 秒"})))
    readonly property string selectedKey: JSON.stringify(ids)
    readonly property bool hasMotion: targets.length > 0 && targets.every(c => c.transitionId === "camera-move")
    onSelectedKeyChanged: chosen = ""
    enabled: !studio.editBlocked

    function common(read) {
        const first = targets.length ? read(targets[0]) : undefined
        return targets.every(c => read(c) === first) ? first : undefined
    }
    function change(fields) {
        if (targets.length)
            studio.perform("editCutProperties", Object.assign({rightClipIds: targets.map(c => c.rightClipId)}, fields))
    }
    RowLayout {
        Layout.fillWidth: true
        LabelText { text: "镜头间转场"; Layout.fillWidth: true }
        ActionButton {
            objectName: "inspectorCutRemove"
            visible: root.targets.some(c => !!c.transitionId)
            plain: true
            text: "移除转场"
            implicitHeight: Theme.controlSm
            onClicked: root.change({transitionId: "none"})
        }
    }
    AntComboBox {
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "inspectorCutTarget"
        visible: !root.pinnedCut
        Layout.fillWidth: true
        model: root.choices
        textRole: "name"
        Accessible.name: "选择切点"
        currentIndex: model.findIndex(row => row.id === (root.targets.length === 1 ? root.targets[0].rightClipId : ""))
        onActivated: index => root.chosen = model[index].id
    }
    AntComboBox {
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "inspectorCutPreset"
        Layout.fillWidth: true
        model: root.presets
        textRole: "name"
        Accessible.name: "转场类型"
        currentIndex: model.findIndex(row => row.id === root.common(c => c.transitionId || "none"))
        displayText: currentIndex < 0 ? "多个值" : currentText
        onActivated: index => root.change({transitionId:model[index].id})
    }
    InspectorSlider {
        objectName: "inspectorCutDuration"
        visible: root.targets.length > 0 && root.targets.every(c => !!c.transitionId)
        Layout.fillWidth: true
        label: "时长"; suffix: "s"
        decimals: root.targets.some(c => c.durationMs % 10 || c.minDurationMs % 10 || c.maxDurationMs % 10) ? 3 : 2
        increment: .01
        minimum: (root.targets[0]?.minDurationMs ?? 80) / 1000
        maximum: root.targets.reduce((limit, c) => Math.min(limit, c.maxDurationMs ?? 1500), 1500) / 1000
        mixed: root.common(c => c.durationMs) === undefined
        amount: (root.targets[0]?.durationMs || 80) / 1000
        onEdited: n => root.change({durationMs:Math.round(n * 1000)})
    }
    Repeater {
        model: root.hasMotion
            ? [{label:"推拉",key:"zoom"},{label:"水平",key:"x"},{label:"垂直",key:"y"}] : []
        InspectorSlider {
            required property var modelData
            objectName: "inspectorCut-" + modelData.key
            Layout.fillWidth: true
            label: modelData.label; suffix: "%"
            readonly property bool zoom: modelData.key === "zoom"
            maximum: zoom ? 65 : Math.round(Math.min(...root.targets.map(c => Math.min(.24,(c.motion?.zoom ?? .30)/2))) * 100)
            minimum: zoom ? 5 : -maximum
            mixed: root.common(c => c.motion?.[modelData.key]) === undefined
            amount: 100 * (root.targets[0]?.motion?.[modelData.key] || 0)
            onEdited: n => root.change({motion:{[modelData.key]:n / 100}})
        }
    }
}
