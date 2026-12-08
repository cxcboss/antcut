import Foundation

func timeValue(_ p: String, _ pattern: String) -> Int? {
  guard let text = extract(p, pattern), let seconds = Double(text), seconds >= 0,
    seconds <= 2_000_000
  else { return nil }
  return Int((seconds * 1000).rounded())
}
func localEdit(_ p: String, _ r: Obj, _ clips: [Obj]) -> Obj? {
  let selection = r["selection"] as? Obj ?? [:]
  let selected =
    [
      str(r, "selectedClipId"), (r["selection"] as? String) ?? "", str(selection, "clipId"),
      str(selection, "id"),
    ].first(where: { !$0.isEmpty }) ?? ""
  let targeted = clips.first(where: { str($0, "id") == selected })
  let stems = ["人声分离", "分离人声", "分离出人声", "提取人声", "仅保留人声", "只留人声", "仅保留背景声", "只留背景声", "提取伴奏"].contains(where: p.contains)
  let detach = ["分离音频", "音频分离", "音画分离", "分离原声", "提取原声"].contains(where: p.contains)
  if stems || detach {
    guard !["不要", "不用", "取消", "别分离"].contains(where: p.contains) else { return nil }
    let at = num(r, "playheadMs")
    let candidate = targeted ?? clips.first {
      str($0, "track") == "video" && num($0, "startMs") <= at && at < num($0, "startMs") + num($0, "durationMs")
    }
    guard let c = candidate, c["audioDetached"] as? Bool != true else { return nil }
    if stems && ["audio", "video", "voice"].contains(str(c, "track")) && str(c, "audioStem").isEmpty {
      let keep = ["仅保留背景声", "只留背景声", "提取伴奏"].contains(where: p.contains) ? "backing" :
        ["仅保留人声","只留人声","提取人声"].contains(where: p.contains) ? "vocals" : "both"
      return ["type": "separateVocals", "clipId": str(c, "id"), "keep": keep]
    }
    return detach && str(c, "track") == "video" ? ["type": "detachAudio", "clipId": str(c, "id")] : nil
  }
  let explicitLane: String? =
    p.contains("字幕") ? "subtitle" : p.contains("旁白") || p.contains("配音") ? "voice"
    : p.contains("音乐") || p.contains("音轨") || p.contains("音频") ? "audio" : p.contains("视频") ? "video" : nil
  let selectedAudioEdit = targeted.flatMap { localAudioEffectEdit(p, $0) }
  let selectedSpeech = targeted.flatMap { existingClipSpeech(p, r, $0) }
  let lane = explicitLane ?? (selectedAudioEdit != nil || selectedSpeech != nil ? str(targeted ?? [:], "track") : "video")
  let matches = clips.filter { str($0, "track") == lane }.sorted { num($0, "startMs") < num($1, "startMs") }
  var target =
    (p.contains("选段") || p.contains("选中") || p.contains("淡入") || p.contains("淡出"))
    ? targeted : matches.first(where: { str($0, "id") == selected })
  if target == nil {
    let digits = ["一": 1, "二": 2, "三": 3, "四": 4, "五": 5, "六": 6, "七": 7, "八": 8, "九": 9, "十": 10]
    if let ord = extract(p, #"第\s*([0-9一二三四五六七八九十]+)\s*[个段条]"#), let i = Int(ord) ?? digits[ord],
      (1...max(1, matches.count)).contains(i), !matches.isEmpty
    {
      target = matches[i - 1]
    } else if p.contains("最后") || p.contains("末尾") {
      target = matches.last
    } else if p.contains("开头") || p.contains("第一") || matches.count == 1 {
      target = matches.first
    }
  }
  if target == nil, r["playheadMs"] != nil {
    let at = num(r, "playheadMs")
    target = matches.first {
      num($0, "startMs") <= at && at < num($0, "startMs") + num($0, "durationMs")
    }
  }
  if p.contains("分割") || p.contains("切开") {
    if let at = timeValue(p, #"(\d+(?:\.\d+)?)\s*秒"#),
      let c = (target.map { [$0] } ?? matches).first(where: {
        num($0, "startMs") < at && at < num($0, "startMs") + num($0, "durationMs")
      })
    {
      return ["type": "split", "clipId": str(c, "id"), "atMs": at]
    }
  }
  guard let c = target else { return nil }
  let id = str(c, "id")
  if let edit = localAudioEffectEdit(p, c) {
    let asset = ((r["project"] as? Obj)?["assets"] as? [Obj] ?? []).first { str($0, "id") == str(c, "assetId") }
    if let asset, str(asset, "kind") == "image" || asset["hasAudio"] as? Bool == false { return nil }
    return edit
  }
  if let speech = existingClipSpeech(p, r, c) { return speech }
  if let edit = localInspectorEdit(p, c) { return edit }
  if str(c, "track") == "video", let look = localLook(p, c) { return look }
  if p.contains("淡入") || p.contains("淡出") {
    var fade: Obj = ["type": "setFade", "clipId": id]
    for (keyword, key) in [("淡入", "fadeInMs"), ("淡出", "fadeOutMs")] where p.contains(keyword) {
      let ms =
        timeValue(p, keyword + #"\s*(\d+(?:\.\d+)?)\s*秒"#) ?? timeValue(
          p, #"(\d+(?:\.\d+)?)\s*秒\s*"# + keyword) ?? 1000
      fade[key] = p.contains("取消") || p.contains("不要") ? 0 : min(num(c, "durationMs"), ms)
    }
    return fade
  }
  if p.contains("静音") { return ["type": "volume", "clipId": id, "volume": 0] }
  if p.contains("音量"), let percent = extract(p, #"(\d+(?:\.\d+)?)\s*[%％]"#),
    let vol = Double(percent), vol <= 100
  {
    return ["type": "volume", "clipId": id, "volume": vol / 100]
  }
  let otherTarget = ["项目", "草稿", "最近删除", "回收站", "记忆", "素材目录", "风格", "模型连接"].contains(
    where: p.contains)
  let refersToAudioEffect = p.contains("音效") || p.contains("声音效果") || p.contains("音色")
    || clipAudioEffects.contains { p.contains($0.0) }
  if (p.contains("删除") || p.contains("移除")) && !p.contains("不要") && !otherTarget && !refersToAudioEffect {
    return ["type": "remove", "clipId": id]
  }
  if p.contains("移到") || p.contains("移动到"), let at = timeValue(p, #"(\d+(?:\.\d+)?)\s*秒"#) {
    return ["type": "move", "clipId": id, "startMs": at]
  }
  if p.range(of: "保留|裁成|截成|剪成|截取", options: .regularExpression) != nil,
    let length = timeValue(p, #"(\d+(?:\.\d+)?)\s*秒"#), length > 0, length <= num(c, "durationMs")
  {
    return [
      "type": "trim", "clipId": id, "durationMs": length,
      "inMs": num(c, "inMs")
        + (p.contains("结尾") || p.contains("最后") ? Int((Double(num(c, "durationMs") - length) * ((c["speed"] as? NSNumber)?.doubleValue ?? 1)).rounded()) : 0),
    ]
  }
  return nil
}

private func existingClipSpeech(_ p: String, _ r: Obj, _ clip: Obj) -> Obj? {
  let lane = str(clip, "track")
  guard ["subtitle", "voice"].contains(lane),
    p.range(of: #"(?:不需要|不要|停止|取消|不用|无需).{0,4}(?:朗读|配音|重配|换声|换音色)"#, options: .regularExpression) == nil
  else { return nil }
  let library = r["library"] as? Obj ?? [:]
  func named(_ key: String) -> Obj? {
    (library[key] as? [Obj] ?? []).filter { !str($0, "name").isEmpty && p.contains(str($0, "name")) }
      .max { str($0, "name").count < str($1, "name").count }
  }
  let preset = named("voices"), style = named("styles")
  let namedSpeaker = preset != nil || style != nil || p.contains("系统语音")
  let changingVoice = namedSpeaker && p.range(of: #"(?:音色|配音|旁白|字幕).{0,10}(?:换|用|改成)|(?:换|改用|更换|重配)"#,
                                               options: .regularExpression) != nil
  guard changingVoice || p.contains("朗读") || p.contains("重新配音") || p.contains("重配音")
    || (lane == "subtitle" && p.range(of: #"(?:选中|当前|这条|这段|第.{1,3}条).{0,6}字幕.{0,4}配音"#, options: .regularExpression) != nil)
  else { return nil }
  var cmd: Obj = ["type": "readClip", "clipId": str(clip, "id")]
  if let preset { cmd["voicePreset"] = preset["id"] }
  else if let style { cmd["styleId"] = style["id"] }
  else if p.contains("系统语音") { cmd["voicePreset"] = "system" }
  return cmd
}

let lookRanges: [String: ClosedRange<Double>] = [
  "brightness": (-0.3)...0.3, "contrast": 0.5...1.5, "saturation": 0...2,
]
func localLook(_ p: String, _ c: Obj) -> Obj? {
  var look: Obj = ["type": "setLook", "clipId": str(c, "id")]
  for (word, preset) in [
    ("黑白", "mono"), ("暖色", "warm"), ("冷色", "cool"), ("原色", "original"), ("原片滤镜", "original"),
    ("取消滤镜", "original"),
  ] where p.contains(word) { look["preset"] = preset }
  for (word, key) in [("亮度", "brightness"), ("对比度", "contrast"), ("饱和度", "saturation")]
  where p.contains(word) {
    let baseline =
      ((c["look"] as? Obj)?[key] as? NSNumber)?.doubleValue ?? (key == "brightness" ? 0 : 1)
    let sign = p.range(of: "降低|减少|调低|减去|减小", options: .regularExpression) != nil ? -1.0 : 1.0
    let explicit = extract(p, word + #"[^0-9+\-]{0,8}([+\-]?[0-9]+(?:\.[0-9]+)?)"#).flatMap(
      Double.init)
    let raw: Double
    if let n = explicit {
      let normalized = p.contains("%") || p.contains("％") ? n / 100 : n
      raw =
        p.range(of: "增加|降低|减少|调高|提高|调低|减去|减小", options: .regularExpression) != nil
        ? baseline + sign * normalized : normalized
    } else {
      raw = baseline + sign * 0.1
    }
    if let range = lookRanges[key] { look[key] = min(range.upperBound, max(range.lowerBound, raw)) }
  }
  return look.count > 2 ? look : nil
}
