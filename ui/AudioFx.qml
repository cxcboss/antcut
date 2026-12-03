import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var clip
    required property bool timbrePage
    signal apply(var fields)
    readonly property var timbres: [["original", "原声"], ["deep", "低沉"], ["chipmunk", "花栗鼠"], ["robot", "机器人"]]
    readonly property var effects: [["echo", "延迟回声"], ["room", "房间混响"], ["phone", "电话音"], ["tremolo", "颤音"], ["underwater", "水下"]]
    readonly property var appliedEffects: clip.audioEffects || []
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
            visible: !root.timbrePage && root.appliedEffects.length > 0
            text: "清除效果"
            plain: true
            implicitHeight: 24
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
                text: modelData[1]
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 30
                enabled: !studio.busy
                active: root.timbrePage ? (root.clip.audioTimbre || "original") === preset : root.appliedEffects.includes(preset)
                Accessible.checkable: true
                Accessible.checked: active
                onClicked: {
                    if (root.timbrePage) {
                        if (!active) root.apply({audioTimbre: preset})
                    } else {
                        const effects = active ? root.appliedEffects.filter(id => id !== preset) : root.appliedEffects.concat([preset])
                        root.apply({audioEffects: effects})
                    }
                }
            }
        }
    }
    ActionButton {
        objectName: "audioFxPlayback"
        text: media.playing ? "暂停播放" : "从片段开头播放"
        Layout.fillWidth: true
        enabled: !!root.clip.id && !root.clip.disabled
        onClicked: {
            if (!media.playing) media.seek(root.clip.startMs)
            media.playPause()
        }
    }

}
