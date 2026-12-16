import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Ant.Media 1.0
import "PreviewTime.js" as PreviewTime

FocusScope {
    id: root
    signal closeRequested()
    property bool controlsShown: false

    function revealControls() {
        if (!visible) return
        controlsShown = true
        idle.restart()
    }
    function hideControls() {
        idle.stop()
        controlsShown = false
    }
    onVisibleChanged: hideControls()
    Keys.onEscapePressed: {
        hideControls()
        closeRequested()
    }
    Connections {
        target: root.Window.window
        function onActiveChanged() {
            if (!root.Window.window.active) root.hideControls()
        }
    }
    Timer {
        id: idle
        interval: 800
        onTriggered: {
            if (progress.pressed || barHover.hovered) restart()
            else root.hideControls()
        }
    }
    Rectangle {
        anchors.fill: parent
        color: Theme.previewFullscreenCanvas
        PreviewSurface {
            anchors.fill: parent
            engine: root.visible ? media : null
        }
    }
    MouseArea {
        id: videoArea
        anchors.fill: parent
        hoverEnabled: true
        onPositionChanged: root.revealControls()
        onClicked: root.revealControls()
        onDoubleClicked: {
            root.hideControls()
            root.closeRequested()
        }
        onExited: if (!barHover.hovered && !progress.pressed) idle.restart()
    }
    Rectangle {
        id: bar
        objectName: "fullscreenControls"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.previewControlsBottomMargin
        width: Math.min(parent.width - 2 * Theme.previewControlsOuterMargin, Theme.previewControlsMaximumWidth)
        height: Theme.previewControlsHeight
        radius: Theme.previewControlsRadius
        color: Theme.previewFullscreenChrome
        border.color: Theme.previewFullscreenBorder
        opacity: root.controlsShown ? 1 : 0
        visible: opacity > 0 || root.controlsShown
        enabled: root.controlsShown
        Behavior on opacity {
            enabled: root.visible && !Theme.reduceMotion
            NumberAnimation { duration: Theme.menuMotionMs; easing.type: Easing.OutQuad }
        }
        HoverHandler { id: barHover; onHoveredChanged: if (!hovered && !progress.pressed) idle.restart() }
        MouseArea { anchors.fill: parent }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.previewControlsInset
            anchors.rightMargin: Theme.previewControlsEndInset
            spacing: Theme.previewControlsGap
            ActionButton {
                id: playControl
                objectName: "fullscreenPlay"
                Layout.minimumWidth: Theme.controlSm
                Layout.preferredWidth: Theme.controlSm
                Layout.maximumWidth: Theme.controlSm
                Layout.preferredHeight: Theme.controlSm
                Accessible.name: media.playing ? "暂停" : "播放"
                glyph: media.playing ? "editPause" : "editPlay"
                darkOverlay: true
                plain: true
                enabled: media.durationMs > 0
                onClicked: media.playPause()
                // Local cursor feedback; do not allocate extra handlers
                // for every shared ActionButton across the workspace.
                HoverHandler {
                    cursorShape: playControl.enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                }
            }
            LabelText {
                objectName: "fullscreenFrameStatus"
                readonly property bool tracked: root.visible && PreviewTime.pausedTimeline(media)
                readonly property real frameMs: tracked ? PreviewTime.pausedPosition(media) : -1
                readonly property bool awaitingFrame: tracked && PreviewTime.awaiting(media, frameMs)
                visible: Qt.platform.os === "windows" && media.durationMs > 0
                Layout.minimumWidth: implicitWidth
                color: Theme.previewControlInk
                font.pixelSize: 12
                text: PreviewTime.waitingText()
                // Reserve the same slider geometry throughout a press.
                opacity: awaitingFrame ? 1 : 0
                Accessible.ignored: !awaitingFrame
            }
            AntSlider {
                id: progress
                darkOverlay: true
                objectName: "fullscreenProgress"
                Layout.fillWidth: true
                implicitHeight: Theme.controlSm
                Accessible.name: "全屏播放进度"
                from: 0
                to: Math.max(1, media.durationMs)
                value: media.positionMs
                onMoved: media.scrubTo(value)
                onPressedChanged: {
                    if (pressed) media.beginScrub()
                    else {
                        media.endScrub()
                        idle.restart()
                    }
                }
            }
        }
    }
}
