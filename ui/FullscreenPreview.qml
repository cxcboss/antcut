import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Ant.Media 1.0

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
        color: "#08090b"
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
        anchors.bottomMargin: 24
        width: Math.min(parent.width - 32, 540)
        height: 47
        radius: 14
        color: "#df181b20"
        border.color: "#70ffffff"
        visible: root.controlsShown
        HoverHandler { id: barHover; onHoveredChanged: if (!hovered && !progress.pressed) idle.restart() }
        MouseArea { anchors.fill: parent }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 14
            spacing: 7
            AbstractButton {
                objectName: "fullscreenPlay"
                Layout.preferredWidth: 34
                Layout.preferredHeight: 32
                Accessible.name: media.playing ? "暂停" : "播放"
                hoverEnabled: true
                enabled: media.durationMs > 0
                onClicked: media.playPause()
                background: Rectangle {
                    radius: 7
                    color: parent.down ? "#45ffffff" : parent.hovered ? "#25ffffff" : "transparent"
                    border.color: parent.visualFocus ? "#ffffff" : "transparent"
                }
                contentItem: Item {
                    ThemedIcon {
                        anchors.centerIn: parent
                        visible: !media.playing
                        width: 15
                        height: 15
                        color: "#ffffff"
                        source: "icons/editPlay.svg"
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: media.playing
                        text: "Ⅱ"
                        color: "#ffffff"
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                }
            }
            AntSlider {
                id: progress
                darkOverlay: true
                objectName: "fullscreenProgress"
                Layout.fillWidth: true
                implicitHeight: 30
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
