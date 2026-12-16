import QtQuick

// Keep opened, focus and dismissal synchronous. Only the painted opacity
// animates, so a second click can reopen the popup during its first frame.
NumberAnimation {
    id: motion
    property: "opacity"
    from: 0
    to: 1
    duration: Theme.menuMotionMs
    easing.type: Easing.OutQuad
    property Connections lifecycle: Connections {
        target: motion.target
        function onAboutToShow() {
            if (!Theme.reduceMotion) motion.restart()
        }
        function onClosed() {
            motion.stop()
            motion.target.opacity = 1
        }
    }
}
