import Foundation

func reviewEditor(_ r: Obj) throws -> Obj {
  let conn = r["connection"] as? Obj ?? [:]
  var images = [Data]()
  if let sheet = Data(base64Encoded: str(r, "frameSheet")), !sheet.isEmpty { images.append(sheet) }
  var evidence: Obj = [:]
  for key in ["intent", "skill", "timeline", "technicalReview", "frameTimesMs", "measuredBeatAlignment",
              "earlierUserInstructions", "scope"] { evidence[key] = r[key] }
  var details = [Obj]()
  for frame in (r["reviewDetailFrames"] as? [Obj] ?? []).prefix(2) {
    if let image = Data(base64Encoded: str(frame, "image")), !image.isEmpty {
      images.append(image)
      details.append(frame.filter { $0.key == "atMs" || $0.key == "clipId" })
    }
  }
  if !details.isEmpty { evidence["motionDetails"] = details }
  let scope = images.isEmpty
    ? "本次输入没有画面抽样。只读时间线和量测，禁止判断可读性、画面内容、色调或审美，禁止编造抽样描述。没有确定的时间线问题就通过。\n"
    : "本次输入的第一张图为剪后全片抽样。后续大图按 motionDetails 的顺序显示关键动效。评估图表文字时以大图为准。\n"
  let instructions = scope + """
    你是独立于执行剪辑者的审片专家。只评价现有剪后证据是否达到用户原始要求和所选技能的检查项。
    intent 是本轮要求。earlierUserInstructions 给出旧要求和用户提供的事实，用于理解已有片段。旧指令不得覆盖新指令。用户直接给出的数字应视为有效来源。scope=motionTitleOnly 时只检查标题是否按要求改对和能否读清，禁止用原有图表、配乐或转场的问题否决本轮。
    如有抽样图，它是成片画面，左到右、上到下按标记时间排列。先查画面连续性、已要求的配乐与转场、字幕及图形的遮挡、节奏和叙事。时间线上的音量用于观察混音设置，不能声称已试听。数据不足的项目说明抽样范围。
    有生成动效时查入场与稳定帧、字体可读性、画幅留白、数字与标签对应、单屏信息量，以及与前后镜头的色调和节奏。motion.mode=overlay 是叠加在原片上的动画，motion.mode=insert 是独立主轨画面，分开核对用户要求。指出具体片段 ID，可令原剪辑助手重新渲染同一动效。只针对明确而可复现的实际问题判不合格。如果没有画面抽样，不能声称看过成片或评价视觉。转场是否设置以 timeline.cuts 的 transitionId 和 durationMs 为准。用户只要求一个转场时，允许其它切点硬切。卡点使用 measuredBeatAlignment 的 rhythmicOffsetMs，这是切点距节拍或半拍中的较小毫秒差，允许部分有表现力的切点贴拍。不能用静态截图判定声音。指出剪后时间或片段以及应怎样修复。不得改变用户明确要求、补造事实或添加未要求的旁白。返修优先用现有素材和工具做最小改动。
    返回 JSON 对象 {"approved":true或false,"summary":"简短中文结论","fix":"仅不合格时的一条可执行返修要求"}。未通过时必须有 fix。
    """
  let json = String(decoding: try data(evidence), as: UTF8.self)
  let kind = str(conn, "kind")
  let response: (String, Obj)
  if kind == "codex" {
    response = try codexText(instructions, conn, user: json, images: images)
  } else if kind == "gemini" && str(conn, "apiKey").isEmpty {
    response = try acpText(instructions + "\n" + json, conn)
  } else {
    response = try apiText(instructions, json, conn, images: images,
                           planDeadline: DispatchTime.now() + .seconds(70))
  }
  do {
    let report = try parsedMessage(response.0)
    let summary = str(report, "summary").trimmingCharacters(in: .whitespacesAndNewlines)
    let fix = str(report, "fix").trimmingCharacters(in: .whitespacesAndNewlines)
    guard let approved = report["approved"] as? Bool, !summary.isEmpty, approved || !fix.isEmpty
    else { throw Failure("审片模型返回的结论缺少有效字段") }
    return ["approved": approved, "summary": String(summary.prefix(450)),
            "fix": approved ? "" : String(fix.prefix(1500)),
            "visual": !images.isEmpty && !(kind == "gemini" && str(conn, "apiKey").isEmpty),
            "usage": response.1]
  } catch { throw Failure(error.localizedDescription, usage: response.1) }
}
