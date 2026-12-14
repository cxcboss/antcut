import CryptoKit
import Darwin
import Foundation

// These fields describe the provider's transport or a binary UI preview, never an edit.
private let privatePlanFields: Set<String> = [
  "apikey", "accesstoken", "refreshtoken", "idtoken", "token", "authorization", "password",
  "secret", "clientsecret", "credential", "credentials", "privatekey", "headers", "cookie",
  "auth", "bearertoken", "apitoken", "lasttest", "lasterror", "haskey",
  "endpoint", "visionendpoint", "ttsendpoint", "clipath", "thumbnail", "filmstrip", "waveform",
]
private func sanitizedPlanValue(_ value: Any) -> Any {
  if let fields = value as? Obj {
    var clean = Obj()
    for (key, child) in fields {
      let normalized = key.lowercased().filter { $0.isLetter || $0.isNumber }
      if !privatePlanFields.contains(normalized), !normalized.hasSuffix("apikey"),
        !normalized.hasSuffix("password"), !normalized.hasSuffix("accesstoken"),
        !normalized.hasSuffix("refreshtoken"), !normalized.hasSuffix("clientsecret")
      { clean[key] = sanitizedPlanValue(child) }
    }
    return clean
  }
  if let array = value as? [Any] { return array.map(sanitizedPlanValue) }
  return value
}

