import QtQuick
import Ant.Media 1.0

Item {
    id: root
    required property var sticker
    required property real positionMs
    readonly property real baseX: sticker.stickerX ?? .5
    readonly property real baseY: sticker.stickerY ?? .5
    readonly property real baseScale: sticker.stickerScale ?? 1
    readonly property real baseAngle: sticker.stickerRotation ?? 0
    property real nextX
    property real nextY
    property real nextScale
    property real nextAngle
    property point origin
    property string gesture: ""
    property string gestureClipId: ""
    readonly property bool adjusting: gesture !== ""
    readonly property real centerX: (adjusting ? nextX : baseX) * width
    readonly property real centerY: (adjusting ? nextY : baseY) * height
    readonly property real angle: adjusting ? nextAngle : baseAngle
    readonly property real side: Math.max(18, Math.min(width, height) * .26 * (adjusting ? nextScale : baseScale))

    function begin(mode, point) {
        nextX = baseX
        nextY = baseY
        nextScale = baseScale
        nextAngle = baseAngle
        origin = point
        gestureClipId = sticker.id
        gesture = mode
        forceActiveFocus(Qt.MouseFocusReason)
    }
    function updateGesture(point) {
        if (gesture === "move") {
            nextX = Math.max(0, Math.min(1, baseX + (point.x - origin.x) / width))
            nextY = Math.max(0, Math.min(1, baseY + (point.y - origin.y) / height))
        } else if (gesture === "scale") {
            const before = Math.hypot(origin.x - centerX, origin.y - centerY)
            const after = Math.hypot(point.x - centerX, point.y - centerY)
            if (before > 0)
                nextScale = Math.max(.1, Math.min(4, baseScale * after / before))
        } else if (gesture === "rotate") {
            const before = Math.atan2(origin.y - centerY, origin.x - centerX)
            const after = Math.atan2(point.y - centerY, point.x - centerX)
            const degrees = baseAngle + (after - before) * 180 / Math.PI
            nextAngle = ((degrees + 540) % 360) - 180
        }
    }
    function finish() {
        if (!adjusting) return
        const fields = {clipId: sticker.id}
        if (gesture === "move" && (nextX !== baseX || nextY !== baseY)) {
            fields.stickerX = nextX
            fields.stickerY = nextY
        } else if (gesture === "scale" && nextScale !== baseScale) {
            fields.stickerScale = nextScale
        } else if (gesture === "rotate" && nextAngle !== baseAngle) {
            fields.stickerRotation = nextAngle
        }
        gesture = ""
        if (Object.keys(fields).length > 1) studio.perform("setSticker", fields)
    }
    onVisibleChanged: if (!visible) gesture = ""
    onStickerChanged: if (adjusting && sticker.id !== gestureClipId) gesture = ""
    onBaseXChanged: if (adjusting) gesture = ""
    onBaseYChanged: if (adjusting) gesture = ""
    onBaseScaleChanged: if (adjusting) gesture = ""
    onBaseAngleChanged: if (adjusting) gesture = ""
    Keys.onEscapePressed: event => {
        if (!adjusting) { event.accepted = false; return }
        gesture = ""
    }

    StickerArt {
        anchors.fill: parent
        visible: root.adjusting
        opacity: .76
        thumbnail: false
        elapsedMs: Math.max(0, root.positionMs - (root.sticker.startMs ?? 0))
        sticker: root.adjusting ? Object.assign({}, root.sticker, {
            stickerX: root.nextX, stickerY: root.nextY,
            stickerScale: root.nextScale, stickerRotation: root.nextAngle
        }) : ({})
    }
    StickerArt {
        id: metrics
        visible: false
        sticker: root.sticker
    }
    Rectangle {
        id: guide
        x: root.centerX - width / 2
        y: root.centerY - height / 2
        width: root.side * metrics.contentSize.width / 100
        height: root.side * metrics.contentSize.height / 100
        rotation: root.angle
        color: "transparent"
        border.color: Theme.focus
        border.width: 1
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            color: "transparent"
            border.color: "#c0ffffff"
        }
        GestureArea {
            objectName: "stickerMoveHandle"
            anchors.fill: parent
            mode: "move"
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
        Handle {
            objectName: "stickerScaleHandle"
            x: parent.width - width / 2
            y: parent.height - height / 2
            mode: "scale"
            cursor: Qt.SizeFDiagCursor
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -14
            width: 1; height: 14
            color: Theme.focus
        }
        Handle {
            objectName: "stickerRotationHandle"
            anchors.horizontalCenter: parent.horizontalCenter
            y: -14 - height / 2
            mode: "rotate"
            cursor: Qt.CrossCursor
        }
    }
    component GestureArea: MouseArea {
        required property string mode
        preventStealing: true
        onPressed: mouse => root.begin(mode, mapToItem(root, mouse.x, mouse.y))
        onPositionChanged: mouse => {
            if (pressed && root.adjusting) root.updateGesture(mapToItem(root, mouse.x, mouse.y))
        }
        onReleased: mouse => {
            if (root.adjusting) root.updateGesture(mapToItem(root, mouse.x, mouse.y))
            root.finish()
        }
        onCanceled: root.gesture = ""
    }
    component Handle: Rectangle {
        required property string mode
        required property int cursor
        width: 10
        height: 10
        radius: 5
        color: Theme.raised
        border.color: Theme.focus
        GestureArea {
            anchors.fill: parent
            anchors.margins: -5
            mode: parent.mode
            cursorShape: parent.cursor
        }
    }
}
