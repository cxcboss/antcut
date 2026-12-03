import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    required property var selectedClip
    required property var host
    signal openAdjustment()
    property var look: selectedClip.look || ({})
    property bool transition: studio.panel === "转场"
    property bool applicable: !!selectedClip.id && (transition ? ["video", "audio", "voice"].includes(selectedClip.track) : selectedClip.track === "video")
    readonly property bool audioOnly: selectedClip.track === "audio" || selectedClip.track === "voice"
    readonly property string fadeCommand: audioOnly ? "setAudioFade" : "setFade"
    readonly property string inKey: audioOnly ? "audioFadeInMs" : "fadeInMs"
    readonly property string outKey: audioOnly ? "audioFadeOutMs" : "fadeOutMs"
    readonly property int fadeIn: selectedClip[inKey] ?? selectedClip.fadeInMs ?? 0
    readonly property int fadeOut: selectedClip[outKey] ?? selectedClip.fadeOutMs ?? 0
    function apply(key, value) {
        if (!applicable)
            return
        let args = {
            clipId: selectedClip.id
        }
        args[key] = value
        studio.perform(transition ? fadeCommand : "setLook", args)
    }
    LabelText {
        anchors.centerIn: parent
        visible: !root.applicable
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: Theme.secondary
        text: root.transition ? "选择画面或音频片段" : "选择视频或图片片段"
    }
    ColumnLayout {
        visible: root.applicable
        anchors.fill: parent
        spacing: 10
        LabelText {
            Layout.fillWidth: true
            font.weight: Font.DemiBold
            text: root.host.assetFor(root.selectedClip.assetId).name || "所选片段"
        }
        Flow {
            visible: studio.panel === "滤镜"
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
        ActionButton {
            visible: studio.panel === "调节"
            text: "基础调节"
            onClicked: root.openAdjustment()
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
        Item {
            Layout.fillHeight: true
        }
    }
}
