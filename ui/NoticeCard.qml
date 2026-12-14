import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    property string message: ""
    property string tone: "info"
    property int noticeId: 0
    // Keep diagnostics pending while a modal owns interaction. Never place an
    // interactive notification over necessary controls in a modal dialog.
    property bool suspended: false
    property bool presented: false
    property int remainingMs: 0
    property double expiryAt: 0
    property int topOffset: Theme.noticeTopClearance
    readonly property alias contentItem: body
    signal closeRequested(string message, string tone)

    visible: presented && !suspended
    z: Theme.noticeLayer
    width: Math.min(338, Math.max(0, (parent?.width ?? 0) - 24))
    height: body.implicitHeight + 16
    x: (parent?.width ?? 0) - width - 12
    y: topOffset
    radius: 10
    color: Theme.raised
    border.color: Theme.strongLine

    function resumeCountdown() {
        if (!presented || suspended) return
        expiry.interval = Math.max(1, remainingMs)
        expiryAt = Date.now() + expiry.interval
        expiry.restart()
    }
    onSuspendedChanged: {
        if (!presented) return
        if (suspended) {
            if (expiry.running) remainingMs = Math.max(1, expiryAt - Date.now())
            expiry.stop()
        } else {
            resumeCountdown()
        }
    }
    function present(text, kind, duration) {
        if (!text || !text.trim()) return 0
        // Preserve a still-pending error until it can be read/copied.
        if (suspended && presented && tone === "error" && kind !== "error")
            return noticeId
        expiry.stop()
        message = text
        tone = kind
        noticeId += 1
        remainingMs = duration
        presented = true
        resumeCountdown()
        return noticeId
    }
    function dismiss(id) {
        if (id && id !== noticeId) return
        expiry.stop()
        presented = false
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
        AntReadOnlyText {
            objectName: "notificationText"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            text: root.message
            maximumHeight: 72
            minimumHeight: 18
            color: Theme.text
            font.pixelSize: 13
        }
        ActionButton {
            objectName: "dismissNotification"
            Layout.preferredWidth: Theme.controlSm
            Layout.preferredHeight: Theme.controlSm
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
