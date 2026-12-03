import Foundation

func meaningfulOCR(_ text: String) -> Bool {
  let letters = text.filter { $0.isLetter }
  guard letters.count >= 5 else { return false }
  let statusPatterns = [
    #"^(?:第[〇零一二三四五六七八九十百千0-9]+[关天日周轮局名章]|(?:day|level|score|fps|loading)\s*\d*)"#,
    #"^(?:生命值|当前得分|当前分数|剩余时间|倒计时|当前关卡|金币数量|网络状态|剩余电量)[：:\s\d%]*$"#,
    #"^(?:点击|按住|轻触)?(?:开始游戏|返回主页|进入游戏|重新开始|继续游戏|点击开始|点击屏幕|跳过广告|点击查看|返回首页|下一关|上一关|领取奖励)[!！。\s]*$"#,
  ]
  return !statusPatterns.contains {
    text.range(of: $0, options: [.regularExpression, .caseInsensitive]) != nil
  }
}
private func textKey(_ line: String) -> String {
  line.lowercased().filter { $0.isLetter || $0.isNumber }
}
private let subjects = [
  "outdoor": "户外", "sky": "天空", "tree": "树木", "plant": "植物", "water": "水面", "building": "建筑",
  "vehicle": "车辆", "car": "汽车", "mountain": "山", "road": "道路", "animal": "动物", "dog": "狗",
  "cat": "猫", "food": "食物", "flower": "花", "people": "人物", "grass": "草地", "beach": "海滩",
  "sunset": "日落", "forest": "森林",
]
private func sentences(_ segment: Obj, _ common: Set<String>) -> [String] {
  if !str(segment, "visualProvider").isEmpty, !str(segment, "description").isEmpty {
    return [str(segment, "description")]
  }
  var choices = (segment["ocr"] as? [String] ?? []).filter {
    meaningfulOCR($0) && !common.contains(textKey($0))
  }
  if !choices.isEmpty { return choices }
  let objects = (segment["labels"] as? [Obj] ?? []).filter {
    ($0["confidence"] as? NSNumber)?.doubleValue ?? 0 >= 0.55
  }.compactMap { subjects[str($0, "label").lowercased()] }
  if !objects.isEmpty { choices.append("画面中可以看到" + objects.prefix(2).joined(separator: "和") + "。") }
  return choices
}
private func writeLine(_ raw: String, _ style: Obj, _ opening: Bool) -> String {
  let writing = str(style, "writing")
  let features = style["features"] as? Obj ?? [:]
  var line = raw.trimmingCharacters(in: .whitespacesAndNewlines)
  if !["。", "！", "？", ".", "!", "?"].contains(where: { line.hasSuffix($0) }) { line += "。" }
  if writing.range(of: "简短|精简|简洁|短句", options: .regularExpression) != nil {
    line = line.replacingOccurrences(of: "画面中可以看到", with: "这里是")
  }
  if writing.range(of: "第一人称|我的视角", options: .regularExpression) != nil {
    line = "我看到，" + line
  } else if writing.range(of: "纪录片|纪实", options: .regularExpression) != nil {
    line = "镜头中，" + line.replacingOccurrences(of: "画面中可以看到", with: "可以看到")
  } else if writing.range(of: "聊天|口语|轻松", options: .regularExpression) != nil {
    line = "看，" + line.replacingOccurrences(of: "画面中可以看到", with: "")
  }
  if features["addressStyle"] as? Bool == true && !line.hasPrefix("你") { line = "你看，" + line }
  if opening
    && (features["questionStyle"] as? Bool == true
      || writing.range(of: "互动|问句|提问|悬念", options: .regularExpression) != nil)
  {
    line = "你注意到了吗？" + line
  }
  if features["exclamationStyle"] as? Bool == true && line.hasSuffix("。") {
    line = String(line.dropLast()) + "！"
  }
  return line
}
func exactScript(_ prompt: String) -> String? {
  if let q = extract(prompt, #"(?:字幕|旁白|配音|解说)(?:写成|内容为|改为|为|说|[：:])?\s*[「“『\"]([^」”』\"]+)[」”』\"]"#)
  {
    return q
  }
  return extract(prompt, #"(?:字幕|旁白|配音|解说)(?:内容为|[：:])\s*(.+)$"#)
}
private func multipleScriptedCues(_ prompt: String, _ timeline: [Obj], voice: Bool, caption: Bool)
  -> [Obj]?
{
  let pattern = #"(?:旁白|解说|配音|字幕)(?:写成|内容为|改为|为|说|[：:])?\s*[「“『"]([^」”』"]+)[」”』"]"#
  guard let regex = try? NSRegularExpression(pattern: pattern), let firstClip = timeline.first
  else { return nil }
  let matches = regex.matches(in: prompt, range: NSRange(prompt.startIndex..., in: prompt))
  guard matches.count > 1 else { return nil }
  let first = num(firstClip, "startMs")
  let end = timeline.map { num($0, "startMs") + num($0, "durationMs") }.max() ?? first
  guard end > first else { return nil }
  let starts = Array(Set(timeline.map { num($0, "startMs") })).sorted()
  let positions = matches.indices.map { i in
    starts.count >= matches.count
      ? starts[i * starts.count / matches.count] : first + (end - first) * i / matches.count
  }
  return matches.indices.compactMap { i in
    guard let range = Range(matches[i].range(at: 1), in: prompt) else { return nil }
    let text = String(prompt[range])
    let boundary = i + 1 < positions.count ? positions[i + 1] : end
    return [
      "type": voice ? "narrate" : "subtitle", "text": text, "startMs": positions[i],
      "durationMs": max(1, min(boundary - positions[i], max(1500, text.count * 250))),
      "caption": caption,
    ]
  }
}
func narrationCommands(_ r: Obj, _ clips: [Obj], voice: Bool, caption: Bool) -> [Obj] {
  let style = r["style"] as? Obj ?? [:]
  let prompt = str(r, "prompt")
  let timeline = clips.filter { str($0, "track") == "video" && $0["disabled"] as? Bool != true
    && ($0["opacity"] as? NSNumber)?.doubleValue != 0 }.sorted {
    num($0, "startMs") < num($1, "startMs")
  }
  guard voice || caption else { return [] }
  if let scripted = multipleScriptedCues(prompt, timeline, voice: voice, caption: caption) {
    return scripted
  }
  if let literal = exactScript(prompt), !literal.isEmpty {
    let at = timeValue(prompt, #"(?:第|在)\s*(\d+(?:\.\d+)?)\s*秒"#) ?? num(r, "playheadMs")
    let slot =
      timeValue(prompt, #"(?:持续|时长)\s*(\d+(?:\.\d+)?)\s*秒"#)
      ?? max(1500, min(12000, literal.count * 250))
    return [
      [
        "type": voice ? "narrate" : "subtitle", "startMs": at, "durationMs": slot, "text": literal,
        "caption": caption,
      ]
    ]
  }
  let records = r["analysis"] as? [Obj] ?? []
  var seen = Set<String>()
  var result = [Obj]()
  for clip in timeline {
    guard
      let analysis = records.first(where: { str($0, "assetId") == str(clip, "assetId") })?[
        "analysis"] as? Obj
    else { continue }
    let first = num(clip, "inMs")
    let speed = max(0.1, (clip["speed"] as? NSNumber)?.doubleValue ?? 1.0)
    let timelineStart = num(clip, "startMs")
    let timelineDuration = num(clip, "durationMs")
    let last = first + (clip["sourceDurationMs"] as? Int ?? Int((Double(timelineDuration) * speed).rounded()))
    let segments = (analysis["segments"] as? [Obj] ?? []).filter {
      let sample = ($0["sampleMs"] as? Int) ?? (num($0, "startMs") + num($0, "endMs")) / 2
      return sample >= first && sample < last && num($0, "startMs") < last && num($0, "endMs") > first
    }
    var counts = [String: Int]()
    for s in segments {
      for k in Set((s["ocr"] as? [String] ?? []).map(textKey)) { counts[k, default: 0] += 1 }
    }
    let common = Set(
      counts.filter { $0.value >= 4 && $0.value * 3 >= segments.count * 2 }.map(\.key))
    var cues = [Obj]()
    for s in segments {
      let begin = max(first, num(s, "startMs"))
      let end = min(last, num(s, "endMs"))
      let startMs = timelineStart + Int((Double(begin - first) / speed).rounded())
      let endMs = min(timelineStart + timelineDuration, timelineStart + Int((Double(end - first) / speed).rounded()))
      guard endMs - startMs >= 450 else { continue }
      let options = sentences(s, common)
      guard
        let phrase = options.first(where: {
          let key = textKey($0)
          return !key.isEmpty && !seen.contains(key)
        })
      else { continue }
      seen.insert(textKey(phrase))
      let line = writeLine(phrase, style, result.isEmpty && cues.isEmpty)
      cues.append([
        "type": voice ? "narrate" : "subtitle", "startMs": startMs,
        "durationMs": endMs - startMs, "text": line, "caption": caption,
      ])
    }
    for i in cues.indices {
      let start = num(cues[i], "startMs")
      let next =
        i + 1 < cues.count ? num(cues[i + 1], "startMs") : timelineStart + timelineDuration
      let estimate = Int(
        Double(str(cues[i], "text").count) * 1000 / max(3.0, Double(styleRate(style)) / 48))
      cues[i]["durationMs"] = min(
        next - start, max(num(cues[i], "durationMs"), min(7000, estimate)))
    }
    result += cues
  }
  return result
}
