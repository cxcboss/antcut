import QtQuick

Canvas {
    id: plot
    property var peaks: []
    property real startFraction: 0
    property real endFraction: 1
    property real gain: 1
    property color ink: (Theme.dark ? "#8ed3b8" : "#447e6c")
    visible: peaks.length > 0
    onInkChanged: requestPaint()
    onPeaksChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onStartFractionChanged: requestPaint()
    onEndFractionChanged: requestPaint()
    onGainChanged: requestPaint()
    onPaint: {
        const context = getContext("2d")
        context.clearRect(0, 0, width, height)
        if (!peaks.length || width <= 0 || height <= 0)
            return
        const first = Math.max(0, Math.min(peaks.length - 1, Math.floor(startFraction * peaks.length)))
        const last = Math.min(peaks.length, Math.max(first + 1, Math.ceil(endFraction * peaks.length)))
        const bins = Math.min(Math.max(1, Math.floor(width / 2.4)), last - first)
        const step = width / bins
        context.fillStyle = ink
        for (let i = 0; i < bins; ++i) {
            const lo = first + Math.floor(i * (last - first) / bins)
            const hi = first + Math.floor((i + 1) * (last - first) / bins)
            let peak = 0
            for (let j = lo; j < Math.max(lo + 1, hi); ++j)
                peak = Math.max(peak, Math.min(1, Math.abs(Number(peaks[j]) || 0)))
            const amplitude = gain <= 0 ? 0 : Math.max(1, Math.min(1, peak * gain) * height)
            context.fillRect(i * step, (height - amplitude) / 2, Math.max(1, step * 0.7), amplitude)
        }
    }
}
