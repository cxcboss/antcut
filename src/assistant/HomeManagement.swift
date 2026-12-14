import Foundation

// Ordinary Home has no ambient manager context. The host must supply
// a purpose-shaped envelope; the two specialized legacy calls remain
// distinct and are checked against their own narrow schema below.
private func homeManagementPayload(_ request: Obj) throws -> Obj {
  let system = str(request, "managementRules")
  func stringsSafe(_ value: Any) -> Bool { !locallyPrivatePlanValue(value) }
  func rows(_ value: Any?, required: Set<String>, optional: Set<String> = [], cap: Int = 256) -> Bool {
    guard let values = value as? [Obj], values.count <= cap else { return false }
    return values.allSatisfy { row in
      required.isSubset(of: Set(row.keys)) && Set(row.keys).isSubset(of: required.union(optional)) &&
      row.allSatisfy { key,value in
        guard stringsSafe(value) else {return false}
        if ["index","timeMs"].contains(key) {return value is NSNumber}
        if ["screenText","labels"].contains(key) {return value is [String]}
        return value is String
      }
    }
  }
  if system.hasPrefix("你是剪辑蚁首页的项目助手。") {
    guard let envelope=request["homeScopeEnvelope"] as? Obj, Set(envelope.keys)==["version","purpose","payload"],
      num(envelope,"version")==1,str(envelope,"purpose")=="ordinary",let p=envelope["payload"] as? Obj,
      Set(p.keys)==["prompt","videos","attachments","focusProjects","library","authorizedActions"],
      let prompt=p["prompt"] as? String,!prompt.isEmpty,prompt.count<=20000,stringsSafe(prompt),
      rows(p["videos"],required:["index"]),rows(p["attachments"],required:["kind"],optional:["role"]),
      rows(p["focusProjects"],required:["id"]),let library=p["library"] as? Obj,Set(library.keys)==["styles"],
      rows(library["styles"],required:["id"],cap:1),let actions=p["authorizedActions"] as? [String],
      !actions.isEmpty,actions.count<=2,actions.allSatisfy({["delegateEdits","learnStyle"].contains($0)})
    else {throw Failure("未获得可安全发送的本轮项目资料")}
    return p
  }
  // Project-title and explicit whole-library organization are separately
  // scoped host operations; never merge ordinary legacy context into them.
  if system.hasPrefix("根据 videos 中已识别的画面和画面文字") {
    guard let prompt=request["prompt"] as? String,stringsSafe(prompt),
      rows(request["videos"],required:["timeMs","description","screenText","labels"],cap:24),
      rows(request["videoCaptions"],required:["timeMs","text"],cap:24)
    else {throw Failure("未获得可安全发送的命名资料")}
    return ["prompt":prompt,"videos":request["videos"]!,"videoCaptions":request["videoCaptions"]!]
  }
  if system.hasPrefix("给剪辑蚁未归档的项目按题材") {
    guard let prompt=request["prompt"] as? String,stringsSafe(prompt),let library=request["library"] as? Obj,
      Set(library.keys)==["projects","folders"],rows(library["projects"],required:["id","name"],cap:10000),
      let folders=library["folders"] as? [String],folders.isEmpty
    else {throw Failure("未获得可安全发送的分类资料")}
    return ["prompt":prompt,"library":library]
  }
  throw Failure("未确认项目助手用途")
}

func homeManagementPlan(_ request: Obj) throws -> Obj {
  let connection = request["connection"] as? Obj ?? [:]
  let system = str(request, "managementRules")
  let payload = try homeManagementPayload(request)
  let ordinary = request["homeScopeEnvelope"] != nil
  let input = String(decoding: try data(payload), as: UTF8.self)
  func ask(_ instructions: String) throws -> (String, Obj) {
    switch str(connection, "kind") {
    case "codex": return try codexText(instructions, connection, user: input)
    case "gemini" where str(connection, "apiKey").isEmpty: return try acpText(instructions + "\n" + input, connection)
    case "api", "gemini": return try apiText(instructions, input, connection)
    default: throw Failure("请选择一个项目助手模型")
    }
  }
  func checked(_ text: String) throws -> Obj {
    var answer = try parsedMessage(text)
    if ordinary {
      // Let the native guard receive the actual forbidden-field result,
      // including malformed lookups, without another network attempt.
      for key in ["lookups","managerLookups","memoryUpdates"] {
        if let field=answer[key], (field as? [Any] ?? [NSNull()]).count>0 {
          answer["reply"] = ""
          answer["commands"] = [Obj]()
          return answer
        }
      }
    }
    guard answer["reply"] is String, let commands = answer["commands"] as? [Obj], commands.count <= 24 else {
      throw Failure("模型没有返回有效的项目任务计划")
    }
    return answer
  }
  let (response, firstUsage) = try ask(system)
  var usage = firstUsage
  var answer: Obj
  do {
    answer = try checked(response)
  } catch {
    if ordinary {throw Failure(error.localizedDescription, usage: usage)}
    do {
      let (revised, secondUsage) = try ask(system + "\n请重试，只输出完整的 JSON 对象。")
      for key in ["input", "output", "cached", "remoteRequests"] where secondUsage[key] != nil {
        usage[key] = num(usage, key) + num(secondUsage, key)
      }
      answer = try checked(revised)
    } catch {
      throw Failure(error.localizedDescription, usage: usage)
    }
  }
  answer["usage"] = usage
  return answer
}
