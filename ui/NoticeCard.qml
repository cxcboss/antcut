import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    property string message: ""
    property string tone: "info"
    property int noticeId: 0
    property int topOffset: 52
    readonly property alias contentItem: body
    signal closeRequested(string message, string tone)

    visible: false
    z: 80
    width: Math.min(338, Math.max(0, (parent?.width ?? 0) - 24))
    height: body.implicitHeight + 16
    x: (parent?.width ?? 0) - width - 12
    y: topOffset
    radius: 10
    color: Theme.raised
    border.color: Theme.strongLine

    function present(text, kind, duration) {
        if (!text || !text.trim()) return 0
        message = text
        tone = kind
        noticeId += 1
        visible = true
        expiry.interval = duration
        expiry.restart()
        return noticeId
    }
    function dismiss(id) {
        if (id && id !== noticeId) return
        expiry.stop()
        visible = false
        message = ""
    }
    Timer { id: expiry; onTriggered: root.dismiss() }
    RowLayout {
        id: body
        anchors.fill: parent
        anchors.margins: 8
        anchors.leftMargin: 12
        spacing: 9
        Rectangle {
            Layout.preferredWidth: 7
            Layout.preferredHeight: 7
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 10
            radius: 4
            color: root.tone === "error" ? Theme.danger : Theme.accent
        }
        LabelText {
            Layout.fillWidth: true
            Layout.topMargin: 3
            Layout.bottomMargin: 3
            text: root.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 6
            color: Theme.text
            font.pixelSize: 13
        }
        ActionButton {
            objectName: "dismissNotification"
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
            Layout.alignment: Qt.AlignTop
            plain: true
            focusPolicy: Qt.TabFocus
            Accessible.name: "关闭通知"
            contentItem: LabelText {
                text: "×"
                horizontalAlignment: Text.AlignHCenter
                color: Theme.secondary
                font.pixelSize: 19
            }
            onClicked: {
                const message = root.message
                const tone = root.tone
                root.dismiss()
                root.closeRequested(message, tone)
            }
        }
    }
}
