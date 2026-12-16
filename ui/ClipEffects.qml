import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    required property var selectedClip
    implicitHeight: controls.implicitHeight
    required property var items
    signal applyFields(string command, var fields)
    property var look: selectedClip.look || ({})
    required property bool transition
    readonly property bool audioOnly: selectedClip.track === "audio" || selectedClip.track === "voice"
    readonly property string fadeCommand: audioOnly ? "setAudioFade" : "setFade"
    readonly property string inKey: audioOnly ? "audioFadeInMs" : "fadeInMs"
    readonly property string outKey: audioOnly ? "audioFadeOutMs" : "fadeOutMs"
    readonly property int fadeIn: selectedClip[inKey] ?? selectedClip.fadeInMs ?? 0
    readonly property int fadeOut: selectedClip[outKey] ?? selectedClip.fadeOutMs ?? 0
    function apply(key, value) {
        if (!selectedClip.id || studio.editBlocked)
            return
        let args = {}
        args[key] = value
        applyFields(transition ? fadeCommand : "setLook", args)
    }
    ColumnLayout {
        id: controls
        anchors.fill: parent
        spacing: 7
        LabelText { visible: !root.transition; text: root.items.some(c => (c.look?.preset || "original") !== (root.look.preset || "original")) ? "滤镜 · 多值" : "滤镜"; color: Theme.secondary }
        Flow {
            visible: !root.transition
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: [["原片", "original"], ["黑白", "mono"], ["暖色", "warm"], ["冷色", "cool"]]
                ActionButton {
                    required property var modelData
                    text: modelData[0]
                    active: root.items.length > 0 && root.items.every(c => (c.look?.preset || "original") === modelData[1])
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
                readonly property bool incoming: modelData[1] === root.inKey
                function fade(c, useIn) {
                    const key = useIn ? root.inKey : root.outKey
                    return c[key] ?? (useIn ? c.fadeInMs : c.fadeOutMs) ?? 0
                }
                mixed: root.items.some(c => fade(c, incoming) !== modelData[2])
                maximum: root.items.reduce((max, c) => Math.min(max, Math.max(0, (c.durationMs - fade(c, !incoming)) / 1000)), 86400)
                increment: .01; decimals: 2; suffix: "s"
                amount: modelData[2] / 1000
                onEdited: n => root.apply(modelData[1], Math.round(n * 1000))
            }
        }
        ActionButton {
            visible: root.transition
            text: "清除淡入淡出"
            enabled: root.items.some(c => (c[root.inKey] ?? c.fadeInMs ?? 0) > 0 || (c[root.outKey] ?? c.fadeOutMs ?? 0) > 0)
            onClicked: {
                let fields = {}
                fields[root.inKey] = 0
                fields[root.outKey] = 0
                root.applyFields(root.fadeCommand, fields)
            }
        }
    }
}
