import Foundation

let optionalEditorFields: [String: [String]] = [
  "export": ["startMs", "endMs", "name"],
  "resize": ["fps"],
  "addLibraryAudio": ["query", "audioId", "durationMs", "volumeDb"],
  "setTransition": ["atMs", "rightClipId", "durationMs", "motion"],
  "createMotionGraphic": ["atMs", "durationMs", "clipId"],
  "createGraphic": ["stickerX", "stickerY", "stickerMotion","stickerMotionMs","stickerScale", "stickerColor", "stickerTextColor", "stickerTextOpacity", "stickerBackgroundColor", "stickerBackgroundOpacity", "stickerOpacity"],
  "generateSound": ["durationMs", "volumeDb", "intensity"], "cleanSpeech": ["removeFillers"],
  "unifyPicture": ["mode"], "autoMixAudio": ["prioritizeDialogue"],
  "setAdjustments": ["temperature", "tint", "saturation", "brightness", "contrast", "highlights", "shadows",
                     "whites", "blacks", "sharpness", "vignette"],
  "setTransform": ["scaleX", "scaleY", "positionX", "positionY", "rotation", "flipX", "opacity"],
  "separateVocals": ["keep"],
  "setAudioEffects": ["audioTimbre", "audioEffects"],
  "volume": ["volume", "volumeDb"], "setAudioFade": ["audioFadeInMs", "audioFadeOutMs"],
  "removeClips": ["ripple"], "setTrackEnabled": ["videoLane"], "setWorkRange": ["inMs", "outMs", "clear"],
  "saveStyle": ["id", "name", "writing", "pace", "voice", "voicePreset", "systemVoice", "ttsConnectionId"],
  "setLook": ["preset", "brightness", "contrast", "saturation"],
  "setFade": ["fadeInMs", "fadeOutMs"], "moveProject": ["projectId"], "favorite": ["projectId"],
  "setStyleDimensions": ["writingStyleId", "paceStyleId", "voiceStyleId"],
  "readClip": ["voicePreset", "styleId", "sourceVoice"], "addClip": ["startMs", "inMs", "durationMs", "volume"],
  "addSticker": ["stickerText", "stickerColor", "stickerTextColor", "stickerTextOpacity", "stickerBackgroundColor", "stickerBackgroundOpacity", "stickerOpacity", "stickerX", "stickerY", "stickerWidth","stickerHeight","stickerPadding","stickerFontSize","stickerRadius","stickerMotion","stickerMotionMs","stickerScale", "stickerRotation"],
  "setSticker": ["startMs", "durationMs", "stickerText", "stickerColor", "stickerTextColor", "stickerTextOpacity", "stickerBackgroundColor", "stickerBackgroundOpacity", "stickerOpacity", "stickerX", "stickerY", "stickerWidth","stickerHeight","stickerPadding","stickerFontSize","stickerRadius","stickerMotion","stickerMotionMs","stickerScale", "stickerRotation", "graphic", "graphicPatch", "graphicPoint"],
  "narrate": ["caption", "captionLines", "replaceVoiceClipIds", "rateWPM", "voicePreset", "sourceVoice", "fontSize", "color", "verticalAlign", "bold", "backplate", "backplateColor", "backplateOpacity", "outlineEnabled", "outlineColor", "outlineWidth", "outlineJoin"],
  "subtitle": ["clipId", "startMs", "durationMs", "text", "fontSize", "color", "bold", "verticalAlign", "backplate", "fontFamily", "italic", "underline", "letterSpacing", "lineSpacing", "horizontalAlign", "backplateColor", "backplateOpacity", "outlineEnabled", "outlineColor", "outlineWidth", "outlineJoin"],
]
func workspaceCommands(_ text: String, _ r: Obj) -> [Obj] {
  let library = r["library"] as? Obj ?? [:]
  let project = r["project"] as? Obj ?? [:]
  let actions: [(String, String)] = [
    ("撤销(?:整轮|这轮|本轮|上一轮|这一轮)|撤回(?:本轮|整轮)", "undoRound"), ("撤销|撤回", "undo"), ("重做|重新执行上一步", "redo"),
    ("(?:列出|查看|显示|有哪些|看看|打开).{0,5}(?:项目列表|全部项目|所有项目)|有哪些项目", "listProjects"),
    ("(?:查看|显示|看看|打开|列出).{0,5}(?:操作历史|编辑历史|修改记录|历史)", "history"),
    ("(?:列出|查看|显示|看看|有哪些).{0,5}风格", "listStyles"),
    ("(?:列出|查看|显示|看看|有哪些).{0,5}(?:素材目录|来源目录)", "listSources"),
    ("(?:列出|查看|显示|看看|有哪些).{0,5}记忆", "listMemory"),
    ("(?:列出|查看|显示|看看|有哪些).{0,5}(?:模型连接|连接)", "listConnections"),
    ("(?:查看|统计|看看|查询|显示).{0,6}(?:用量|消耗|token)", "usage"),
  ]
  var results = [Obj]()
  let clean = CharacterSet(charactersIn: " ：:「」『』“”《》\"。！")
  for clause in text.components(separatedBy: CharacterSet(charactersIn: "，,；;\n")) {
    let p = clause.trimmingCharacters(in: .whitespacesAndNewlines)
    if p.isEmpty { continue }
    if let appearance = extract(p, #"^(?:请|帮我|麻烦)?(?:把|将)?(?:软件|应用|界面|外观|显示模式|剪辑蚁)?(?:切换成|切换到|切换为|切到|调到|改成|改为|设为|设置为|启用|打开|使用)?(跟随系统|自动深色模式|深色模式|暗色模式|浅色模式)[。！!]?$"#) {
      let mode = ["跟随系统": "system", "自动深色模式": "system", "浅色模式": "light"][appearance] ?? "dark"
      results.append(["type": "setAppearance", "mode": mode])
      continue
    }
    if let cmd = protectedAssetCommand(p, r) ?? localManagerCommand(p, r, library) {
      results.append(cmd)
      continue
    }
    if let action = actions.first(where: {
      p.range(of: $0.0, options: [.regularExpression, .caseInsensitive]) != nil
    }) {
      results.append(["type": action.1])
      continue
    }
    let projects = library["projects"] as? [Obj] ?? []
    let folders = library["folders"] as? [Obj] ?? []
    func named(_ array: [Obj]) -> Obj? {
      array.filter { !str($0, "name").isEmpty && p.contains(str($0, "name")) }.max {
        str($0, "name").count < str($1, "name").count
      }
    }
    if let name = extract(p, #"(?:新建|创建)(?:一个|个)?(?:项目(?!文件夹)|草稿)(?:叫作?|名为|名称为)?(.*)"#) {
      results.append([
        "type": "newProject",
        "name": name.trimmingCharacters(in: clean).isEmpty
          ? "未命名草稿" : name.trimmingCharacters(in: clean),
      ])
      continue
    }
    if let name = extract(p, #"(?:新建|创建)(?:一个|个)?(?:项目)?文件夹(?:叫作?|名为|名称为)?(.+)"#) {
      results.append(["type": "addFolder", "name": name.trimmingCharacters(in: clean)])
      continue
    }
    if p.contains("收藏") {
      var c: Obj = ["type": "favorite"]
      c["projectId"] = named(projects)?["id"]
      results.append(c)
      continue
    }
    if p.contains("打开"), let dest = named(projects) {
      results.append(["type": "openProject", "projectId": str(dest, "id")])
      continue
    }
    if p.range(of: "移到|移至|移入|移动到", options: .regularExpression) != nil, let folder = named(folders)
    {
      var c: Obj = ["type": "moveProject", "folderId": str(folder, "id")]
      c["projectId"] = named(projects)?["id"]
      results.append(c)
      continue
    }
    if let q = extract(p, #"(?:搜索|查找|找找|帮我找|搜一下|找一下|找一找)\s*(.+)"#) {
      results.append(["type": "search", "query": q.trimmingCharacters(in: clean)])
      continue
    }
    if let w = extract(p, #"(\d{2,4})\s*[×xX*]\s*\d{2,4}"#),
      let h = extract(p, #"\d{2,4}\s*[×xX*]\s*(\d{2,4})"#), let width = Int(w), let height = Int(h),
      width >= 2, height >= 2, width <= 8192, height <= 8192
    {
      var canvas: Obj = ["type": "resize", "width": width, "height": height]
      if let fps = extract(p, #"(\d{1,3})\s*(?:fps|FPS|帧)"#).flatMap(Int.init) { canvas["fps"] = fps }
      results.append(canvas)
      continue
    }
    if p.range(of: "用|切换|换成|选择|设为|设置", options: .regularExpression) != nil,
      let style = named(library["styles"] as? [Obj] ?? [])
    {
      var c: Obj = ["type": "setStyleDimensions"]
      let id = str(style, "id")
      for (keyword, k) in [
        ("文案", "writingStyleId"), ("节奏", "paceStyleId"), ("语速", "paceStyleId"),
        ("音色", "voiceStyleId"),
      ] where p.contains(keyword) { c[k] = id }
      if c.count == 1 { for k in ["writingStyleId", "paceStyleId", "voiceStyleId"] { c[k] = id } }
      results.append(c)
      continue
    }
    if p.contains("时间线") || p.contains("轨道"), let asset = named(project["assets"] as? [Obj] ?? []) {
      var c: Obj = [
        "type": "addClip", "assetId": str(asset, "id"),
        "track": str(asset, "kind") == "audio" ? "audio" : "video",
      ]
      c["startMs"] = timeValue(p, #"(\d+(?:\.\d+)?)\s*秒"#)
      results.append(c)
    }
  }
  return results
}
func guidanceText(_ o: Any) -> String {
  if let line = o as? String { return line }
  guard let v = o as? Obj else { return "" }
  for k in ["text", "prompt", "content", "message"] where !str(v, k).isEmpty { return str(v, k) }
  return ""
}
func revisedQueue(_ r: Obj) -> Obj? {
  guard r["isSteering"] as? Bool == true || !(r["guidance"] as? [Any] ?? []).isEmpty,
    var queue = r["remainingCommands"] as? [Obj]
  else { return nil }
  var guides = (r["guidance"] as? [Any] ?? []).map(guidanceText).filter { !$0.isEmpty }
  if guides.isEmpty { guides = [str(r, "prompt")] }
  for g in guides {
    let captionOnly = g.range(of: "只.{0,4}字幕|仅.{0,4}字幕", options: .regularExpression) != nil
    if captionOnly {
      queue = queue.compactMap {
        var c = $0
        if str(c, "type") == "readClip" { return nil }
        if str(c, "type") == "narrate" {
          c["type"] = "subtitle"
          c.removeValue(forKey: "rateWPM")
          c.removeValue(forKey: "caption")
        }
        return c
      }
    } else if g.range(of: "(?:取消|不要|去掉|停止).{0,8}(?:旁白|配音|解说|朗读)", options: .regularExpression) != nil {
      queue = queue.compactMap {
        var c = $0
        if str(c, "type") == "readClip" { return nil }
        guard str(c, "type") == "narrate" else { return c }
        if c["caption"] as? Bool == false { return nil }
        c["type"] = "subtitle"
        c.removeValue(forKey: "caption")
        c.removeValue(forKey: "rateWPM")
        return c
      }
    }
    if g.range(of: "(?:取消|不要|去掉).{0,6}字幕", options: .regularExpression) != nil {
      queue = queue.compactMap {
        var c = $0
        let type = str(c, "type")
        if type == "subtitle" { return nil }
        if type == "narrate" { c["caption"] = false }
        return c
      }
    }
    let ending = g.range(of: "结尾|最后|末句|末尾", options: .regularExpression) != nil
    let spoken = queue.indices.filter { str(queue[$0], "type") == "narrate" }
    let rate: Int?
    if g.range(of: "(?:语速|速度|节奏|说|读).{0,7}(?:慢|缓)|慢一点|慢一些", options: .regularExpression) != nil {
      rate = 145
    } else if g.range(of: "(?:语速|速度|节奏|说|读).{0,7}快|快一点|快一些", options: .regularExpression) != nil {
      rate = 235
    } else if g.range(
      of: "(?:语速|速度|节奏).{0,7}(?:恢复|正常|改回)|改回.{0,7}(?:语速|速度)", options: .regularExpression) != nil
    {
      rate = 185
    } else {
      rate = nil
    }
    if let rate = rate {
      for i in ending ? Array(spoken.suffix(1)) : spoken { queue[i]["rateWPM"] = rate }
    }
    if ending,
      let text = extract(
        g, #"(?:最后(?:一|1)?句|末句|结尾(?:旁白|字幕)?)(?:的?(?:旁白|字幕|文案))?\s*(?:改成|换成|改为|换为|写成|说)[：: ]*(.+)"#)
    {
      let line = text.trimmingCharacters(in: CharacterSet(charactersIn: "“”「」『』\" "))
      if !line.isEmpty,
        let i = queue.lastIndex(where: { ["narrate", "subtitle"].contains(str($0, "type")) })
      {
        queue[i]["text"] = line
      }
    }
  }
  return commandReply(queue, queue.isEmpty ? "后续操作已清空。" : "已按引导更新剩余操作。")
}

func subtitleWidth(_ text: String) -> Int? {
  guard let raw = extract(text, #"(?:字幕.{0,5})?(?:每行|一行).{0,10}?([0-9一二三四五六七八九十两]{1,3})\s*(?:个)?字"#)
  else { return nil }
  let digits = ["一": 1, "二": 2, "两": 2, "三": 3, "四": 4, "五": 5, "六": 6, "七": 7, "八": 8, "九": 9]
  var count = Int(raw) ?? digits[raw] ?? 0
  if raw.contains("十") {
    let parts = raw.components(separatedBy: "十")
    count = (digits[parts.first ?? ""] ?? 1) * 10 + (digits[parts.last ?? ""] ?? 0)
  }
  return (2...50).contains(count) ? count : nil
}
func localPreferences(_ queue: [Obj], _ r: Obj, wrapping: Bool = true) -> [Obj] {
  let remembered = (r["memories"] as? [Any] ?? []).map(guidanceText)
  let cues = remembered + [str(r, "prompt")] + (r["guidance"] as? [Any] ?? []).map(guidanceText)
  let width = cues.compactMap(subtitleWidth).last
  var result = queue
  for cue in cues where !wrapping {
    if cue.range(of: "语速|速度|节奏", options: .regularExpression) != nil {
      result =
        revisedQueue(["isSteering": true, "remainingCommands": result, "guidance": [cue]])?[
          "commands"] as? [Obj] ?? result
    }
  }
  guard wrapping, let width = width else { return result }
  return result.map { command in
    var c = command
    guard
      str(c, "type") == "subtitle"
        || (str(c, "type") == "narrate" && (c["caption"] as? Bool ?? true))
    else { return c }
    let chars = Array(str(c, "text").replacingOccurrences(of: "\n", with: ""))
    if chars.count > width {
      c["text"] = stride(from: 0, to: chars.count, by: width).map {
        String(chars[$0..<min($0 + width, chars.count)])
      }.joined(separator: "\n")
    }
    return c
  }
}

func localManagerCommand(_ p: String, _ r: Obj, _ library: Obj) -> Obj? {
  if p.range(of: "(?:开启|打开|启用|关闭|停用|禁用).{0,3}自动记忆", options: .regularExpression) != nil {
    return ["type": "setAutoMemory", "enabled": !["关闭", "停用", "禁用"].contains(where: p.contains)]
  }
  if p.contains("目录") {
    let path = extract(p, #"((?:/|~/)[^「」“”"，。]+)"#).map {
      NSString(string: $0).expandingTildeInPath
    }
    if p.contains("输出") || p.contains("导出") {
      if p.contains("默认") || p.contains("恢复") { return ["type": "setOutputDirectory", "path": ""] }
      if let path = path { return ["type": "setOutputDirectory", "path": path] }
    }
    if let path = path {
      if p.contains("移除") || p.contains("删除") { return ["type": "removeSource", "path": path] }
      if p.contains("添加") || p.contains("加入") { return ["type": "addSource", "path": path] }
    }
  }
  if p.contains("连接"), p.range(of: "切换|选择|启用|设为|使用|改用", options: .regularExpression) != nil,
    let dest = (library["connections"] as? [Obj] ?? []).first(where: {
      !str($0, "name").isEmpty && p.contains(str($0, "name"))
    })
  {
    return ["type": "selectConnection", "connectionId": str(dest, "id")]
  }
  if p.contains("风格"), p.range(of: "默认|全局|激活", options: .regularExpression) != nil,
    let st = (library["styles"] as? [Obj] ?? []).first(where: {
      !str($0, "name").isEmpty && p.contains(str($0, "name"))
    })
  {
    return ["type": "selectStyle", "styleId": str(st, "id")]
  }
  if let label = extract(p, #"(?:新建|创建)(?:一个)?风格(?:叫|名为)?[ “「『]*(.+?)[ ”」』]*$"#), !label.isEmpty {
    return ["type": "saveStyle", "name": label]
  }
  if p.contains("记忆"), p.contains("删除") || p.contains("忘掉"),
    let m = (r["memories"] as? [Obj] ?? []).first(where: {
      !str($0, "text").isEmpty && p.contains(str($0, "text"))
    })
  {
    return ["type": "deleteMemory", "memoryId": str(m, "id")]
  }
  return nil
}
