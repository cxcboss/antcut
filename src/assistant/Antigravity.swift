import Foundation

// ACP uses an isolated CLI profile with explicit tool-deny rules. Authentication
// stays with Google's CLI. The editor never opens its credential database.
func acpText(_ prompt: String?, _ conn: Obj, images: [Data] = [], audio: [Data] = []) throws -> (String, Obj) {
  let root = fm.homeDirectoryForCurrentUser.appendingPathComponent(".gemini/ant-editor-acp")
  try fm.createDirectory(at: root, withIntermediateDirectories: true)
  let file = root.appendingPathComponent("settings.json")
  var settings = (try? object(Data(contentsOf: file))) ?? [:]
  let deny = [
    "command(*)", "read_file(*)", "write_file(*)", "read_url(*)", "execute_url(*)", "mcp(*)",
    "unsandboxed(*)",
  ]
  settings["permissions"] = ["deny": deny]
  settings["agentMode"] = "plan"
  try data(settings).write(to: file, options: .atomic)
  let cwd = try speechTemp()
  defer { try? fm.removeItem(at: cwd) }
  let p = Process()
  let input = Pipe()
  let out = Pipe()
  supervised(
    p, executable: try officialCLI("agy", conn),
    arguments: [
      "acp", "--app-data-dir", "ant-editor-acp", "--sandbox",
      "--include-default-customizations=false", "--disable-telemetry",
    ])
  var env = ProcessInfo.processInfo.environment
  for key in ["GEMINI_API_KEY", "GOOGLE_API_KEY", "GOOGLE_APPLICATION_CREDENTIALS"] {
    env.removeValue(forKey: key)
  }
  p.environment = env
  p.currentDirectoryURL = cwd
  p.standardInput = input
  p.standardOutput = out
  p.standardError = FileHandle.nullDevice
  try p.run()
  defer {
    try? input.fileHandleForWriting.close()
    if p.isRunning { p.terminate() }
  }
  let watch = DispatchWorkItem { if p.isRunning { p.terminate() } }
  DispatchQueue.global().asyncAfter(deadline: .now() + 180, execute: watch)
  defer { watch.cancel() }
  var buffered = Data()
  var message = ""
  var usage: Obj = ["provider": "gemini-acp"]
  func send(_ obj: Obj) throws {
    var d = try data(obj)
    d.append(10)
    try input.fileHandleForWriting.write(contentsOf: d)
  }
  func next() throws -> Obj {
    while true {
      if let newline = buffered.firstIndex(of: 10) {
        let line = Data(buffered[..<newline])
        buffered.removeSubrange(...newline)
        if let o = try? object(line) { return o }
        continue
      }
      let chunk = out.fileHandleForReading.availableData
      guard !chunk.isEmpty else {
        throw Failure("Google 运行时已退出，请使用 agy acp --app-data-dir ant-editor-acp --login 完成登录")
      }
      buffered.append(chunk)
      guard buffered.count < 8_000_000 else { throw Failure("ACP 消息过长") }
    }
  }
  func request(_ id: Int, _ method: String, _ params: Obj) throws -> Obj {
    try send(["jsonrpc": "2.0", "id": id, "method": method, "params": params])
    while true {
      let event = try next()
      if let method = event["method"] as? String {
        if let rpcID = event["id"] {
          if method == "session/request_permission" {
            try send([
              "jsonrpc": "2.0", "id": rpcID, "result": ["outcome": ["outcome": "cancelled"]],
            ])
          } else {
            try send([
              "jsonrpc": "2.0", "id": rpcID,
              "error": ["code": -32601, "message": "Client tool unavailable"],
            ])
          }
          throw Failure("Google 运行时请求了客户端工具，本次请求已中止")
        } else if method == "session/update", let body = event["params"] as? Obj,
          let update = body["update"] as? Obj,
          let kind = update["sessionUpdate"] as? String
        {
          if kind == "tool_call" || kind == "tool_call_update" { throw Failure("Google 运行时调用了工具，本次请求已中止") }
          if kind == "agent_message_chunk", let content = update["content"] as? Obj { message += str(content, "text") }
          guard message.utf8.count < 8_000_000 else { throw Failure("Google 运行时回复过长") }
        }
        continue
      }
      guard num(event, "id") == id else { continue }
      if let error = event["error"] as? Obj {
        throw Failure(
          "Google 运行时：" + str(error, "message")
            + "。如需登录，执行 agy acp --app-data-dir ant-editor-acp --login")
      }
      guard let result = event["result"] as? Obj else { throw Failure("Google 运行时返回了无效响应") }
      return result
    }
  }
  let handshake = try request(
    1, "initialize",
    [
      "protocolVersion": 1, "clientCapabilities": [:],
      "clientInfo": ["name": "AntEditor", "version": "1"],
    ])
  guard num(handshake, "protocolVersion") == 1 else { throw Failure("Google 运行时未协商 ACP 协议版本 1") }
  let caps = handshake["agentCapabilities"] as? Obj ?? [:]
  let promptCaps = caps["promptCapabilities"] as? Obj ?? [:]
  if !audio.isEmpty && promptCaps["audio"] as? Bool != true { throw Failure("所选 Google 模型未报告音频输入能力，请提供同名字幕或文稿，或选择支持音频的云端模型") }
  if !images.isEmpty {
    guard promptCaps["image"] as? Bool == true else { throw Failure("该 Google 运行时未报告图像输入能力") }
  }
  let session = try request(2, "session/new", ["cwd": cwd.path, "mcpServers": []])
  let id = str(session, "sessionId")
  guard !id.isEmpty else { throw Failure("Google 运行时未返回会话") }
  guard let prompt = prompt else { return ("Google 官方运行时会话连接成功。", usage) }
  if !str(conn, "model").isEmpty {
    _ = try request(3, "session/set_model", ["sessionId": id, "modelId": str(conn, "model")])
  }
  let result = try request(
    4, "session/prompt",
    [
      "sessionId": id,
      "prompt": [["type": "text", "text": prompt]]
        + images.map {
          ["type": "image", "mimeType": "image/jpeg", "data": $0.base64EncodedString()]
        } + audio.map { ["type": "audio", "mimeType": "audio/wav", "data": $0.base64EncodedString()] },
    ])
  guard str(result, "stopReason") == "end_turn", !message.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else { throw Failure("Google 运行时未返回完整答复") }
  if let u = result["usage"] as? Obj {
    usage["input"] = u["inputTokens"]
    usage["output"] = u["outputTokens"]
    usage["cached"] = u["cachedReadTokens"]
  }
  usage["remoteRequests"] = 1
  return (message, usage)
}
