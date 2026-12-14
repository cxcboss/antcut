// Input keeps its own requested position. A paused composition is valid on
// Windows only once the host has produced that frame; this is not a swap receipt.
function pausedTimeline(player) {
    return Qt.platform.os === "windows" && !player.playing && player.durationMs > 0
}

function pausedPosition(player) {
    return pausedTimeline(player) ? (player.pausedFramePositionMs ?? -1) : -1
}

function awaiting(player, shownMs) {
    if (shownMs < 0) return true
    const requested = Math.min(player.positionMs, player.durationMs - 1)
    // Scrub frames are quantized. A parked seek will be validated against
    // the unquantized target when the user releases.
    if (player.scrubbing) return player.hoverPositionMs < 0
    if (player.hoverPositionMs >= 0) return false
    return shownMs !== requested
}

function waitingText() {
    return "画面待更新"
}

function presentation(time, total, showWaiting) {
    return time + " / " + total + (showWaiting ? " · " + waitingText() : "")
}
