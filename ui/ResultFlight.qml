import QtQuick
import QtQuick.Window

// Decorative overlay. The caller commits the change first and supplies its actual controls.
Item {
    id: flight
    anchors.fill: parent
    z: 100
    property var destination: null
    property var completion: null
    property point origin
    property point landing
    property real progress: 0
    property real haloOpacity: 0
    property real targetWidth: 0
    property real targetHeight: 0
    property string caption: ""
    property string iconName: ""
    readonly property bool travelling: travel.running
    objectName: "resultFlight"

    function bounds(item) {
        if (!item || !item.visible || item.width <= 0 || item.height <= 0 ||
            !flight.Window.window || item.Window.window !== flight.Window.window)
            return null
        const r = item.mapToItem(flight, 0, 0, item.width, item.height)
        let left = Math.max(0, r.x), top = Math.max(0, r.y)
        let right = Math.min(width, r.x + r.width), bottom = Math.min(height, r.y + r.height)
        for (let p = item.parent; p; p = p.parent) {
            if (!p.visible || p.opacity <= 0) return null
            if (!p.clip) continue
            const box = p.mapToItem(flight, 0, 0, p.width, p.height)
            left = Math.max(box.x, left); top = Math.max(box.y, top)
            right = Math.min(box.x + box.width, right); bottom = Math.min(box.y + box.height, bottom)
        }
        return right - left >= 4 && bottom - top >= 4 ? Qt.rect(left, top, right-left, bottom-top) : null
    }
    function updateLanding() {
        const r = bounds(destination)
        if (!r) return false
        landing = Qt.point(r.x + r.width / 2, r.y + r.height / 2)
        targetWidth = r.width
        targetHeight = r.height
        return true
    }
    function stop() {
        travel.stop()
        settle.stop()
        destination = null
        completion = null
        haloOpacity = 0
    }
    function arrive() {
        const cb = completion
        completion = null
        if (typeof cb === "function") cb()
        if (!updateLanding()) { stop(); return }
        haloOpacity = .85
        settle.restart()
    }
    function startFrom(sourceItem, targetItem, label, glyph, callback) {
        stop()
        destination = targetItem
        completion = callback
        caption = label || ""
        iconName = glyph || ""
        if (!updateLanding()) { arrive(); return false }
        const a = bounds(sourceItem)
        if (!a || Theme.reduceMotion) { arrive(); return false }
        origin = Qt.point(a.x + a.width / 2, a.y + a.height / 2)
        const distance = Math.hypot(landing.x - origin.x, landing.y - origin.y)
        if (distance < 20) { arrive(); return false }
        progress = 0
        travel.duration = Math.round(Math.min(740, 380 + distance * .35))
        travel.restart()
        return true
    }
    onProgressChanged: if (travelling && !updateLanding()) stop()
    onVisibleChanged: if (!visible) stop()
    Connections {
        target: Theme
        function onReduceMotionChanged() {
            if (Theme.reduceMotion && flight.travelling) { travel.stop(); flight.arrive() }
        }
    }
    NumberAnimation {
        id: travel
        target: flight; property: "progress"; from: 0; to: 1
        easing.type: Easing.InOutCubic
        onFinished: flight.arrive()
    }
    SequentialAnimation {
        id: settle
        PauseAnimation { duration: Theme.reduceMotion ? 420 : 80 }
        NumberAnimation { target: flight; property: "haloOpacity"; to: 0; duration: Theme.reduceMotion ? 0 : 320 }
        onFinished: flight.destination = null
    }
    Rectangle {
        visible: flight.destination !== null && flight.haloOpacity > 0
        x: flight.landing.x - width / 2; y: flight.landing.y - height / 2
        width: flight.targetWidth; height: flight.targetHeight
        radius: Math.min(Theme.controlRadius, height / 2)
        color: "transparent"; border.color: Theme.focus; border.width: 2
        opacity: flight.haloOpacity
    }
    Rectangle {
        id: chip
        visible: flight.travelling
        readonly property real t: flight.progress
        width: Math.min(flight.width, 182, body.implicitWidth + 20)
        height: 30
        x: Math.max(0, Math.min(flight.width-width, flight.origin.x + (flight.landing.x-flight.origin.x)*t-width/2))
        y: Math.max(0, Math.min(flight.height-height, flight.origin.y + (flight.landing.y-flight.origin.y)*t-height/2
                                         - 4*t*(1-t)*Math.min(32,Math.abs(flight.landing.x-flight.origin.x)*.12)))
        opacity: Math.min(1, .45+t*6, (1-t)*8)
        radius: Theme.controlRadius
        color: Theme.primary
        Row {
            id: body
            anchors.centerIn: parent; spacing: 6
            ThemedIcon {
                visible: !!flight.iconName
                width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter
                source: visible ? "icons/"+flight.iconName+".svg" : ""
                color: Theme.inverseText
            }
            LabelText {
                width: Math.min(implicitWidth, 136)
                anchors.verticalCenter: parent.verticalCenter
                text: flight.caption; font.pixelSize: 12; color: Theme.inverseText
            }
        }
    }
}
