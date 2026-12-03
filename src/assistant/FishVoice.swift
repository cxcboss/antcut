import Foundation

// Fish's instant cloning endpoint requires MessagePack binary references.
private func packedLength(_ tag: UInt8, _ count: Int) -> Data {
  let n = UInt32(count)
  return Data([
    tag, UInt8(truncatingIfNeeded: n >> 24), UInt8(truncatingIfNeeded: n >> 16),
    UInt8(truncatingIfNeeded: n >> 8), UInt8(truncatingIfNeeded: n),
  ])
}
private func packedString(_ s: String) -> Data {
  let bytes = Data(s.utf8)
  return packedLength(0xdb, bytes.count) + bytes
}
func fishSpeech(_ conn: Obj, _ text: String, _ features: Obj, _ output: URL) throws {
  let reference = str(features, "referenceAudio")
  let transcript = str(features, "referenceText")
  guard !reference.isEmpty, !transcript.isEmpty else {
    throw Failure("参考音色需要已学习的音频及其转写；请添加含人声的参考，或提供同名 TXT。")
  }
  let endpoint = try fishEndpoint(conn)
  var samples = features["referenceSamples"] as? [Obj] ?? []
  if samples.isEmpty { samples = [["audio": reference, "text": transcript]] }
  samples = Array(samples.suffix(3))
  var body = Data([0x83])
  body += packedString("text") + packedString(text)
  body += packedString("format") + packedString("wav")
  body += packedString("references") + Data([0x90 | UInt8(samples.count)])
  for sample in samples {
    let bytes = try Data(contentsOf: url(str(sample, "audio")))
    guard bytes.count <= 16_000_000, body.count + bytes.count <= 24_000_000 else {
      throw Failure("参考音频超过合成服务的请求上限")
    }
    body +=
      Data([0x82]) + packedString("audio") + packedLength(0xc6, bytes.count) + bytes
      + packedString("text") + packedString(str(sample, "text"))
  }
  var req = URLRequest(url: endpoint)
  req.timeoutInterval = 180
  req.httpMethod = "POST"
  req.httpBody = body
  req.setValue("application/msgpack", forHTTPHeaderField: "Content-Type")
  let key = str(conn, "apiKey")
  let model = str(conn, "model")
  if !key.isEmpty { req.setValue("Bearer " + key, forHTTPHeaderField: "Authorization") }
  if !model.isEmpty { req.setValue(model, forHTTPHeaderField: "model") }
  let audio = try httpData(req)
  guard audio.count > 44, audio.prefix(4) == Data("RIFF".utf8) else {
    throw Failure("参考音色服务未返回 WAV 音频")
  }
  try audio.write(to: output, options: .atomic)
}

func fishEndpoint(_ conn: Obj) throws -> URL {
  var base = str(conn, "endpoint")
  if base.isEmpty { base = "https://api.fish.audio" }
  while base.hasSuffix("/") { base.removeLast() }
  if !base.hasSuffix("/v1/tts") { base += base.hasSuffix("/v1") ? "/tts" : "/v1/tts" }
  guard let endpoint = URL(string: base), let host = endpoint.host, endpoint.user == nil,
    endpoint.password == nil,
    endpoint.scheme == "https"
      || (endpoint.scheme == "http" && ["localhost", "127.0.0.1", "[::1]", "::1"].contains(host))
  else { throw Failure("语音服务需要 HTTPS 或本机 HTTP") }
  return endpoint
}
