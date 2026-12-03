import QtQuick

// A field change is presented from the values saved in the edit journal. Controls never
// receive an intermediate edit while the indicator travels or a slider changes position.
ResultFlight {
    id: root
    required property var editor
    required property var inspectorView
    required property var timelineView
    property var stillApplies: null
    readonly property var descriptors: ({
        scaleX: ["水平缩放", "scaleX", "%", 1], scaleY: ["垂直缩放", "scaleY", "%", 1],
        positionX: ["位置 X", "positionX", "px", 0], positionY: ["位置 Y", "positionY", "px", 0],
        rotation: ["旋转", "rotation", "°", 0], opacity: ["不透明度", "opacity", "%", 1],
        flipX: ["水平镜像", "flipX", "switch", false], volume: ["音量", "volumeDb", "dB", 1],
        audioFadeInMs: ["淡入", "audioFadeInMs", "s", 0], audioFadeOutMs: ["淡出", "audioFadeOutMs", "s", 0],
        audioTimbre: ["音色", "audioPreset-", "preset", "original"], audioEffects: ["声音效果", "audioPreset-", "effects", []],
        fontSize: ["字号", "captionFontSize", "px", Math.max(14, Math.round(Math.min(studio.project.width || 0, studio.project.height || 0) * .048))],
        color: ["字色", "captionColor-", "color", "#ffffff"], bold: ["加粗", "captionBold", "switch", true],
        fontFamily: ["字体", "captionFontFamily", "family", "system"], italic: ["斜体", "captionItalic", "switch", false],
        underline: ["下划线", "captionUnderline", "switch", false], letterSpacing: ["字间距", "caption-letterSpacing", "px", 0],
        lineSpacing: ["行间距", "caption-lineSpacing", "px", 0], horizontalAlign: ["水平对齐","captionAlign-", "align", "center"],
        outlineEnabled: ["描边", "captionOutline", "switch", false],
        outlineColor: ["描边颜色", "captionOutlineColor", "color", "#000000"],
        outlineWidth: ["描边粗细", "captionOutlineWidth", "px", 3],
        backplateColor: ["底板颜色", "captionBackplateColor", "color", "#000000"],
        backplateOpacity: ["底板不透明度", "captionBackplateOpacity", "%", 160 / 255],
        backplate: ["底板", "captionBackplate", "switch", true], verticalAlign: ["字幕位置", "captionPosition-", "align", "bottom"],
        text: ["字幕文字", "captionInlineText", "text", ""], startMs: ["起点", "caption-startMs", "s", 0],
        durationMs: ["时长", "caption-durationMs", "s", 0], speed: ["速度", "speed", "×", 1]
    })
    function descriptor(key) {
        if (descriptors[key]) return descriptors[key]
        for (const group of inspectorView.adjustmentGroups)
            for (const control of group.controls)
                if (control[1] === key) return [control[0], "grade-" + key, "", 0]
        return null
    }
    function format(n, spec) {
        switch (spec[2]) {
        case "%": return Math.round(n * 100) + "%"
        case "dB": return n <= 0 ? "静音" : Number((20 * Math.log10(n)).toFixed(1)) + " dB"
        case "s": return Number((n / 1000).toFixed(3)) + " s"
        case "switch": return n ? "开" : "关"
        case "align": return ({top:"上", center:"中", bottom:"下", left:"左", right:"右"})[n]
        case "family": return n === "system" ? "系统默认" : String(n)
        case "text": return "“" + String(n).replace(/\s+/g, " ").slice(0, 12) + "”"
        case "color": return ({"#ffffff":"白色", "#000000":"黑色", "#ffe063":"黄色"})[n] || n
        case "preset": return inspectorView.audioPresets.timbres.find(row => row[0] === n)?.[1] || n
        case "effects": return n.map(id => inspectorView.audioPresets.effects.find(row => row[0] === id)?.[1] || id).join("、") || "无"
        default: return n + spec[2]
        }
    }
    function present(pid, operation, clip, fields, assistant, assistantAnchor) {
        const changes = []
        for (const key of Object.keys(fields)) {
            if (operation === "setSpeed" && key !== "speed") continue
            const spec = descriptor(key)
            if (!spec) continue
            let fallback = spec[3]
            if (key === "audioFadeInMs") fallback = clip.fadeInMs ?? 0
            if (key === "audioFadeOutMs") fallback = clip.fadeOutMs ?? 0
            const legacy = fields["look." + key]?.before
            if (legacy !== undefined && legacy !== null)
                fallback = key === "brightness" ? Math.round(legacy * 100 / .3)
                         : key === "contrast" ? Math.round((legacy - 1) * 200)
                         : key === "saturation" ? Math.round((legacy - 1) * 100) : fallback
            let from = format(fields[key].before ?? fallback, spec), to = format(fields[key].after ?? fallback, spec)
            if (key === "text" && from === to && fields[key].before !== fields[key].after) {
                const before = fields[key].before || "", after = fields[key].after || ""
                let index = 0
                while (index < before.length && index < after.length && before[index] === after[index]) ++index
                const start = Math.max(0, index - 3)
                from = format(before.slice(start), spec)
                to = format(after.slice(start), spec)
            }
            if (from !== to) changes.push({key:key, spec:spec, from:from, to:to})
        }
        if (!changes.length) return
        const first = changes[0], key = first.key
        const uniform = changes.length === 2 && key === "scaleX" && changes[1].key === "scaleY" &&
                        first.from === changes[1].from && first.to === changes[1].to
        const title = uniform ? "缩放" : first.spec[0]
        const brief = uniform ? title + " " + first.from + " → " + first.to :
            changes.map(c => c.spec[0] + " " + c.from + " → " + c.to).join("、")
        const saved = changes.map(c => JSON.stringify(clip[c.key]))
        stillApplies = () => {
            const current = editor.clipById(clip.id)
            return editor.canShowEdit && studio.project.id === pid && !!current &&
                   changes.every((c, i) => JSON.stringify(current[c.key]) === saved[i])
        }
        if (assistant) inspectorView.showPropertyPage(operation, key)
        let control = first.spec[1]
        if (key === "audioEffects") {
            const prior = fields[key].before || [], next = fields[key].after || []
            control += next.find(id => !prior.includes(id)) || prior.find(id => !next.includes(id)) || ""
        } else if (control.endsWith("-")) control += fields[key].after ?? first.spec[3]
        let field = inspectorView.clipId === clip.id ? inspectorView.visibleControl(control) : null
        if (!field && key === "color" && inspectorView.clipId === clip.id)
            field = inspectorView.visibleControl("captionCustomColor")
        const source = bounds(field) ? field : (assistant ? assistantAnchor : null)
        const block = timelineView.clipItem(clip.id)
        const visibleTarget = bounds(block)
        startFrom(visibleTarget ? source : null, visibleTarget ? block : timelineView.trackHeading(clip.track),
                  title + " " + first.to, clip.track === "subtitle" ? "editCc" : "editTune1")
        const name = clip.text || editor.host.assetFor(clip.assetId).name || "片段"
        editor.showNotice(String(name).replace(/\s+/g, " ").slice(0, 14) + " · " + brief, clip.startMs, stillApplies)
    }
}
