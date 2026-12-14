// Read-only presentation of an isolated proposal. No editing operations here.
.pragma library

function present(v) { return v !== undefined && v !== null }
function time(ms) {
    if (!present(ms)) return "—"
    const n = Math.max(0, Math.round(Number(ms)))
    if (!Number.isFinite(n)) return "—"
    return Math.floor(n / 60000) + ":" + String(Math.floor(n / 1000) % 60).padStart(2, "0") +
           "." + String(n % 1000).padStart(3, "0")
}
function range(start, duration) {
    if (!present(start) || !present(duration)) return "—"
    return time(start) + "–" + time(Number(start) + Number(duration))
}
function trackName(track) {
    return ({ video: "视频", audio: "音频", subtitle: "字幕", sticker: "贴纸", effect: "特效" })[track] || String(track || "")
}
function targetLabel(c) {
    const track = trackName(c.track) || "片段"
    const ordinal = c.trackOrdinal
    // The host omits the ordinal when two clips are ambiguous. Never infer a
    // number from the list position or use an id as a user-visible file name.
    const lane = Number.isInteger(ordinal) && ordinal > 0 ? track + " " + ordinal : track
    const name = typeof c.displayName === "string" && c.displayName.trim().length ? c.displayName : ""
    return name ? lane + " · " + name : lane
}
function operationLabel(c) {
    return String(c.label || c.operation || "")
}
function timing(c) {
    return range(c.beforeStartMs, c.beforeDurationMs) + " → " + range(c.afterStartMs, c.afterDurationMs)
}
function displayValue(v) {
    return present(v) ? (String(v).length ? String(v) : "（空）") : "—"
}
function details(c) {
    let lines = [operationLabel(c), "之前  " + range(c.beforeStartMs, c.beforeDurationMs),
                 "之后  " + range(c.afterStartMs, c.afterDurationMs)]
    if ((present(c.beforeInMs) || present(c.afterInMs)) && c.beforeInMs !== c.afterInMs)
        lines.push("素材  " + range(c.beforeInMs, c.beforeDurationMs) + " → " +
                   range(c.afterInMs, c.afterDurationMs))
    const fields = [["Text", "字幕"], ["Volume", "音量"], ["FadeInMs", "淡入(ms)"], ["FadeOutMs", "淡出(ms)"]]
    for (const f of fields) {
        const before = c["before" + f[0]], after = c["after" + f[0]]
        if ((present(before) || present(after)) && before !== after)
            lines.push(f[1] + "  " + displayValue(before) + " → " + displayValue(after))
    }
    return lines.filter(Boolean).join("\n")
}
function stateTitle(p) {
    const state = ({pending: "待应用", verifying: "验证中", stale: "已过期"})[p.state] || "不可用"
    return state + " · " + Number(p.changeCount ?? (p.changes || []).length) + "处修改"
}
