import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    required property var selectedClip
    implicitHeight: controls.implicitHeight
    property var look: selectedClip.look || ({})
    required property bool transition
    readonly property bool audioOnly: selectedClip.track === "audio" || selectedClip.track === "voice"
    readonly property string fadeCommand: audioOnly ? "setAudioFade" : "setFade"
    readonly property string inKey: audioOnly ? "audioFadeInMs" : "fadeInMs"
    readonly property string outKey: audioOnly ? "audioFadeOutMs" : "fadeOutMs"
    readonly property int fadeIn: selectedClip[inKey] ?? selectedClip.fadeInMs ?? 0
    readonly property int fadeOut: selectedClip[outKey] ?? selectedClip.fadeOutMs ?? 0
    function apply(key, value) {
        if (!selectedClip.id || studio.busy)
            return
        let args = {
            clipId: selectedClip.id
        }
        args[key] = value
        studio.perform(transition ? fadeCommand : "setLook", args)
    }
    ColumnLayout {
        id: controls
        anchors.fill: parent
        spacing: 7
        LabelText { visible: !root.transition; text: "滤镜"; color: Theme.secondary }
        Flow {
            visible: !root.transition
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: [["原片", "original"], ["黑白", "mono"], ["暖色", "warm"], ["冷色", "cool"]]
                ActionButton {
                    required property var modelData
                    text: modelData[0]
                    active: (root.look.preset || "original") === modelData[1]
                    onClicked: root.apply("preset", modelData[1])
                }
            }
        }
        Repeater {
            model: root.transition ? [["淡入", root.inKey, root.fadeIn, root.fadeOut], ["淡出", root.outKey, root.fadeOut, root.fadeIn]] : []
            InspectorSlider {
                required property var modelData
                objectName: "fadeSlider-" + modelData[1]
                Layout.fillWidth: true
                label: modelData[0]
                minimum: 0
                maximum: Math.max(0, (root.selectedClip.durationMs - modelData[3]) / 1000)
                increment: .01; decimals: 2; suffix: "s"
                amount: modelData[2] / 1000
                onEdited: n => root.apply(modelData[1], Math.round(n * 1000))
            }
        }
        ActionButton {
            visible: root.transition
            text: "清除淡入淡出"
            enabled: root.fadeIn > 0 || root.fadeOut > 0
            onClicked: {
                let fields = {clipId: root.selectedClip.id}
                fields[root.inKey] = 0
                fields[root.outKey] = 0
                studio.perform(root.fadeCommand, fields)
            }
        }
    }
}
