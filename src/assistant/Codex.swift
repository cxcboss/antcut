import Foundation

struct CodexRuntime {
  let executable: URL
  let searchPath: String

  init(_ connection: Obj) throws {
    let home = fm.homeDirectoryForCurrentUser
    let env = ProcessInfo.processInfo.environment
    var directories = (env["PATH"] ?? "").components(separatedBy: ":")
    directories += [
      home.path + "/.local/bin", home.path + "/.npm-global/bin", home.path + "/.volta/bin",
      home.path + "/.local/share/mise/shims", home.path + "/.asdf/shims",
      "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/bin", "/usr/sbin", "/sbin",
      home.path + "/.codex/packages/npm-cli/bin",
    ]
    let nvm = env["NVM_DIR"].map(url) ?? home.appendingPathComponent(".nvm")
    let versions = nvm.appendingPathComponent("versions/node")
    if let entries = try? fm.contentsOfDirectory(atPath: versions.path) {
      directories += entries.filter { $0.hasPrefix("v") }
        .sorted { $0.compare($1, options: .numeric) == .orderedDescending }
        .map { versions.appendingPathComponent($0 + "/bin").path }
    }
    var seen = Set<String>()
    directories = directories.filter { $0.hasPrefix("/") && seen.insert($0).inserted }
    let custom = str(connection, "cliPath").trimmingCharacters(in: .whitespacesAndNewlines)
    let candidates: [URL]
    if custom.isEmpty {
      var paths = directories.map { url($0).appendingPathComponent("codex") }
      paths.append(home.appendingPathComponent(".codex/packages/standalone/current/bin/codex"))
      for apps in [url("/Applications"), home.appendingPathComponent("Applications")] {
        paths += [
          apps.appendingPathComponent("Codex.app/Contents/Resources/codex"),
          apps.appendingPathComponent("ChatGPT.app/Contents/Resources/codex-cli/bin/codex"),
          apps.appendingPathComponent("ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS/codex"),
        ]
      }
      candidates = paths
    } else {
      candidates = [try officialCLI("codex", connection)]
    }
    var missingNode = false
    for candidate in candidates {
      guard fm.isExecutableFile(atPath: candidate.path),
        (try? candidate.resolvingSymlinksInPath().resourceValues(forKeys: [.isRegularFileKey])
          .isRegularFile) == true
      else { continue }
      // npm's launcher uses /usr/bin/env node, even when launched by absolute path from Finder.
      let bin = candidate.deletingLastPathComponent().path
      let childPath = [bin] + directories.filter { $0 != bin }
      if let file = try? FileHandle(forReadingFrom: candidate) {
        let header = try? file.read(upToCount: 80)
        try? file.close()
        if let header, header.starts(with: Data("#!/usr/bin/env node".utf8)),
          !childPath.contains(where: { fm.isExecutableFile(atPath: $0 + "/node") })
        {
          missingNode = true
          continue
        }
      }
      executable = candidate
      searchPath = childPath.joined(separator: ":")
      return
    }
    if missingNode {
      throw Failure("这份 Codex CLI 需要 Node.js。请安装 Node.js，或在连接设置中选择官方独立版 Codex。")
    }
    throw Failure("未找到官方 Codex CLI。请安装 Codex，或在连接设置中指定可执行文件。")
  }
}

private struct CodexEvents {
  var message = ""
  var failure: String?
  var lastError = ""
  var runtimeTool = false
  var usage: Obj = ["provider": "codex", "remoteRequests": 1]

  init(_ bytes: Data, model: String) {
    if !model.isEmpty { usage["model"] = model }
    for line in bytes.split(separator: 0x0a) {
      guard let event = try? object(Data(line)) else { continue }
      switch str(event, "type") {
      case "thread.started", "turn.started":
        if let reported = event["model"] as? String { usage["model"] = reported }
      case "turn.completed":
        if let counts = event["usage"] as? Obj {
          usage["input"] = counts["input_tokens"]
          usage["cached"] = counts["cached_input_tokens"]
          usage["output"] = counts["output_tokens"]
        }
      case "error": lastError = str(event, "message")
      case "turn.failed":
        failure = str(event["error"] as? Obj ?? [:], "message")
      case "item.started", "item.completed":
        let item = event["item"] as? Obj ?? [:]
        switch str(item, "type") {
        case "agent_message":
          if str(event, "type") == "item.completed" { message = str(item, "text") }
        case "reasoning": break
        default: runtimeTool = true
        }
      default: break
      }
    }
  }
}

