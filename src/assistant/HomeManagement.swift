import Foundation

func homeManagementPlan(_ request: Obj) throws -> Obj {
  let connection = request["connection"] as? Obj ?? [:]
  let system = str(request, "managementRules")
  let payload = request.filter {
    ["prompt", "videos", "videoCaptions", "attachments", "library", "conversation", "focusProjects", "memories", "lookupResults", "analysisOutcomes"]
      .contains($0.key)
  }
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
    if let lookups = answer["lookups"] as? [Obj], !lookups.isEmpty {
      if answer["reply"] == nil { answer["reply"] = "" }
      if answer["commands"] == nil { answer["commands"] = [Obj]() }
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
