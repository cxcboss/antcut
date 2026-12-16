import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var clip
    required property bool timbrePage
    required property var items
    signal apply(var fields)
    signal toggleEffect(string effect, bool add)
    readonly property var timbres: [["original", "原声"], ["deep", "低沉"], ["chipmunk", "花栗鼠"], ["robot", "机器人"]]
    readonly property var effects: [["echo", "延迟回声"], ["room", "房间混响"], ["phone", "电话音"], ["tremolo", "颤音"], ["underwater", "水下"]]
    spacing: 6

    RowLayout {
        Layout.fillWidth: true
        LabelText {
            text: root.timbrePage ? "变声" : "场景音"
            font.pixelSize: 12
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        ActionButton {
            visible: !root.timbrePage && root.items.some(c => (c.audioEffects || []).length > 0)
            text: "清除效果"
            plain: true
            implicitHeight: Theme.controlSm
            onClicked: root.apply({audioEffects: []})
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        rowSpacing: 5
        columnSpacing: 5
        Repeater {
            model: root.timbrePage ? root.timbres : root.effects
            ActionButton {
                required property var modelData
                readonly property string preset: modelData[0]
                objectName: "audioPreset-" + preset
                function matches(c) {
                    return root.timbrePage ? (c.audioTimbre || "original") === preset : (c.audioEffects || []).includes(preset)
                }
                readonly property bool mixed: !active && root.items.some(matches)
                text: modelData[1] + (mixed ? " · 混合" : "")
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: Theme.controlSm
                enabled: !studio.editBlocked
                active: root.items.length > 0 && root.items.every(matches)
                Accessible.checkable: true
                Accessible.checked: active
                onClicked: {
                    if (root.timbrePage) {
                        if (!active) root.apply({audioTimbre: preset})
                    } else {
                        root.toggleEffect(preset, !active)
                    }
                }
            }
        }
    }
    ActionButton {
        objectName: "audioFxPlayback"
        text: media.playing ? "暂停播放" : "从片段开头播放"
        Layout.fillWidth: true
        visible: root.items.length === 1
        enabled: !!root.clip.id && !root.clip.disabled
        onClicked: {
            if (!media.playing) media.seek(root.clip.startMs)
            media.playPause()
        }
    }

}