// The compact route has a closed grammar. Mixed, relative, creative and conversational edits
// keep the complete editor context and command catalog.
private func explicitSelectedVolume(_ r: Obj) -> Obj? {
  let prompt = str(r, "prompt")
  guard (r["guidance"] as? [Any] ?? []).isEmpty, r["remainingCommands"] == nil,
    r["isSteering"] as? Bool != true, (r["attachments"] as? [Any] ?? []).isEmpty,
    let raw = extract(prompt,
      #"^\s*(?:请)?(?:把|将)?(?:当前)?(?:选中的?|所选的?|选段|这个|这段)(?:视频|音频|音轨)?(?:片段)?(?:的)?音量\s*(?:调整到|调到|调至|调为|调成|设置为|设为|改为|改成)\s*([0-9]+(?:\.[0-9]+)?)\s*[%％]\s*[。！.!]?\s*$"#),
    let percentage = Double(raw), (0...100).contains(percentage),
    let clips = (r["project"] as? Obj)?["clips"] as? [Obj],
    let selected = clips.first(where: { str($0, "id") == str(r, "selectedClipId") }),
    selected["audioDetached"] as? Bool != true, !str(selected, "id").isEmpty, ["video", "audio", "voice", "music"].contains(str(selected, "track"))
  else { return nil }
  return ["type": "volume", "clipId": str(selected, "id"), "volume": percentage / 100]
}

private func matchesSelectedVolume(_ plan: Obj, _ expected: Obj?) -> Bool {
  guard let expected else { return true }
  guard let commands = plan["commands"] as? [Obj], commands.count == 1 else { return false }
  return (commands[0] as NSDictionary).isEqual(to: expected)
}

private func compactCodexPayload(_ payload: Obj) -> Obj {
  var compact = sanitizedPlanValue(payload) as? Obj ?? [:]
  if var library = compact["library"] as? Obj {
    for (key, value) in library {
      guard let rows = value as? [Obj], rows.count >= 3, let first = rows.first else { continue }
      let fields = first.keys.sorted()
      guard !fields.isEmpty, rows.allSatisfy({ $0.keys.sorted() == fields }) else { continue }
      library[key] = ["fields": fields, "rows": rows.map { row in fields.map { row[$0] ?? NSNull() } }] as Obj
    }
    compact["library"] = library
  }
  if var chat = compact["conversation"] as? [Obj], let last = chat.last,
    str(last, "role") == "user", str(last, "text") == str(compact, "prompt")
  {
    chat.removeLast()
    compact["conversation"] = chat
  }
  if var refs = compact["analysis"] as? [Obj] {
    for i in refs.indices {
      guard var analysis = refs[i]["analysis"] as? Obj, var segments = analysis["segments"] as? [Obj]
      else { continue }
      for j in segments.indices where segments[j]["localDescription"] as? String == segments[j]["description"] as? String {
        segments[j].removeValue(forKey: "localDescription")
      }
      analysis["segments"] = segments
      refs[i]["analysis"] = analysis
    }
    compact["analysis"] = refs
  }
  return compact.filter { key, value in
    if key == "remainingCommands" { return true } // An explicitly empty steering queue is meaningful.
    if let a = value as? [Any] { return !a.isEmpty }
    if let o = value as? Obj { return !o.isEmpty }
    if let s = value as? String { return !s.isEmpty }
    return !(value is NSNull)
  }
}

private func planFileStamp(_ path: String) -> [String] {
  var info = stat()
  guard path.hasPrefix("/"), stat(path, &info) == 0 else { return [] }
  return [String(info.st_dev), String(info.st_ino), String(info.st_size),
          String(info.st_mtimespec.tv_sec), String(info.st_mtimespec.tv_nsec),
          String(info.st_ctimespec.tv_sec), String(info.st_ctimespec.tv_nsec)]
}

private func planMediaStamps(_ r: Obj) -> Obj {
  let assets = (r["project"] as? Obj)?["assets"] as? [Obj] ?? []
  let style = r["style"] as? Obj ?? [:]
  let features = style["features"] as? Obj ?? [:]
  let refs = features["references"] as? [Obj] ?? []
  var paths = (assets + refs).map { str($0, "path") }
  paths += refs.map { str($0, "voiceAudio") }
  paths += [str(style, "referenceAudio"), str(features, "referenceAudio")]
  paths += (r["attachments"] as? [Any] ?? []).map { ($0 as? String) ?? str($0 as? Obj ?? [:], "path") }
  var stamps = Obj()
  for path in Set(paths) where path.hasPrefix("/") { stamps[path] = planFileStamp(path) }
  return stamps
}

func codexEditorPlan(_ r: Obj, _ connection: Obj, system: String, payload: Obj, geometryOnly:Bool=false) throws -> Obj {
  let verifying = str(r,"executionMode") == "verify"
  let typed = r["typedIntentContract"] is Obj || r["opaqueFinitePlan"] as? Bool == true || r["opaqueWholePlan"] as? Bool == true
  // The absolute-volume shortcut is an edit plan, never a verification or
  // typed contract. Those requests retain their complete restricted schema.
  let volume = (geometryOnly || verifying || typed || str(payload,"selectedClipId") != str(r,"selectedClipId")) ? nil : explicitSelectedVolume(r)
  let instructions: String
  let input: Obj
  if volume != nil {
    instructions = "只按 prompt 把选段音量设置为给定百分比。输出 JSON，reply 是一句简短中文，commands 仅含一条 {\"type\":\"volume\",\"clipId\":选段 ID,\"volume\":0 到 1 的数值}。"
    input = ["selectedClipId": str(payload, "selectedClipId"), "prompt": str(payload, "prompt")]
  } else {
    instructions = system
    input = r["opaqueWholePlan"] as? Bool == true ? payload : compactCodexPayload(payload)
  }
  let user = String(decoding: try data(input), as: UTF8.self)
  func generate() throws -> Obj {
    var counts = Obj()
    var checks = [Obj]()
    func validated(_ text: String) throws -> Obj {
      let parsed: Obj
      do { parsed = try parsedMessage(text) }
      catch {
        if verifying {
          throw CompletionProtocolFailure(reason:"plan_reply_not_json",field:"completionCheck",message:"验收回复缺少可读取的 JSON 对象",previousStatus:"missing",rawCommandCount:nil)
        }
        throw error
      }
      let result = try checkedPlan(parsed, r, geometryOnly:geometryOnly)
      guard !oversizedSceneNarration(result, r) else {
        throw Failure("每条旁白需要对应一个短句，长度应和朗读时间相符")
      }
      if verifying {
        var row: Obj = ["attempt":checks.count+1,"completionStatus":str(parsed["completionCheck"] as? Obj ?? [:],"status")]
        if let count=(parsed["commands"] as? [Any])?.count { row["rawCommandCount"]=count }
        checks.append(row)
      }
      return result
    }
    func rejected(_ error: Error, retry: Bool) -> Bool {
      guard let failure=error as? CompletionProtocolFailure else { return false }
      var row=failure.diagnostic;row["attempt"]=checks.count+1;row["retry"]=retry
      checks.append(row);return true
    }
    func stopped(_ error: Error) -> Obj {
      return ["error":error.localizedDescription,"usage":counts,"planChecks":checks,"cached":false]
    }
    let (text, initialCounts) = try codexText(instructions, connection, user: user)
    counts = initialCounts
    counts["remoteRequests"] = 1
    var result: Obj
    do {
      result = try validated(text)
    } catch {
      let protocolRejected=rejected(error,retry:!typed)
      if typed {
        if protocolRejected { return stopped(error) }
        throw Failure(error.localizedDescription,usage:counts)
      }
      let retryInput = try planRepairInput(input, error)
      var correction = "validationFeedback 记录上次方案的校验错误。修正该错误并保留用户其他要求，使用原项目中的 ID，只输出完整 JSON。"
      if verifying { correction += "\n"+verificationRepairInstruction }
      do {
        let (revised, used) = try codexText(instructions + "\n" + correction, connection, user: retryInput)
        for key in ["input", "output", "cached"] where used[key] != nil {
          counts[key] = num(counts, key) + num(used, key)
        }
        counts["remoteRequests"] = 2
        result = try validated(revised)
      } catch {
        if rejected(error,retry:false) || (verifying && protocolRejected) { return stopped(error) }
        throw Failure(error.localizedDescription, usage: counts)
      }
    }
    guard matchesSelectedVolume(result, volume) else {
      throw Failure("Codex 返回的片段或音量与本次明确指令不一致，请重试。", usage: counts)
    }
    result["usage"] = counts
    if verifying { result["planChecks"] = checks }
    result["cached"] = false
    return result
  }

  let directory = str(r, "cacheDir")
  let requestID = str(r, "planRequestId")
  // A retry can reuse any plan. Independent messages can only share a confirmed absolute volume
  // assignment. Adding a subtitle, toggling a favorite, undoing or exporting remains a new request.
  guard !geometryOnly, !directory.isEmpty, volume != nil || !requestID.isEmpty else { return try generate() }
  let runtime = try CodexRuntime(connection)
  let executable = runtime.executable.resolvingSymlinksInPath().path
  let state = r.filter { !["cacheDir", "op", "connection", "planRequestId"].contains($0.key) }
  let settings = connection.filter { !["lastTest", "lastError", "hasKey", "name"].contains($0.key) }
  let stamps = planMediaStamps(r)
  let identity: Obj = [
    "format": 1, "system": instructions, "input": input, "state": sanitizedPlanValue(state),
    "files": stamps, "settings": sanitizedPlanValue(settings),
    "cli": executable, "cliStat": planFileStamp(executable),
    "scope": volume == nil ? ["request", requestID] : ["absolute-volume"],
  ]
  let key = SHA256.hash(data: try data(identity)).map { String(format: "%02x", $0) }.joined()
  let store = url(directory).appendingPathComponent("codex-plans-v1")
  do {
    try fm.createDirectory(at: store, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  } catch { return try generate() }
  // A bounded set of OS locks coalesces simultaneous helpers and releases immediately on cancellation.
  let lock = open(store.appendingPathComponent(String(key.prefix(2)) + ".lock").path,
                  O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0o600)
  guard lock >= 0 else { return try generate() }
  defer { close(lock) }
  while flock(lock, LOCK_EX) != 0 {
    if errno != EINTR { return try generate() }
  }
  let record = store.appendingPathComponent(key + ".json")
  if let bytes = try? Data(contentsOf: record), let entry = try? object(bytes),
    str(entry, "key") == key, let plan = entry["plan"] as? Obj, let previous = entry["counts"] as? Obj,
    (stamps as NSDictionary).isEqual(to: planMediaStamps(r)), var result = try? checkedPlan(plan, r),
    matchesSelectedVolume(result, volume)
  {
    var usage: Obj = ["provider": "codex", "input": 0, "cached": 0, "output": 0,
                      "localHits": 1, "remoteRequests": 0]
    usage["model"] = previous["model"]
    usage["savedInputTokens"] = previous["input"]
    usage["savedOutputTokens"] = previous["output"]
    result["cached"] = true
    result["usage"] = usage
    return result
  }
  let result = try generate()
  if result["error"] == nil, (stamps as NSDictionary).isEqual(to: planMediaStamps(r)) {
    let entry: Obj = ["key": key, "plan": result.filter { ["reply", "commands"].contains($0.key) },
                      "counts": result["usage"] as? Obj ?? [:]]
    if let bytes = try? data(entry) {
      try? bytes.write(to: record, options: .atomic)
      try? fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: record.path)
    }
  }
  return result
}