private func codexFailure(_ detail: String, status: Int32 = 0) -> Failure {
  let lower = detail.lowercased()
  func mentions(_ terms: [String]) -> Bool { terms.contains { lower.contains($0) } }
  if lower.contains("model") && mentions(["model_not_found", "unsupported", "not supported",
      "not available", "was not found", "does not exist", "not a supported model", "unknown model"]) {
    return Failure("当前账号无法使用所填的 Codex 模型。请在连接设置中清空模型以使用官方默认，或填写账号可用的模型。")
  }
  if mentions(["not logged in", "not authenticated", "please log in", "please sign in", "login required",
               "unauthorized", "401", "refresh token", "refresh_token"]) {
    return Failure("Codex 尚未登录或登录已过期。请在模型连接中点击官方授权，再重试。")
  }
  if mentions(["usage limit", "usage_limit", "insufficient_quota", "quota exceeded"]) {
    return Failure("Codex 账号已达到使用额度。请查看官方额度或在额度恢复后重试。")
  }
  if mentions(["rate limit", "rate_limit", "429", "too many requests"]) {
    return Failure("Codex 当前请求受限，请稍后重试。")
  }
  if mentions(["unexpected argument", "unknown feature", "unrecognized option", "unsupported option",
               "error loading config.toml: invalid type"]) {
    return Failure("这份 Codex CLI 不支持剪辑蚁需要的调用参数。请更新官方 Codex CLI 或在连接设置中更换可执行文件。")
  }
  if mentions(["node: no such file", "node: not found"]) {
    return Failure("Codex CLI 找不到 Node.js。请检查 Node.js 安装，或选择官方独立版 Codex。")
  }
  if mentions(["connection", "network", "timed out", "timeout", "error sending request",
               "stream disconnected", "could not resolve", "dns", "service unavailable", "503", "502"]) {
    return Failure("未能完成到 Codex 服务的请求。请检查网络连接后重试。")
  }
  return Failure(status == 0 ? "Codex 未返回完整答复，请重试。"
    : "Codex 请求失败（退出码 \(status)）。请测试连接并检查当前账号和模型。")
}

func codexText(_ instructions: String, _ connection: Obj, user: String = "请按要求返回 JSON。",
               images: [Data] = []) throws -> (String, Obj) {
  let runtime = try CodexRuntime(connection)
  let tmp = try speechTemp()
  defer { try? fm.removeItem(at: tmp) }
  let reply = tmp.appendingPathComponent("reply")
  let policy = tmp.appendingPathComponent("instructions.txt")
  let directive = "你在剪辑蚁内处理给定的编辑数据。只输出所要求的 JSON，由宿主校验并执行。禁止调用运行时工具。\n" + instructions
  try Data(directive.utf8).write(to: policy)
  let encoder = JSONEncoder()
  encoder.outputFormatting = .withoutEscapingSlashes
  let policyPath = String(decoding: try encoder.encode(policy.path), as: UTF8.self)
  var args = [
    "exec", "--ignore-user-config", "--ephemeral", "--skip-git-repo-check", "-s", "read-only",
    "-c", "approval_policy=\"never\"", "-c", "web_search=\"disabled\"",
    "-c", "model_instructions_file=" + policyPath, "-c", "project_doc_max_bytes=0",
    "-c", "skills.include_instructions=false", "-c", "include_environment_context=false",
    "-c", "include_collaboration_mode_instructions=false", "-c", "agents.enabled=false",
    "-c", "tools.update_plan.enabled=false", "-c", "tools.experimental_request_user_input.enabled=false",
    "-c", "features.code_mode.excluded_tool_namespaces=[\"functions\",\"clock\",\"collaboration\"]",
    "--disable", "shell_tool", "--disable", "unified_exec", "--disable", "apps",
    "--disable", "plugins", "--disable", "multi_agent", "-C", tmp.path, "--json", "-o", reply.path,
  ]
  for feature in ["hooks", "memories", "multi_agent_v2", "browser_use", "computer_use",
                  "view_image", "image_generation", "skill_search", "tool_suggest", "sleep_tool"] {
    args += ["-c", "features.\(feature)=false"]
  }
  let model = str(connection, "model").trimmingCharacters(in: .whitespacesAndNewlines)
  if !model.isEmpty { args += ["-m", model] }
  for (index, image) in images.enumerated() {
    let file = tmp.appendingPathComponent("frame-\(index).jpg")
    try image.write(to: file)
    args.append("--image=" + file.path)
  }
  args += ["--", "-"]
  let result = try run(
    runtime.executable.path, args, input: Data(user.utf8), dir: tmp,
    environment: ["PATH": runtime.searchPath], supervise: true
  ) { output, stderr, status in
    let events = CodexEvents(output, model: model)
    return codexFailure([events.failure ?? "", events.lastError, stderr].joined(separator: "\n"), status: status)
  }
  let events = CodexEvents(result, model: model)
  if let failure = events.failure { throw codexFailure(failure + "\n" + events.lastError) }
  guard !events.runtimeTool else { throw Failure("Codex 尝试使用运行时工具，本次剪辑指令已丢弃。") }
  let fileMessage = (try? String(contentsOf: reply, encoding: .utf8))?
    .trimmingCharacters(in: .whitespacesAndNewlines)
  let message = fileMessage.flatMap { $0.isEmpty ? nil : $0 } ?? events.message
  guard !message.isEmpty else { throw codexFailure(events.lastError) }
  return (message, events.usage)
}

func testCodex(_ connection: Obj) throws -> Obj {
  let runtime = try CodexRuntime(connection)
  _ = try run(runtime.executable.path, ["login", "status"], environment: ["PATH": runtime.searchPath],
              supervise: true) { output, stderr, status in
    codexFailure(stderr + "\n" + String(decoding: output, as: UTF8.self), status: status)
  }
  let challenge = String(UUID().uuidString.prefix(8))
  let (reply, usage) = try codexText(
    "这是连通性测试。返回 JSON 对象，probe 字段逐字复制用户提供的校验码。", connection, user: challenge)
  guard let confirmed = try? parsedMessage(reply), str(confirmed, "probe") == challenge else {
    throw Failure("Codex 服务已响应，但未返回本次连接测试的校验码。", usage: usage)
  }
  return ["reply": "Codex 已通过真实模型请求确认连接。", "usage": usage]
}
