import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool chat: false
    signal applied()
    objectName: "tailTrimPanel"
    required property real durationMs
    property var proposal: null
    property int shortenMs: 500
    spacing: 8
    function reset() {
        if (proposal) studio.cancelTailTrim(proposal.token)
        proposal = null
    }
    function range(start) {
        const seconds = ms => (ms / 1000).toFixed(3)
        return seconds(start) + "–" + seconds(start + proposal.before) + " → " +
               seconds(start) + "–" + seconds(start + proposal.after) + " 秒"
    }
    onVisibleChanged: if (!chat && !visible && proposal) reset()
    Connections {
        target: studio
        function onTailPreviewReset() { root.proposal = null }
        function onProjectChanged() { root.reset() }
        function onSelectionChanged() { root.reset() }
        function onBusyChanged() { root.reset() }
    }
    RowLayout {
        visible: !root.chat && !root.proposal
        Layout.fillWidth: true
        LabelText { text: "缩短尾部"; Layout.fillWidth: true }
        InspectorNumber {
            label: "缩短尾部（秒）"
            minimum: .001; maximum: 86400; decimals: 3; increment: .1; suffix: "s"
            amount: root.shortenMs / 1000
            onEdited: n => root.shortenMs = Math.round(n * 1000)
        }
    }
    ActionButton {
        objectName: root.chat ? "" : "previewTailTrim"
        visible: !root.chat && !root.proposal
        enabled: !studio.editBlocked && root.shortenMs < root.durationMs
        text: "预览修剪"
        onClicked: {
            const p = studio.previewTailTrim(root.shortenMs)
            root.proposal = p.token ? p : null
        }
    }
    LabelText {
        visible: root.chat && !!root.proposal
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: root.proposal && root.chat ? "主轨第 " + root.proposal.ordinal + " 个镜头 · 本地预览" : ""
    }
    Repeater {
        model: root.proposal ? ["时间线", "原片"] : []
        LabelText {
            required property int index
            required property string modelData
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: root.proposal ? modelData + "  " + root.range(index ? root.proposal.source : root.proposal.start) : ""
        }
    }
    RowLayout {
        visible: !!root.proposal
        ActionButton {
            objectName: root.chat ? "applyChatTailTrim" : "applyTailTrim"
            text: "应用修剪"
            primary: true
            onClicked: {
                const token = root.proposal.token
                root.proposal = null
                if (studio.applyTailTrim(token)) root.applied()
            }
        }
        ActionButton { objectName: root.chat ? "cancelChatTailTrim" : "cancelTailTrim"; text: "取消"; onClicked: root.reset() }
    }
}
