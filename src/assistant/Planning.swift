import Foundation
import CoreFoundation

let editorTools: [String: [String]] = [
  "rename": ["name"], "subtitle": [],
  "addLibraryAudio": ["kind", "startMs"],
  "assembleVideo": ["segments"], "setTransition": ["transitionId"], "closeVideoGaps": [],
  "createMotionGraphic": ["motion"],
  "createGraphic": ["graphic", "startMs", "durationMs"], "generateSound": ["soundId", "startMs"],
  "cleanSpeech": ["clipId"], "alignMusicBeats": [],
  "autoMixAudio": [], "unifyPicture": [], "framePicture": ["clipId", "mode"],
  "addSticker": ["stickerId", "startMs", "durationMs"], "setSticker": ["clipId"],
  "readClip": ["clipId"], "narrate": ["startMs", "durationMs", "text"], "split": ["clipId", "atMs"],
  "trim": ["clipId", "inMs", "durationMs"], "move": ["clipId", "startMs"], "remove": ["clipId"],
  "removeClips": ["clipIds"], "setTrackEnabled": ["track", "enabled"], "setWorkRange": [],
  "setTransform": ["clipId"], "setSpeed": ["clipId", "speed"], "setAdjustments": ["clipId"],
  "setAudioEffects": ["clipId"], "setAudioFade": ["clipId"], "splitAll": ["atMs"], "trimLeft": ["clipId", "atMs"],
  "trimRight": ["clipId", "atMs"], "addMarker": ["atMs"],
  "detachAudio": ["clipId"], "separateVocals": ["clipId"],
  "setClipEnabled": ["clipId", "enabled"],
  "selectStyle": ["styleId"], "selectConnection": ["connectionId"], "addSource": ["path"],
  "removeSource": ["path"], "setAutoMemory": ["enabled"], "setOutputDirectory": ["path"],
  "setAppearance": ["mode"],
  "saveStyle": [], "deleteMemory": ["memoryId"], "listSources": [],
  "setLook": ["clipId"], "setFade": ["clipId"], "newProject": ["name"], "addFolder": ["name"],
  "makeProxy": ["assetId"], "relinkAsset": ["assetId", "path"], "trashProject": ["projectId"],
  "restoreProject": ["projectId"],
  "openProject": ["projectId"],
  "moveProject": ["folderId"], "favorite": [], "setStyleDimensions": [],
  "resize": ["width", "height"], "addClip": ["assetId", "track"], "undo": [], "redo": [],
  "undoRound": [], "listProjects": [], "history": [], "listStyles": [], "listMemory": [],
  "listConnections": [], "usage": [], "search": ["query"],
  "volume": ["clipId"], "import": ["path"], "export": [], "remember": ["text", "scope"],
]
func extract(_ p: String, _ pattern: String) -> String? {
  guard let re = try? NSRegularExpression(pattern: pattern),
    let match = re.firstMatch(in: p, range: NSRange(p.startIndex..., in: p)),
    match.numberOfRanges > 1, let range = Range(match.range(at: 1), in: p)
  else { return nil }
  return String(p[range]).trimmingCharacters(in: .whitespacesAndNewlines)
}
func commandReply(_ commands: [Obj], _ reply: String) -> Obj {
  [
    "commands": commands, "reply": reply,
    "usage": ["input": 0, "output": 0, "cached": 0, "provider": "local", "remoteRequests": 0],
  ]
}
func plan(_ r: Obj) throws -> Obj {
  let conn = r["connection"] as? Obj ?? [:]
  let kind = str(conn, "kind")
  if !kind.isEmpty && kind != "local" { return try remotePlan(r, conn) }
  if let contract=r["dialogueContract"] as? Obj, num(contract,"version")==1 && str(contract,"mode")=="answer_or_clarify" {
    return ["reply":"本地助手无法可靠回答这项咨询，请指定要核对的字段。","commands":[Obj](),
      "readOnlyDisposition":"clarify","dialogueRawVerified":true,"usage":["provider":"local","remoteRequests":0]]
  }
  if let revised = revisedQueue(r) { return revised }
  let p = str(r, "prompt")
  let project = r["project"] as? Obj ?? [:]
  var clips = project["clips"] as? [Obj] ?? []
  #if ANTCUT_TARGET_PILOT
  if let decision = targetedLocalPlan(p, r, clips) {return decision}
  #endif
  var commands = workspaceCommands(p, r)
  if let segments = r["localLibraryCut"] as? [Obj], !segments.isEmpty,
    !commands.contains(where: { str($0, "type") == "addClip" }) {
    commands.append(["type": "assembleVideo", "segments": segments])
    var position = 0
    clips = segments.map { shot in
      var clip = shot
      clip["track"] = "video"
      clip["startMs"] = position
      position += num(shot, "durationMs")
      return clip
    }
  }
  let clean = CharacterSet(charactersIn: " “『「《」』”》。！\n")
  if let name = extract(p, #"(?:改名为?|改成项目名|重命名为?|命名为|项目名改成|项目名改为)\s*[为成叫]?\s*([^，,。\n]+)"#) {
    commands.append([
      "type": "rename", "name": String(name.trimmingCharacters(in: clean).prefix(100)),
    ])
  }
  if let memory = extract(p, #"(?:记住|记一下)[：:，,\s]*(.+)"#) {
    commands.append([
      "type": "remember", "text": memory, "scope": p.contains("全局") ? "global" : "project",
    ])
  }
  if p.contains("导入") {
    for a in r["attachments"] as? [Any] ?? [] {
      let path = (a as? String) ?? str(a as? Obj ?? [:], "path")
      if fm.fileExists(atPath: path) { commands.append(["type": "import", "path": path]) }
    }
  }
  if let edit = localEdit(p, r, clips) {
    if str(edit, "type") == "readClip", let styleId = edit["styleId"] as? String {
      commands.removeAll { str($0, "type") == "setStyleDimensions" && $0.values.contains { ($0 as? String) == styleId } }
    }
    commands.append(edit)
    return commandReply(commands, "本地助手已生成片段编辑操作。")
  }
  let styleName = str(r["style"] as? Obj ?? [:], "name")
  let makeFilm = p.range(of: "剪辑成片|剪成短片|剪成片|智能剪辑|按.{0,20}风格.{0,8}剪", options: .regularExpression) != nil
    || (!styleName.isEmpty && p.contains(styleName) && p.range(of: "剪一|来剪|剪这|剪辑这|剪成", options: .regularExpression) != nil)
  let narration = r["suppressDerivedNarration"] as? Bool != true &&
    (p.range(of: "旁白|解说|配音|讲解", options: .regularExpression) != nil || makeFilm)
  let voice = narration && p.range(of: "只.{0,4}字幕|仅.{0,4}字幕|(?:不要|不加|不做|无需).{0,4}(?:旁白|配音|解说)", options: .regularExpression) == nil
  let captions = r["suppressDerivedNarration"] as? Bool != true && (p.contains("字幕") || narration) &&
    p.range(of: "纯配音|只.{0,4}配音|(?:不要|不加|无需).{0,4}字幕", options: .regularExpression) == nil
  if voice || captions {
    commands += narrationCommands(r, clips, voice: voice, caption: captions)
  }
  if p.contains("导出") && !p.contains("不要导出") { commands.append(["type": "export"]) }
  let explicit = exactScript(p) != nil
  if !explicit { commands = localPreferences(commands, r, wrapping: false) }
  var narrationUsage = Obj()
  if (voice || captions) && !explicit {
    (commands, narrationUsage) = polishNarration(commands, r)
  }
  if !explicit { commands = localPreferences(commands, r) }
  let library = r["library"] as? Obj ?? [:]
  if let option = (library["voices"] as? [Obj] ?? []).first(where: {
    let name = str($0, "name")
    return !name.isEmpty && p.contains(name)
  }) {
    for index in commands.indices where str(commands[index], "type") == "narrate" {
      commands[index]["voicePreset"] = option["id"]
    }
  }
  var answer = commandReply(
    commands,
    commands.isEmpty && (voice || captions)
      ? "抽帧里没有足够明确、适合朗读的新内容，本次留白。可直接提供旁白文案。"
      : commands.isEmpty
        ? "本地助手未找到可执行的修改。请指定项目名、旁白、字幕或提供要导入的素材；可使用素材库原片，也可以在模型设置中选择支持画面分析的模型处理更具体的任务。"
        : "本地助手已根据指令生成 " + String(commands.count) + " 项编辑操作。")
  if !narrationUsage.isEmpty { answer["usage"] = narrationUsage }
  return answer
}
func oversizedSceneNarration(_ reply: Obj, _ r: Obj) -> Bool {
  guard r["sceneNarration"] as? Bool == true, r["isSteering"] as? Bool != true,
    exactScript(str(r, "prompt")) == nil
  else { return false }
  let commands = reply["commands"] as? [Obj] ?? []
  return commands.contains {
    ["narrate", "subtitle"].contains(str($0, "type")) && str($0, "clipId").isEmpty &&
      $0["captionLines"] == nil && (num($0, "durationMs") > 12000 || str($0, "text").filter { !$0.isWhitespace }.count > 55)
  }
}
// Verification is a strict protocol, not an opportunity to reinterpret
// contradictory model output into a successful edit. Only bounded enum/count
// facts about a rejected response can be fed back; never its free-form content.
struct CompletionProtocolFailure: LocalizedError {
  let reason: String
  let field: String
  let message: String
  let previousStatus: String
  let rawCommandCount: Int?
  var errorDescription: String? { message }
  var diagnostic: Obj {
    var value: Obj = ["reason":reason,"field":field,"completionStatus":previousStatus]
    if let count = rawCommandCount { value["rawCommandCount"] = count }
    return value
  }
  var repairContext: Obj {
    var value: Obj = ["reason":reason,"field":field,"previousStatus":previousStatus]
    if let count = rawCommandCount { value["previousCommandCount"] = count }
    return value
  }
}
func verifyCompletionEnvelope(_ reply: Obj) throws {
  let completion = reply["completionCheck"] as? Obj ?? [:]
  let status = str(completion, "status")
  let statuses = ["passed","informational","needsChanges","blocked"]
  let previous = statuses.contains(status) ? status : completion["status"] == nil ? "missing" : "invalid"
  let raw = reply["commands"] as? [Any]
  func reject(_ reason: String, _ field: String, _ message: String) throws {
    throw CompletionProtocolFailure(reason:reason,field:field,message:message,previousStatus:previous,rawCommandCount:raw?.count)
  }
  if let lookups=reply["managerLookups"], !(lookups as? [Any] ?? [NSNull()]).isEmpty {
    try reject("completion_lookup_not_allowed","managerLookups","验收回复须直接核对已保存草稿，提供 completionCheck，不使用 managerLookups")
  }
  // Legacy verification responses may omit commands entirely (empty); null,
  // non-array, oversized, or an empty needsChanges repair remain invalid.
  guard (reply["commands"] == nil || raw != nil), (raw?.count ?? 0) <= 250 else {
    try reject("plan_commands_invalid","commands","模型返回的剪辑指令 commands 须为最多 250 项的数组")
    return
  }
  for entry in raw ?? [] {
    if str(entry as? Obj ?? [:],"type").trimmingCharacters(in:.whitespacesAndNewlines).isEmpty {
      try reject("plan_command_type_missing","commands.type","每条剪辑指令须为对象并填写 type")
    }
  }
  guard reply["completionCheck"] is Obj else {
    try reject("completion_check_missing","completionCheck","验收回复须提供 completionCheck 对象");return
  }
  guard statuses.contains(status) else {
    try reject("completion_status_invalid","completionCheck.status","completionCheck.status 须为 passed、informational、needsChanges 或 blocked");return
  }
  guard !str(completion,"summary").trimmingCharacters(in:.whitespacesAndNewlines).isEmpty else {
    try reject("completion_summary_missing","completionCheck.summary","completionCheck.summary 须说明实际核对结果");return
  }
  guard (status == "needsChanges") == !(raw?.isEmpty ?? true) else {
    try reject("completion_commands_inconsistent","commands","completionCheck.status 为 needsChanges 时须提供修复命令，其他状态的 commands 须留空");return
  }
}
// The sealed owner geometry target is not model authority. Validate its
// shape before sending; validate the actual raw response before generic
// editorTools cleaning can discard unknown or contradictory operations.
private func exactGeometryInt(_ value: Any?) -> Int? {
  guard let n=value as? NSNumber, CFGetTypeID(n) != CFBooleanGetTypeID(),
    n.doubleValue.isFinite, n.doubleValue == Double(n.intValue) else { return nil }
  return n.intValue
}
private func exactGeometryBool(_ value: Any?) -> Bool? {
  guard let n=value as? NSNumber, CFGetTypeID(n) == CFBooleanGetTypeID() else { return nil }
  return n.boolValue
}
func geometryPlanOnly(_ payload:Obj, _ raw:Obj) throws -> Bool {
  let targets=payload["editingTargets"] as? Obj ?? [:]
  let rawTargets=raw["editingTargets"] as? Obj ?? [:]
  guard targets["outputGeometry"] != nil || rawTargets["outputGeometry"] != nil else {return false}
  guard let geometry=targets["outputGeometry"] as? Obj,
    Set(geometry.keys)==Set(geometry["fps"] == nil ? ["width","height","fit"] : ["width","height","fit","fps"]),
    let w=exactGeometryInt(geometry["width"]), let h=exactGeometryInt(geometry["height"]),
    (2...8192).contains(w), (2...8192).contains(h), w%2==0,h%2==0,
    exactGeometryBool(geometry["fit"])==true,
    geometry["fps"] == nil || exactGeometryInt(geometry["fps"]).map({ (1...120).contains($0) })==true,
    exactGeometryBool(targets["draftOnly"])==true,
    exactGeometryBool(payload["requiresTimelineEdit"])==true, exactGeometryBool(payload["sourceStudy"])==false,
    str(payload,"executionMode")=="plan", str(raw,"executionMode")=="plan",
    let project=payload["project"] as? Obj, let clips=project["clips"] as? [Any], clips.isEmpty,
    payload["typedIntentContract"]==nil, raw["typedIntentContract"]==nil,
    payload["creativeAuthority"]==nil,raw["creativeAuthority"] as? Bool != true,
    payload["dialogueContract"]==nil,raw["dialogueContract"]==nil,
    rawTargets["outputGeometry"]==nil || (rawTargets["outputGeometry"] as? NSDictionary)?.isEqual(to: geometry)==true
  else {throw Failure("本轮画布方案资料不完整，请重新发起。")}
  return true
}
func checkRawGeometryPlan(_ reply:Obj) throws {
  let allowed:Set<String>=["reply","commands","planSummary"]
  guard Set(reply.keys).isSubset(of:allowed), reply["reply"] is String,
    reply["planSummary"]==nil || reply["planSummary"] is String,
    let commands=reply["commands"] as? [Obj],commands.count==1,
    let command=commands.first,Set(command.keys)==Set(["type","segments"]),str(command,"type")=="assembleVideo",
    let segments=command["segments"] as? [Obj],(1...120).contains(segments.count)
  else {throw Failure("画布由宿主处理，只返回一次主画面编排。")}
  for row in segments {
    guard Set(row.keys)==Set(["assetId","inMs","durationMs"]), let id=row["assetId"] as? String,!id.isEmpty,
      let a=exactGeometryInt(row["inMs"]),let n=exactGeometryInt(row["durationMs"]),
      a>=0,n>0,n<=Int(Int32.max),a<=Int(Int32.max)-n
    else {throw Failure("主画面编排仅允许原片编号和精确时间。")}
  }
}
func checkedPlan(_ reply: Obj, _ r: Obj, geometryOnly:Bool=false) throws -> Obj {
  if r["opaqueWholePlan"] as? Bool == true {
    try checkRawGeometryPlan(reply)
    let commands=reply["commands"] as! [Obj]
    let assets=(r["project"] as? Obj)?["assets"] as? [Obj] ?? []
    let ids=Set(assets.map { str($0,"id") })
    guard !ids.isEmpty, ids.count==assets.count,
      let segments=commands.first?["segments"] as? [Obj],
      segments.allSatisfy({ids.contains(str($0,"assetId"))})
    else {throw Failure("主画面方案超出授权素材")}
    var result:Obj=["commands":commands,"reply":"","opaqueWholeRawVerified":true]
    if geometryOnly {result["geometryRawVerified"]=true}
    return result
  }
  if r["opaqueFinitePlan"] as? Bool == true {
    // Return the raw structural candidate to the host before any helper
    // normalization. Never accept a model-supplied verification marker.
    let allowed:Set<String> = ["reply","commands","planSummary"]
    guard Set(reply.keys).isSubset(of:allowed), reply["reply"] is String,
      reply["planSummary"] == nil || reply["planSummary"] is String,
      let commands=reply["commands"] as? [Obj], commands.count == 1,
      let project=r["project"] as? Obj, let rows=project["clips"] as? [Obj],rows.count == 1,
      let candidate=commands.first,str(candidate,"clipId")==str(rows[0],"id"),
      ["trim","split","volume","setFade","subtitle","remove"].contains(str(candidate,"type"))
    else { throw Failure("当前精确方案无法核对") }
    return ["commands":commands,"reply":"","opaqueFiniteRawVerified":true]
  }
  if geometryOnly {try checkRawGeometryPlan(reply)}
  if let contract=r["dialogueContract"] as? Obj, num(contract,"version")==1 && str(contract,"mode")=="answer_or_clarify" {
    let allowed:Set<String>=["reply","commands","readOnlyDisposition","planSummary"]
    let raw=reply["commands"] as? [Any]
    let disposition=reply["readOnlyDisposition"] as? String ?? "answer"
    let valid=raw != nil && raw!.isEmpty && reply["reply"] is String &&
      Set(reply.keys).isSubset(of:allowed) && ["answer","clarify"].contains(disposition) &&
      (reply["readOnlyDisposition"] == nil || reply["readOnlyDisposition"] is String)
    return ["reply":str(reply,"reply"),"commands":[Obj](),"readOnlyDisposition":disposition,"dialogueRawVerified":valid]
  }
  if r["creativeStudyOnly"] as? Bool == true, r["readEvidence"] as? Obj != nil {
    // This operation is observation selection, never a general edit or
    // project lookup. Do not let a malicious/sanitized-away command or
    // managerLookups enter the ordinary planner or incur a repair POST.
    let advisory = str(r["readEvidence"] as? Obj ?? [:],"contract") == "editorial_advice_selection_v1"
    var allowed: Set<String> = ["reply", "commands", "readOnlyDisposition", "readEvidenceSelections", "planSummary"]
    if advisory { allowed.insert("editorialSuggestion") }
    let raw = reply["commands"] as? [Any] ?? []
    let disposition = reply["readOnlyDisposition"] as? String ?? "answer"
    var valid = reply["commands"] is [Any] && raw.isEmpty && reply["reply"] is String &&
      Set(reply.keys).isSubset(of: allowed) && ["answer","clarify"].contains(disposition) &&
      (reply["readOnlyDisposition"] == nil || reply["readOnlyDisposition"] is String)
    if advisory {
      let rows=reply["readEvidenceSelections"] as? [Obj] ?? []
      let suggestion=reply["editorialSuggestion"] as? Obj ?? [:]
      let ids=suggestion["observations"] as? [String] ?? []
      let rowIds=rows.map{str($0,"id")}
      if disposition == "answer" {
        valid = valid && Set(suggestion.keys) == Set(["version","kind","observations"]) && num(suggestion,"version")==1 &&
          ["palette_consistency_trial","palette_contrast_trial","palette_preserve_trial","visual_continuity_review"].contains(str(suggestion,"kind")) &&
          !ids.isEmpty && ids.count<=2 && Set(ids).count==ids.count && Set(rowIds)==Set(ids) && rowIds.count==ids.count
      } else { valid = valid && reply["editorialSuggestion"] == nil && rows.isEmpty }
    }
    // The host only needs proof that an actual raw command was present;
    // do not persist arbitrary rejected model payloads in the dialogue.
    let commandProof: [Obj] = raw.isEmpty ? [] : [["type":"rejected_read_operation"]]
    var result: Obj = ["reply": str(reply,"reply"), "commands": [Obj](), "creativeReadRawCommands": commandProof,
      "readOnlyDisposition": disposition, "readEvidenceRejected": !valid]
    if let rows=reply["readEvidenceSelections"] as? [Obj] { result["readEvidenceSelections"]=rows }
    if advisory && valid, let suggestion=reply["editorialSuggestion"] as? Obj { result["editorialSuggestion"]=suggestion }
    return result
  }
  if str(r, "executionMode") != "verify", let lookups = reply["managerLookups"] as? [Obj], !lookups.isEmpty {
    guard lookups.count <= 2 else { throw Failure("每次最多向项目助手查询两项记录") }
    return ["reply": str(reply, "reply"), "commands": [Obj](), "managerLookups": lookups]
  }
  let verifying = str(r, "executionMode") == "verify"
  if verifying { try verifyCompletionEnvelope(reply) }
  let completion = reply["completionCheck"] as? Obj ?? [:]
  let message = reply["reply"] as? String ?? (verifying ? str(completion, "summary") : "")
  let proposedCommands = reply["commands"] as? [Obj] ?? (verifying && reply["commands"] == nil ? [Obj]() : nil)
  guard let raw = proposedCommands, (verifying || reply["reply"] is String),
    raw.count <= 1000
  else { throw Failure("模型没有返回有效剪辑指令") }
  let project = r["project"] as? Obj ?? [:]
  let clipRows = project["clips"] as? [Obj] ?? []
  let assetRows = project["assets"] as? [Obj] ?? []
  let clips = Set(clipRows.map { str($0, "id") })
  let assets = Set(assetRows.map { str($0, "id") })
  func shortReference(_ value: String, in rows: [Obj]) -> String {
    guard !value.isEmpty,
      let row = rows.first(where: { str($0, "editRef") == value.uppercased() })
    else { return value }
    return str(row, "id")
  }
  let attachments = (r["attachments"] as? [Any] ?? []).map {
    ($0 as? String) ?? str($0 as? Obj ?? [:], "path")
  }
  let paths = Set(attachments + (project["assets"] as? [Obj] ?? []).map { str($0, "path") })
  var commands = [Obj]()
  let selected = str(r, "selectedClipId")
  let selectedAsset = clipRows.first(where: { str($0, "id") == selected }).map { str($0, "assetId") }
  let selectedMotion = selectedAsset.flatMap { id in assetRows.first { str($0, "id") == id } }?["motion"] as? Obj
  for proposal in raw {
    var c = proposal
    for key in ["clipId", "leftClipId", "rightClipId"] where c[key] is String {
      c[key] = shortReference(str(c, key), in: clipRows)
    }
    if c["assetId"] is String { c["assetId"] = shortReference(str(c, "assetId"), in: assetRows) }
    if ["createGraphic", "setSticker"].contains(str(c, "type")), selectedMotion != nil,
      str(c, "clipId").isEmpty || str(c, "clipId") == selected,
      str(r, "prompt").range(of: "只改标题|只修改标题|只改图表标题", options: .regularExpression) != nil,
      let title = (c["graphic"] as? Obj)?["title"] as? String, !title.isEmpty {
      c = ["type": "createMotionGraphic", "clipId": selected, "motion": ["title": title]]
    }
    let type = str(c, "type")
    guard let keys = editorTools[type] else { throw Failure("收到未知编辑操作 " + type) }
    var cleaned: Obj = ["type": type]
    for k in keys + (optionalEditorFields[type] ?? []).filter({ c[$0] != nil }) {
      if k == "captionLines" {
        let explicit: [String]
        if let values = c[k] as? [Any] {
          explicit = values.map { ($0 as? String) ?? str($0 as? Obj ?? [:], "text") }
        } else if let text = c[k] as? String {
          explicit = text.components(separatedBy: .newlines)
        } else { throw Failure("captionLines 需要提供逐句字幕文字数组，例如 [\"第一句\",\"第二句\"]") }
        let lines = explicit.map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }.filter { !$0.isEmpty }
        guard (2...12).contains(lines.count) else {
          throw Failure("captionLines 实际收到 \(lines.count) 条字幕；同一段连贯旁白须提供 2 至 12 个非空字符串")
        }
        guard lines.allSatisfy({ $0.count <= 48 }) else { throw Failure("captionLines 中有字幕超过 48 字，请增加一个字幕分行") }
        guard num(c, "durationMs") <= 30000 else { throw Failure("durationMs 超过 30000，请把旁白分成较短的内容段") }
        cleaned[k] = lines
        continue
      }
      if k == "clipIds" || k == "replaceVoiceClipIds" {
        guard let references = c[k] as? [String], !references.isEmpty, references.count <= 1000
        else { throw Failure("批量删除需要一组片段编号 clipIds") }
        let ids = references.map { shortReference($0, in: clipRows) }
        guard Set(ids).count == ids.count, ids.allSatisfy({ clips.contains($0) })
        else { throw Failure("批量删除包含重复或不存在的片段") }
        if k == "replaceVoiceClipIds" {
          guard c["captionLines"] != nil, ids.allSatisfy({ id in
            clipRows.contains { str($0, "id") == id && str($0, "track") == "voice" }
          }) else { throw Failure("整段重配需要现有旁白片段及分行字幕") }
        }
        cleaned[k] = ids
        continue
      }
      if k == "motion" && type == "createMotionGraphic" {
        guard let spec = c[k] as? Obj else { throw Failure("需要动效设计参数") }
        cleaned[k] = spec.filter { ["kind","mode","title","subtitle","theme","placement","animation","pattern","fontScale","items","unit","value"].contains($0.key) }
        continue
      }
      if k == "motion" {
        guard str(c, "transitionId") == "camera-move", let motion = c[k] as? Obj,
          motion.keys.allSatisfy({ ["zoom", "x", "y"].contains($0) }),
          motion.values.allSatisfy({ ($0 as? Double)?.isFinite == true })
        else { throw Failure("自定义运镜需要数值形式的 zoom、x 或 y") }
        cleaned[k] = motion
        continue
      }
      if ["stickerColor", "stickerTextColor", "stickerBackgroundColor"].contains(k) {
        let color = str(c, k)
        guard color.range(of: #"^#[0-9a-fA-F]{6}$"#, options: .regularExpression) != nil else { throw Failure("贴纸颜色格式无效") }
        cleaned[k] = color
        continue
      }
      if k == "graphicPatch" || k == "graphicPoint" {
        let fields = k == "graphicPatch" ? ["title", "detail", "value", "unit", "data"] : ["index", "label", "value"]
        guard let patch = c[k] as? Obj, !patch.isEmpty, patch.keys.allSatisfy({ fields.contains($0) })
        else { throw Failure("图形修改字段无效") }
        cleaned[k] = patch
        continue
      }
      if k == "graphic" {
        guard let spec = c[k] as? Obj,
          ["label", "badge", "arrow", "highlight", "stat", "progress", "bar", "line", "donut"].contains(str(spec, "kind"))
        else { throw Failure("请选择支持的贴纸、信息卡或图表形态") }
        cleaned[k] = spec.filter { ["kind", "title", "detail", "value", "unit", "data"].contains($0.key) }
        continue
      }
      if k == "segments" {
        guard let parts = c[k] as? [Obj], (1...120).contains(parts.count) else { throw Failure("连续编排需要有效的源片区间") }
        cleaned[k] = try parts.map { part -> Obj in
          let id = shortReference(str(part, "assetId"), in: assetRows)
          guard assets.contains(id), let start = part["inMs"] as? Int, start >= 0,
            let duration = part["durationMs"] as? Int, duration > 0,
            duration <= Int(Int32.max), start <= Int(Int32.max) - duration
          else { throw Failure("连续编排有不存在的素材或非法源时间") }
          var selected: Obj = ["assetId": id, "inMs": start, "durationMs": duration]
          if let volume = part["volume"] as? Double {
            guard (0...4).contains(volume) else { throw Failure("连续编排原声音量应在 0 到 4 之间") }
            selected["volume"] = volume
          }
          return selected
        }
        continue
      }
      if k == "sourceVoice" {
        guard let reference = c[k] as? Obj, let from = reference["startMs"] as? Int,
          let to = reference["endMs"] as? Int, from >= 0, to > from, (1000...16000).contains(to - from)
        else { throw Failure("素材音色需要引用一段有时间码的参考录音") }
        let id = shortReference(str(reference, "assetId"), in: assetRows)
        guard assets.contains(id) else { throw Failure("找不到参考人声所在的素材") }
        cleaned[k] = ["assetId": id, "startMs": from, "endMs": to]
        continue
      }
      if k == "voicePreset" {
        let library = r["library"] as? Obj ?? [:]
        let options = library["voices"] as? [Obj] ?? []
        guard options.contains(where: { str($0, "id") == str(c, k) }) else { throw Failure("找不到指定的配音音色") }
      }
      if let allowed = inspectorRange(type, k) ?? lookRanges[k] {
        guard let n = c[k] as? NSNumber, n.doubleValue.isFinite, allowed.contains(n.doubleValue)
        else { throw Failure("画面调节数值超出范围 " + k) }
        cleaned[k] = n
        continue
      }
      if k == "outlineJoin" {
        let join = str(c, k)
        guard ["round", "miter", "bevel"].contains(join) else { throw Failure("未知字幕描边样式") }
        cleaned[k] = join
        continue
      }
      if k == "audioTimbre" {
        guard clipTimbres.contains(where: { $0.1 == str(c, k) }) else { throw Failure("未知变声音色") }
        cleaned[k] = c[k]
        continue
      }
      if k == "audioEffects" {
        guard let values = c[k] as? [String], values.count <= clipAudioEffects.count,
          values.allSatisfy({ id in clipAudioEffects.contains(where: { $0.1 == id }) }),
          Set(values).count == values.count else { throw Failure("声音效果列表无效") }
        cleaned[k] = values
        continue
      }
      if k == "preset" {
        let value = str(c, k)
        guard ["original", "mono", "warm", "cool"].contains(value) else { throw Failure("未知滤镜预设") }
        cleaned[k] = value
        continue
      }
      if ["caption", "removeFillers", "prioritizeDialogue", "enabled", "flipX", "bold", "backplate",
          "italic", "underline", "outlineEnabled", "clear", "ripple"].contains(k) {
        guard let v = c[k] as? Bool else { throw Failure("指令开关格式无效") }
        cleaned[k] = v
        continue
      }
      if [
        "volume", "startMs", "endMs", "durationMs", "inMs", "outMs", "atMs", "width", "height", "fps", "rateWPM",
        "fadeInMs", "fadeOutMs", "audioFadeInMs", "audioFadeOutMs",
      ]
      .contains(k) {
        guard let n = c[k] as? NSNumber, n.doubleValue.isFinite, n.doubleValue >= 0,
          n.doubleValue <= Double(Int32.max), k != "durationMs" || n.intValue > 0
        else { throw Failure("剪辑指令时间或数值无效") }
        cleaned[k] = n
      } else {
        let v = str(c, k)
        guard !v.isEmpty || ((type == "setOutputDirectory" && k == "path") || k == "stickerText") && c[k] is String,
          v.count <= 8192
        else { throw Failure("剪辑指令缺少 " + k) }
        cleaned[k] = v
      }
    }
    if ["setLook", "setFade", "setAdjustments", "setAudioFade", "setAudioEffects", "setTransform", "volume"].contains(type), cleaned.count < 3 {
      throw Failure("缺少具体片段参数")
    }
    if type == "setTrackEnabled", !["video", "audio", "voice", "subtitle", "sticker"].contains(str(cleaned, "track")) {
      throw Failure("请选择视频、音频、旁白、字幕或贴纸轨道")
    }
    if type == "setWorkRange", cleaned["clear"] as? Bool != true,
       cleaned["inMs"] == nil, cleaned["outMs"] == nil {
      throw Failure("设置导出选区需要 inMs、outMs 或 clear:true")
    }
    if type == "generateSound" {
      let available = (r["library"] as? Obj)?["generatedSounds"] as? [Obj] ?? []
      guard available.contains(where: { str($0, "id") == str(cleaned, "soundId") }),
        cleaned["durationMs"] == nil || (70...4000).contains(num(cleaned, "durationMs"))
      else { throw Failure("请选择内置音效及 70 至 4000 毫秒的合成时长") }
    }
    if type == "setTransition" {
      let id = str(cleaned, "transitionId")
      let catalog = (r["library"] as? Obj)?["transitions"] as? [Obj] ?? []
      guard id == "none" || catalog.contains(where: { str($0, "id") == id })
      else { throw Failure("请选择转场库中的 ID") }
      guard cleaned["atMs"] != nil || clips.contains(str(cleaned, "rightClipId"))
      else { throw Failure("请给出剪后切点 atMs 或相邻右侧主轨片段 ID") }
    }
    if type == "addClip" && !assets.contains(str(cleaned, "assetId")) {
      throw Failure("addClip 引用了不存在的素材 ID，请逐字使用 project.assets 中的 ID")
    }
    if type == "addLibraryAudio" {
      let audioKind = str(cleaned, "kind"), query = str(cleaned, "query"), id = str(cleaned, "audioId")
      let catalog = (r["library"] as? Obj)?["audio"] as? [Obj] ?? []
      guard ["music", "effect"].contains(audioKind), query.count <= 160,
        id.isEmpty ? !query.isEmpty : catalog.contains(where: { str($0, "id") == id && str($0, "kind") == audioKind })
      else { throw Failure("库音频需要音乐或音效类型，以及场景关键词或有效缓存 ID") }
    }
    if let keep = cleaned["keep"] as? String, !["both", "vocals", "backing"].contains(keep) {
      throw Failure("请选择要保留的人声或背景声")
    }
    if ["setAudioEffects", "separateVocals", "detachAudio"].contains(type) {
      let clip = (project["clips"] as? [Obj] ?? []).first { str($0, "id") == str(c, "clipId") }
      guard let clip, ["video", "voice", "audio"].contains(str(clip, "track")) else { throw Failure("请选择带声音的片段") }
      if clip["audioDetached"] as? Bool == true || (type == "detachAudio" && str(clip, "track") != "video") ||
         (type == "separateVocals" && !str(clip, "audioStem").isEmpty) { throw Failure("该片段没有可处理的原声") }
      let asset = (project["assets"] as? [Obj] ?? []).first { str($0, "id") == str(clip, "assetId") }
      if let asset, str(asset, "kind") == "image" || asset["hasAudio"] as? Bool == false {
        throw Failure("请选择带声音的片段")
      }
    }
    if type == "subtitle" {
      if let id = cleaned["clipId"] as? String {
        guard (project["clips"] as? [Obj] ?? []).contains(where: { str($0, "id") == id && str($0, "track") == "subtitle" }),
              cleaned.count > 2 else { throw Failure("字幕修改需要已有的字幕片段和具体修改") }
      } else if str(cleaned, "text").isEmpty || cleaned["startMs"] == nil || cleaned["durationMs"] == nil {
        throw Failure("新字幕需要文字、开始时间和时长")
      }
    }
    if type == "addSticker" || type == "setSticker" {
      let catalog = (r["library"] as? Obj)?["stickers"] as? [Obj] ?? []
      let existing = (project["clips"] as? [Obj] ?? []).first { str($0, "id") == str(c, "clipId") }
      let id = type == "addSticker" ? str(c, "stickerId") : str(existing ?? [:], "stickerId")
      let generated = id == "generated" && type == "setSticker"
      let template = catalog.first(where: { str($0, "id") == id })
      guard (generated || template != nil),
            type == "addSticker" || (str(existing ?? [:], "track") == "sticker" && cleaned.count > 2),
            generated || ["graphic", "graphicPatch", "graphicPoint"].allSatisfy({ cleaned[$0] == nil })
      else { throw Failure("找不到贴纸或缺少具体的贴纸修改") }
      if let title = c["stickerText"] as? String,
         template?["editableText"] as? Bool != true || title.unicodeScalars.count > 32 || title.contains(where: \.isNewline) {
        throw Failure("贴纸文字必须使用支持文字的模板并保持一行，最多 32 个字")
      }

    }
    if type == "subtitle" || type == "narrate" {
      for key in ["color", "outlineColor", "backplateColor"] {
        if let color = cleaned[key] as? String, color.range(of: #"^#[0-9a-fA-F]{6}$"#, options: .regularExpression) == nil {
          throw Failure("字幕颜色格式无效")
        }
      }
      if let align = cleaned["horizontalAlign"] as? String, !["left", "center", "right"].contains(align) { throw Failure("字幕水平对齐无效") }
      if let anchor = cleaned["verticalAlign"] as? String, !["top", "center", "bottom"].contains(anchor) {
        throw Failure("字幕位置无效")
      }
    }
    if type == "readClip" {
      guard let clip = (project["clips"] as? [Obj] ?? []).first(where: { str($0, "id") == str(cleaned, "clipId") }),
        ["subtitle","voice"].contains(str(clip, "track")), cleaned["voicePreset"] == nil || cleaned["styleId"] == nil
      else { throw Failure("朗读需要已有字幕或配音，音色和风格只能指定一种") }
      if let styleId = cleaned["styleId"] as? String {
        let library = r["library"] as? Obj ?? [:]
        guard (library["styles"] as? [Obj] ?? []).contains(where: { str($0, "id") == styleId })
        else { throw Failure("未找到朗读风格") }
      }
    }
    if type == "setAppearance", !["system", "light", "dark"].contains(str(cleaned, "mode")) {
      throw Failure("显示模式需要 system、light 或 dark")
    }
    if keys.contains("clipId"), !clips.contains(str(c, "clipId")) { throw Failure("模型指定了不存在的片段") }
    if type == "import", !paths.contains(str(c, "path")) { throw Failure("仅可导入本次提供的素材") }
    if type == "narrate", let caption = c["caption"] as? Bool { cleaned["caption"] = caption }
    try checkProtectedAction(cleaned, r)
    commands.append(cleaned)
  }
  var result: Obj = ["reply": message, "commands": commands]
  if geometryOnly {result["geometryRawVerified"]=true}
  if r["creativeStudyOnly"] as? Bool == true {
    // The host checks actual parsed commands. Never accept a model's own
    // declaration that a proposal had no commands before sanitization.
    result["creativeReadRawCommands"] = raw
    if let disposition = reply["readOnlyDisposition"] as? String {
      guard ["answer", "clarify", "proposal"].contains(disposition)
      else { throw Failure("只读答复类型不正确") }
      result["readOnlyDisposition"] = disposition
    }
  }
  if let contract = r["typedIntentContract"] as? Obj {
    if str(contract, "mode") == "propose" {
      let allowed: Set<String> = ["reply", "commands", "intentSpec", "intentEvidence"]
      guard Set(reply.keys) == allowed, raw.isEmpty, let evidence = reply["intentEvidence"] as? [Obj]
      else { throw Failure("结构化提案含有额外操作或无效字段") }
      result["intentEvidence"] = evidence
    }
    // Derive from the actually parsed provider response, never a model's
    // self-reported envelope. Preserve unknown fields for the host's exact check.
    result["typedRawCommands"] = raw
    if reply["intentSpec"] != nil {
      guard let typed = reply["intentSpec"] as? Obj else { throw Failure("有类型方案格式无效") }
      result["intentSpec"] = typed
    }
  }
  if verifying {
    guard ["passed", "needsChanges", "blocked", "informational"].contains(str(completion, "status")),
          !str(completion, "summary").trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
    else { throw Failure("验收回复须包含 completionCheck.status 及已核对结果") }
    result["completionCheck"] = ["status": str(completion, "status"), "summary": String(str(completion, "summary").prefix(420))]
  }
  if let summary = reply["planSummary"] as? String, !summary.isEmpty {
    result["planSummary"] = String(summary.prefix(360))
  }
  if let name = reply["suggestedProjectName"] as? String, !name.isEmpty {
    result["suggestedProjectName"] = String(name.prefix(48))
  }
  return result
}
