import QtQuick

ThemedIcon {
    id: ring
    source: "icons/progressRing.svg"
    sourceSize: Qt.size(Theme.controlSm / 2, Theme.controlSm / 2)
    color: Theme.accent
    Accessible.ignored: true
    RotationAnimator on rotation {
        running: ring.visible && !Theme.reduceMotion
        from: 0
        to: 360
        duration: 840
        loops: Animation.Infinite
    }
}
