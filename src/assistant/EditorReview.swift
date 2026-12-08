import Foundation

func reviewEditor(_ r: Obj) throws -> Obj {
  let conn = r["connection"] as? Obj ?? [:]
  var images = [Data]()
  if let sheet = Data(base64Encoded: str(r, "frameSheet")), !sheet.isEmpty { images.append(sheet) }
  var evidence: Obj = [:]
  for key in ["intent", "skill", "timeline", "technicalReview", "frameTimesMs", "measuredBeatAlignment",
              "earlierUserInstructions", "scope", "sourceStudy", "originalSpeech", "availableSourceObservations",
              "earlierRepairs", "reviewFocus", "comparisonPairs"] { evidence[key] = r[key] }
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
  let repetition = """
    本次只核对 comparisonPairs 中的相邻镜头。左、右镜头各给了一张代表帧，leftMs、rightMs 与图中剪后时间对应。同时看 timeline.timeline 对应片段的描述。
    详细比较每组的主体、构图和可见新动作。对每组明确指出后者多交代了什么，避免只写全片是否流畅。
    特别检查同一装置、菜单、招牌、盘子或静止外景。两个镜头若同一个主体、相近构图、没有新的可见动作或叙事信息，属于重复，即使来自不同文件也一样。比如连续两段从近似角度展示同一回转轨道和背景菜单，期间没有取餐动作，只保留较清楚的一段。景别变化揭示了原先看不到的东西，或新的参与动作与菜品，可以保留。尊重用户明确要求的回放、对比和重复。
    返回 JSON {"approved":true或false,"summary":"最相似的两个片段及各自提供的信息，或说明没有相近镜头","fix":"仅未通过时填写保留谁、删除或缩短谁"}。能核对到重复时必须给出两个片段 ID 和剪后时间，只做这一项返修。
    """
  let general = """
    你是独立于执行剪辑者的审片专家。只评价现有剪后证据是否达到用户原始要求和所选技能的检查项。
    intent 是本轮要求。earlierUserInstructions 给出旧要求和用户提供的事实，用于理解已有片段。旧指令不得覆盖新指令。用户直接给出的数字应视为有效来源。scope=motionTitleOnly 时只检查标题是否按要求改对和能否读清，禁止用原有图表、配乐或转场的问题否决本轮。
    如有抽样图，它是成片画面，左到右、上到下按标记时间排列。先查画面连续性、已要求的配乐与转场、字幕及图形的遮挡、节奏和叙事。时间线上的音量用于观察混音设置，不能声称已试听。数据不足的项目说明抽样范围。
    有生成动效时查入场与稳定帧、字体可读性、画幅留白、数字与标签对应、单屏信息量，以及与前后镜头的色调和节奏。motion.mode=overlay 是叠加在原片上的动画，motion.mode=insert 是独立主轨画面，分开核对用户要求。指出具体片段 ID，可令原剪辑助手重新渲染同一动效。只针对明确而可复现的实际问题判不合格。如果没有画面抽样，不能声称看过成片或评价视觉。转场是否设置以 timeline.cuts 的 transitionId 和 durationMs 为准。用户只要求一个转场时，允许其它切点硬切。卡点使用 measuredBeatAlignment 的 rhythmicOffsetMs，这是切点距节拍或半拍中的较小毫秒差，允许部分有表现力的切点贴拍。不能用静态截图判定声音。指出剪后时间或片段以及应怎样修复。不得改变用户明确要求、补造事实或添加未要求的旁白。返修优先用现有素材和工具做最小改动。
    sourceStudy=true 时，审查整片主题、开头、过程和收尾是否看得懂。originalSpeech 是程序将原声转录与实际时间线对齐的记录，核对核心台词有没有被切断、被静音或被新旁白盖住。只有证据明确才要求改，不把背景人声当作必须保留的口播，不超出用户的原要求。
    对整片的相近画面做对照，先按标记时间归到 timeline.timeline 中对应的镜头。同一个镜头的多张抽样不算重复使用。不同文件里的环境空镜若角度、主体和作用相同，即使中间隔了镜头，也只留一个。能够交代另一个视角、有新动作或其他信息时允许保留。发现明确的重复或结尾离题时，以现存的片段 ID、名称和剪后时间定位，给最小可执行的返修。建议替换镜头时，给出要换的片段和期望的内容；只有能确认原片区间未用过时才推荐具体素材或区间。earlierRepairs 是之前的意见，核对是否已处理，已经解决的同一项无需再次返修。只因个人偏好可继续提炼的画面不构成不合格。不能从抽帧推断是否为同一说话人或已经试听音量。
    用户未给具体时长时，返修允许删减后整体缩短。不要为了维持初稿长度保留或补进重复镜头。
    利用 timeline.timeline[].sourceDescription 对照剪后画面，用 availableSourceObservations 确认可用替代镜头。探店片首镜要引出明确的目标或特色，若醒目的无关招牌容易使观众认错目标则返修。有用餐者或体验结果时，检查它是否真实出现，结尾停在能回扣主题的画面。周边外景不能代替体验结果。
    返回 JSON 对象 {"approved":true或false,"summary":"简短中文结论","fix":"仅不合格时的一条可执行返修要求"}。未通过时必须有 fix。
    """
  let instructions = scope + (str(r, "reviewFocus") == "repetition" ? repetition : general)
  let json = String(decoding: try data(evidence), as: UTF8.self)
  let kind = str(conn, "kind")
  let response: (String, Obj)
  if kind == "codex" {
    response = try codexText(instructions, conn, user: json, images: images)
  } else if kind == "gemini" && str(conn, "apiKey").isEmpty {
    response = try acpText(instructions + "\n" + json, conn, images: images)
  } else {
    let study = r["sourceStudy"] as? Bool == true
    response = try apiText(instructions, json, conn, images: images,
                           planDeadline: DispatchTime.now() + .seconds(70), structured: study)
  }
  do {
    let report = try parsedMessage(response.0)
    let summary = str(report, "summary").trimmingCharacters(in: .whitespacesAndNewlines)
    let fix = str(report, "fix").trimmingCharacters(in: .whitespacesAndNewlines)
    guard let approved = report["approved"] as? Bool, !summary.isEmpty, approved || !fix.isEmpty
    else { throw Failure("审片模型返回的结论缺少有效字段") }
    return ["approved": approved, "summary": String(summary.prefix(450)),
            "fix": approved ? "" : String(fix.prefix(1500)),
            "visual": !images.isEmpty,
            "usage": response.1]
  } catch { throw Failure(error.localizedDescription, usage: response.1) }
}
