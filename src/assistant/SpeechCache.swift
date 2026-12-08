import CryptoKit
import Foundation

func cachedSpeech(_ r: Obj) throws -> Obj {
  let output = str(r, "output")
  guard !output.isEmpty else { throw Failure("缺少配音输出路径") }
  let requested = str(r, "cacheDir")
  let cache =
    (requested.isEmpty
      ? voiceRuntime.deletingLastPathComponent().appendingPathComponent("SpeechCache")
      : url(requested).appendingPathComponent("speech-v1"))
  try fm.createDirectory(
    at: cache, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  let style = r["style"] as? Obj ?? [:]
  let features = style["features"] as? Obj ?? [:]
  let c = r["connection"] as? Obj ?? [:]
  let voice = try speechVoice(style, c)
  var relevant: Obj = [
    "text": str(r, "text"), "durationMs": num(r, "durationMs"), "rateWPM": num(r, "rateWPM"),
    "format": url(output).pathExtension, "version": 5, "voicePreset": voice.id,
    "source": voice.source, "effectiveRate": styleRate(style),
  ]
  if r["fitVoiceSlot"] as? Bool == true { relevant["fitVoiceSlot"] = true }
  if r["paragraphSpeech"] as? Bool == true { relevant["paragraphSpeech"] = true }
  let reportedModel: String
  switch voice {
  case .system(let name):
    reportedModel = "macOS 系统语音 · " + name
    relevant["systemVoice"] = name
    relevant["systemVersion"] = ProcessInfo.processInfo.operatingSystemVersionString
    relevant["voiceProfile"] = features["voiceProfile"]
  case .fish:
    let configured = str(c, "model")
    reportedModel = configured.isEmpty ? "Fish Audio 服务默认模型" : configured
    for key in ["id", "endpoint", "model"] { relevant["service." + key] = c[key] }
    var samples = features["referenceSamples"] as? [Obj] ?? []
    let recording = try localReference(features)
    if samples.isEmpty {
      samples = [["audio": recording.path, "text": str(features, "referenceText")]]
    }
    relevant["referenceSamples"] = try samples.suffix(3).map {
      ["sha": try digest(url(str($0, "audio"))), "text": str($0, "text")]
    }
  case .edge(let entry):
    reportedModel = String(entry.id.dropFirst("azure:".count))
    relevant["engine"] = entry.backend == "azure" ? "azure-speech-rest" : "msedge-tts-2.1.1"
    relevant["service"] = str(c, "endpoint")
  case .localReference, .preset:
    if case .preset(let entry) = voice {
      relevant["referenceSha256"] = entry.audioSha256
      relevant["excerptMs"] = entry.excerptMs
      relevant["transcript"] = entry.referenceText
    } else {
      relevant["referenceSha256"] = try digest(localReference(features))
      relevant["transcript"] = str(features, "referenceText")
    }
    let model = try localSpeechModel(style, c)
    reportedModel = model.lastPathComponent
    relevant["model"] = try modelCacheIdentity(model)
    if str(r, "speechMode") == "fast" { relevant["fast"] = true }
    relevant["inference"] = try digest(voiceResources.appendingPathComponent("synthesize.py"))
  }
  let hash = SHA256.hash(data: try data(relevant)).map { String(format: "%02x", $0) }.joined()
  let sound = cache.appendingPathComponent(hash + "." + url(output).pathExtension)
  let meta = cache.appendingPathComponent(hash + ".json")
  let target = url(output)
  try fm.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
  if let d = try? Data(contentsOf: meta), var result = try? object(d),
    let bytes = try? Data(contentsOf: sound), !bytes.isEmpty,
    (!voice.id.hasPrefix("azure:") ||
      ((try? meta.resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate
        .map { Date().timeIntervalSince($0) < 24 * 60 * 60 } ?? false)),
    str(result, "audioSha256")
      == SHA256.hash(data: bytes).map({ String(format: "%02x", $0) }).joined()
  {
    try bytes.write(to: target, options: .atomic)
    result.removeValue(forKey: "audioSha256")
    result["path"] = output
    result["cached"] = true
    result["usage"] = ["localHits": 1, "model": reportedModel]
    return result
  }
  var (result, bytes) = try speak(r, voice: voice)
  var usage = result["usage"] as? Obj ?? [:]
  usage["model"] = reportedModel
  result["usage"] = usage
  // The audio and its metadata become visible in this order. A cancelled write
  // leaves an audio file that a later request can replace safely.
  try bytes.write(to: sound, options: .atomic)
  var persisted = result
  persisted.removeValue(forKey: "path")
  persisted["audioSha256"] = SHA256.hash(data: bytes).map { String(format: "%02x", $0) }.joined()
  try data(persisted).write(to: meta, options: .atomic)
  try bytes.write(to: target, options: .atomic)
  result["cached"] = false
  trimSpeechCache(cache)
  return result
}

private func modelCacheIdentity(_ model: URL) throws -> Obj {
  // Hashing gigabyte weights on each cache hit defeats speech reuse. Track every
  // shard and its version metadata, including the separately trained speech tokenizer.
  var files = Obj()
  for directory in [model, model.appendingPathComponent("speech_tokenizer")] {
    let keys: Set<URLResourceKey> = [.fileSizeKey, .contentModificationDateKey]
    let entries = try fm.contentsOfDirectory(
      at: directory, includingPropertiesForKeys: Array(keys), options: .skipsHiddenFiles)
    for file in entries where ["json", "txt", "safetensors"].contains(file.pathExtension) {
      let attributes = try file.resourceValues(forKeys: keys)
      let name = directory.lastPathComponent + "/" + file.lastPathComponent
      files[name] =
        [
          "bytes": attributes.fileSize ?? 0,
          "modified": attributes.contentModificationDate?.timeIntervalSince1970 ?? 0,
        ] as Obj
    }
  }
  return ["path": model.standardizedFileURL.path, "files": files]
}

private func trimSpeechCache(_ cache: URL) {
  let keys: [URLResourceKey] = [.fileSizeKey, .contentModificationDateKey]
  guard
    let files = try? fm.contentsOfDirectory(
      at: cache, includingPropertiesForKeys: keys, options: .skipsHiddenFiles)
  else { return }
  let entries = files.filter { $0.pathExtension != "json" }.compactMap {
    file -> (URL, Int, Date)? in
    guard let v = try? file.resourceValues(forKeys: Set(keys)), let bytes = v.fileSize else {
      return nil
    }
    return (file, bytes, v.contentModificationDate ?? .distantPast)
  }
  var total = entries.reduce(0) { $0 + $1.1 }
  let limit = 256 * 1024 * 1024
  if total <= limit { return }
  for (file, size, _) in entries.sorted(by: { $0.2 < $1.2 }) where total > limit {
    try? fm.removeItem(at: file.deletingPathExtension().appendingPathExtension("json"))
    try? fm.removeItem(at: file)
    total -= size
  }
}
