import Foundation

func edgeSpeech(_ shortName: String, _ text: String, _ directory: URL) throws -> URL {
  let helpers = (Bundle.main.executableURL ?? url(CommandLine.arguments[0])).deletingLastPathComponent()
  let packaged = voiceResources.deletingLastPathComponent().appendingPathComponent("EdgeSpeech/speak.cjs")
  let source = helpers.lastPathComponent == "Helpers"
    ? helpers.appendingPathComponent("../../../../mac/EdgeSpeech/speak.cjs").standardizedFileURL
    : helpers.appendingPathComponent("../mac/EdgeSpeech/speak.cjs").standardizedFileURL
  guard let script = [packaged, source].first(where: { fm.isReadableFile(atPath: $0.path) })
  else { throw Failure("缺少微软语音组件，请重新安装剪辑蚁。") }
  let node = helpers.appendingPathComponent("node")
  let executable = fm.isExecutableFile(atPath: node.path) ? node : try binary("node")
  do {
    let response = try run(executable.path, [script.path],
      input: data(["voice": shortName, "text": text, "directory": directory.path]),
      environment: ["NODE_OPTIONS": "", "NODE_PATH": ""], supervise: true)
    let result = url(str(try object(response), "path"))
    guard result.deletingLastPathComponent().standardizedFileURL == directory.standardizedFileURL,
          try mediaMs(result) > 0 else { throw Failure("微软语音服务返回了无效音频") }
    return result
  } catch {
    let detail = error.localizedDescription.trimmingCharacters(in: .whitespacesAndNewlines)
    throw Failure("微软语音生成失败，请检查网络后重试。 " + String(detail.suffix(320)))
  }
}

private func azureRequest(_ connection: Obj) throws -> URLRequest {
  let key = str(connection, "apiKey")
  guard !key.isEmpty else { throw Failure("请在「模型连接」添加 Azure Speech 资源地址和密钥。") }
  guard var endpoint = URLComponents(string: str(connection, "endpoint")),
    endpoint.scheme == "https", endpoint.user == nil, endpoint.password == nil,
    endpoint.query == nil, endpoint.fragment == nil, endpoint.port == nil,
    let host = endpoint.host?.lowercased(),
    [".tts.speech.microsoft.com", ".tts.speech.azure.cn", ".cognitiveservices.azure.com", ".cognitiveservices.azure.cn"]
      .contains(where: { host.hasSuffix($0) && host.count > $0.count })
  else { throw Failure("请填写 Azure Speech 的 HTTPS 资源地址。") }
  let custom = host.contains(".cognitiveservices.")
  endpoint.path = (custom ? "/tts" : "") + "/cognitiveservices/v1"
  guard let address = endpoint.url else { throw Failure("Azure Speech 资源地址无效。") }
  var request = URLRequest(url: address)
  request.timeoutInterval = 45
  request.setValue(key, forHTTPHeaderField: "Ocp-Apim-Subscription-Key")
  request.setValue("AntCut", forHTTPHeaderField: "User-Agent")
  return request
}

func azureSpeech(_ shortName: String, _ text: String, _ connection: Obj, _ output: URL) throws {
  var request = try azureRequest(connection)
  request.httpMethod = "POST"
  request.setValue("application/ssml+xml", forHTTPHeaderField: "Content-Type")
  request.setValue("riff-24khz-16bit-mono-pcm", forHTTPHeaderField: "X-Microsoft-OutputFormat")
  let escaped = text.replacingOccurrences(of: "&", with: "&amp;")
    .replacingOccurrences(of: "<", with: "&lt;").replacingOccurrences(of: ">", with: "&gt;")
  let language = shortName.split(separator: "-").prefix(2).joined(separator: "-")
  request.httpBody = Data(
    "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='\(language)'><voice name='\(shortName)'>\(escaped)</voice></speak>".utf8)
  let bytes = try httpData(request)
  guard bytes.starts(with: Data("RIFF".utf8)) else { throw Failure("Azure Speech 没有返回 WAV 音频。") }
  try bytes.write(to: output, options: .atomic)
}

func testAzureSpeech(_ connection: Obj) throws -> Obj {
  var request = try azureRequest(connection)
  request.url = request.url?.deletingLastPathComponent().appendingPathComponent("voices/list")
  let voices = try JSONSerialization.jsonObject(with: httpData(request)) as? [Obj] ?? []
  guard !voices.isEmpty else { throw Failure("Azure Speech 未返回音色列表。") }
  let names = Set(voices.map { str($0, "ShortName") })
  let supported = ["zh-CN-XiaohanNeural", "zh-CN-XiaochenNeural", "zh-CN-YunfengNeural"].filter { names.contains($0) }
  return ["reply": "Azure Speech 已连接，当前资源支持 \(supported.count) / 3 个搬运蚁补充音色。"]
}
