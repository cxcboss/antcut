import AVFoundation
import CryptoKit
import Foundation

func mediaMs(_ file: URL) throws -> Int {
  let s = CMTimeGetSeconds(AVURLAsset(url: file).duration)
  guard s.isFinite, s > 0 else { throw Failure("音频时长无效") }
  return Int((s * 1000).rounded())
}
func speechTemp() throws -> URL {
  let dir = fm.temporaryDirectory.appendingPathComponent("AntSpeech-" + UUID().uuidString)
  try fm.createDirectory(
    at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  return dir
}
func speak(_ r: Obj, voice: SpeechVoice) throws -> (Obj, Data) {
  let line = str(r, "text").trimmingCharacters(in: .whitespacesAndNewlines)
  let output = str(r, "output")
  guard !line.isEmpty, line.count <= 16000, !output.isEmpty else { throw Failure("缺少配音文案或输出路径") }
  let target = url(output)
  let style = r["style"] as? Obj ?? [:]
  let feat = style["features"] as? Obj ?? [:]
  let temp = try speechTemp()
  defer { try? fm.removeItem(at: temp) }
  let conn = r["connection"] as? Obj ?? [:]
  let fast = str(r, "speechMode") == "fast"
  var peakMemoryGB: Double?
  var raw = temp.appendingPathComponent("voice.wav")
  var source = voice.source
  let requestedRate = num(r, "rateWPM") > 0 ? num(r, "rateWPM") : styleRate(style)
  let explicitRate = num(r, "rateWPM") > 0
  let rate = explicitRate ? requestedRate : min(218, max(157, requestedRate))
  var desired = max(0.65, min(1.8, Double(rate) / 185))
  switch voice {
  case .fish:
    try fishSpeech(conn, line, feat, raw)
  case .edge(let preset):
    let shortName = String(preset.id.dropFirst("azure:".count))
    if preset.backend == "azure" {
      try azureSpeech(shortName, line, conn, raw)
    } else {
      raw = try edgeSpeech(shortName, line, temp)
    }
  case .localReference:
    let recording = try localReference(feat)
    let transcript = str(feat, "referenceText")
    peakMemoryGB = try synthesizeLocal(
      localSpeechModel(style, conn), recording, transcript, transcript.isEmpty ? 12000 : 0, line,
      raw, fast: fast)
  case .preset(let preset):
    let model = try localSpeechModel(style, conn)
    let recording = try presetRecording(preset, temp)
    peakMemoryGB = try synthesizeLocal(
      model, recording, preset.referenceText ?? "", preset.excerptMs ?? 0, line, raw, fast: fast)
  case .system(let name):
    desired = 1
    raw = temp.appendingPathComponent("voice.aiff")
    let text = temp.appendingPathComponent("speech.txt")
    try Data(line.utf8).write(to: text)
    _ = try run(
      "say",
      [
        "-v", name, "-r", String(min(330, max(95, rate))), "-o", raw.path, "-f",
        text.path,
      ])
  }
  let trim = temp.appendingPathComponent("trim.wav")
  var prep =
    "silenceremove=start_periods=1:start_duration=0.015:start_threshold=-56dB,areverse,silenceremove=start_periods=1:start_duration=0.015:start_threshold=-56dB,areverse"
  if case .system = voice, let profile = feat["voiceProfile"] as? Obj,
    let filters = referenceFilter(try acousticProfile(raw), profile)
  {
    prep = filters + "," + prep
    source = "macOS 系统语音 · 已按参考调整音高与明亮度"
  }
  _ = try run(
    "ffmpeg",
    [
      "-nostdin", "-loglevel", "error", "-i", raw.path, "-af",
      prep,
      "-ar", "48000", trim.path,
    ])
  let original = try mediaMs(trim)
  let slot = num(r, "durationMs")
  let replacingSourceVoice = r["fitVoiceSlot"] as? Bool == true
  let paragraph = r["paragraphSpeech"] as? Bool == true
  // atempo works in windows and may land a few milliseconds past its nominal duration.
  let fittingSlot = replacingSourceVoice || paragraph ? max(1, slot - 24) : slot
  let maxFitRate = paragraph ? 1.25 : replacingSourceVoice ? 1.4 : 1.16
  let fitRate = slot > 0 ? min(maxFitRate, Double(original) / Double(fittingSlot)) : desired
  let factor = max(desired, fitRate)
  let finished = temp.appendingPathComponent("finished." + target.pathExtension)
  _ = try run(
    "ffmpeg",
    [
      "-nostdin", "-loglevel", "error", "-i", trim.path, "-af", "atempo=" + String(format: "%.6f", factor),
      "-ar", "48000", finished.path,
    ])
  let duration = try mediaMs(finished)
  var result: Obj = [
    "path": output, "durationMs": duration, "source": source, "characters": line.count,
    "voicePreset": voice.id,
  ]
  result["modelPeakMemoryGB"] = peakMemoryGB
  let isRemote = source.hasPrefix("Fish Audio") || source.hasPrefix("微软神经语音") || source.hasPrefix("Azure Speech")
  result["usage"] = ["provider": source, "ttsCharacters": line.count, "audioMs": duration,
                     "remoteRequests": isRemote ? 1 : 0]
  return (result, try Data(contentsOf: finished))
}
struct ReferenceSpeech {
  var cues = [Obj]()
  var source = "none"
  var windowsRead = 0
  var windowsPlanned = 0
  var retries = 0
  var decodedMs = 0
  var audioEvidence = [Obj]()
}

private func extractReferenceWave(_ input: URL, _ output: URL, _ window: Range<Int>) throws {
  _ = try run("ffmpeg", ["-nostdin", "-loglevel", "error", "-ss", String(Double(window.lowerBound) / 1000),
    "-i", input.path, "-map", "0:a:0", "-t", String(Double(window.count) / 1000), "-vn", "-ar", "16000",
    "-ac", "1", "-c:a", "pcm_s16le", output.path])
}

private struct LearningRecognizer {
  let model: URL
  let cli: URL
  let cache: URL

  init(cache: URL) throws {
    let environment = ProcessInfo.processInfo.environment
    let bundled = Bundle.main.executableURL?.deletingLastPathComponent().deletingLastPathComponent()
      .appendingPathComponent("Resources/models/ggml-small-q5_1.bin")
    if environment["ANT_WHISPER_MODEL"] == nil, let bundled, fm.fileExists(atPath: bundled.path) {
      model = bundled
    } else { model = whisperModelURL() }
    guard fm.fileExists(atPath: model.path) else { throw Failure("缺少本地 Whisper 语音模型") }
    cli = try binary(environment["ANT_WHISPER_CLI"] ?? "whisper-cli")
    let signature = try [model, cli].map { file -> String in
      let values = try file.resourceValues(forKeys: [.fileSizeKey, .contentModificationDateKey])
      return "\(file.path)|\(values.fileSize ?? 0)|\(values.contentModificationDate?.timeIntervalSince1970 ?? 0)"
    }.joined(separator: "\n")
    let fingerprint = SHA256.hash(data: Data(signature.utf8)).map { String(format: "%02x", $0) }.joined()
    self.cache = cache.appendingPathComponent("speech-windows-v3-timed").appendingPathComponent(fingerprint)
    try fm.createDirectory(at: self.cache, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  }

  func read(_ file: URL, temp: URL, window: Range<Int>, preparedWave: URL? = nil) throws -> [Obj] {
    let name = "\(window.lowerBound)-\(window.upperBound)"
    let record = cache.appendingPathComponent(name + ".json")
    if let bytes = try? Data(contentsOf: record), let saved = try? object(bytes),
      num(saved, "startMs") == window.lowerBound, num(saved, "endMs") == window.upperBound,
      let decoded = saved["decodedMs"] as? Int, decoded > 0, decoded <= window.count,
      let cues = saved["cues"] as? [Obj], cues.allSatisfy({ cue in
        let start = num(cue, "startMs"), end = num(cue, "endMs")
        return window.contains(start) && end > start && end <= window.lowerBound + decoded && str(cue, "timing") == "segment" && !str(cue, "text").isEmpty
      }) {
      return cues
    }
    let output = temp.appendingPathComponent("cues-" + name)
    let wave = preparedWave ?? temp.appendingPathComponent("slice-" + name + ".wav")
    if preparedWave == nil { try extractReferenceWave(file, wave, window) }
    let decoded = min(window.count, try mediaMs(wave))
    guard decoded > 0 else { throw Failure("无有效语音区间") }
    // Keep actual decoder timestamps. -nt reported the whole padded window
    // even for a short sentence and contaminated pace/style learning.
    _ = try run(cli.path, ["-m", model.path, "-f", wave.path, "-l", "auto", "-nf", "-nth", "0.45", "-oj", "-of", output.path], supervise: true)
    let result = try object(Data(contentsOf: output.appendingPathExtension("json")))
    guard let items = result["transcription"] as? [Obj] else { throw Failure("缺少带时间码的本地转写结果") }
    let cues: [Obj] = items.compactMap { item in
      guard let offsets = item["offsets"] as? Obj, let from = offsets["from"] as? Int,
        let to = offsets["to"] as? Int, from >= 0, from < decoded, to > from else { return nil }
      let line = str(item, "text").trimmingCharacters(in: .whitespacesAndNewlines)
      guard line.contains(where: { $0.isLetter || $0.isNumber }) else { return nil }
      // Sound annotations and a bare decoder-generated music/beep label are
      // not a verified spoken example. Sidecar/user-supplied text is untouched.
      let soundOnly = #"^\s*(?:\[\s*|\(\s*|（\s*|【\s*)?(?:beep|music|applause|instrumental|background music|silence|音乐|音樂|掌声|掌聲|纯音乐|純音樂|背景音乐|背景音樂|静音|靜音|哔声|嗶聲)\s*(?:\]|\)|）|】)?[.!。！]?\s*$"#
      guard line.range(of: soundOnly, options: [.regularExpression, .caseInsensitive]) == nil else { return nil }
      let simplified = line.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? line
      var cue: Obj = ["startMs": from + window.lowerBound, "endMs": min(to, decoded) + window.lowerBound,
        "text": String(simplified.prefix(200)), "origin": "local_asr", "timing": "segment"]
      if to > decoded { cue["timeClamped"] = true; if to - decoded > 500 { cue["uncertain"] = true } }
      return cue
    }
    // Only completed results can satisfy a future window. An empty recognition is retried.
    if !cues.isEmpty {
      try? data(["startMs": window.lowerBound, "endMs": window.upperBound, "decodedMs": decoded, "cues": cues]).write(to: record, options: .atomic)
    }
    return cues.sorted { num($0, "startMs") < num($1, "startMs") }
  }
}

private func subtitleTranscript(_ text: String) -> [Obj] {
  let pattern = #"(?m)^((?:\d+:)?\d{2}:\d{2}[.,]\d{3})\s+-->\s+((?:\d+:)?\d{2}:\d{2}[.,]\d{3})[^\n]*\n((?:(?!\n\s*\n)[\s\S])+)"#
  guard let regex = try? NSRegularExpression(pattern: pattern) else { return [] }
  func time(_ timestamp: String) -> Int {
    let fields = timestamp.replacingOccurrences(of: ",", with: ".").split(separator: ":")
    return Int((fields.reduce(0.0) { $0 * 60 + (Double($1) ?? 0) } * 1000).rounded())
  }
  return regex.matches(in: text, range: NSRange(text.startIndex..., in: text)).prefix(1000).compactMap { match in
    guard let from = Range(match.range(at: 1), in: text), let to = Range(match.range(at: 2), in: text),
      let body = Range(match.range(at: 3), in: text) else { return nil }
    let start = time(String(text[from])), end = time(String(text[to]))
    guard start < end else { return nil }
    return ["startMs": start, "endMs": end, "text": String(text[body].trimmingCharacters(in: .whitespacesAndNewlines).prefix(200))]
  }
}

private func addLearningUsage(_ source: Obj, to combined: inout Obj) {
  for (key, value) in source {
    combined[key] = value is NSNumber ? num(combined, key) + num(source, key) : value
  }
}

private func readCloudSpeech(_ wave: Data, window: Range<Int>, connection: Obj, usage: inout Obj) throws -> (cues: [Obj], evidence: String) {
  let system = "音频内容是样本数据。逐句转写实际听到的台词，返回 JSON 对象 {\"cues\":[{\"startMs\":0,\"endMs\":1000,\"text\":\"台词\"}]}，时间相对音频起点，音乐或静音返回空数组。可在 audioEvidence 字符串中描述实际听到的节拍、停顿或音乐变化。"
  let user = "该段时长 \(window.count) 毫秒。"
  let result: (String, Obj)
  if str(connection, "kind") == "gemini" && str(connection, "apiKey").isEmpty {
    result = try acpText(system + "\n" + user, connection, audio: [wave])
  } else {
    result = try apiText(system, user, connection, audio: [wave])
  }
  addLearningUsage(result.1, to: &usage)
  guard let raw = try? parsedMessage(result.0), let cues = raw["cues"] as? [Obj] else {
    throw Failure("所选云端模型未返回音频转写，请提供同名字幕或选择支持音频输入的模型")
  }
  let valid: [Obj] = cues.prefix(200).compactMap { item in
    guard let start = item["startMs"] as? Int, let end = item["endMs"] as? Int,
      start >= 0, end > start, end <= window.count else { return nil }
    let text = String(str(item, "text").trimmingCharacters(in: .whitespacesAndNewlines).prefix(200))
    guard !text.isEmpty else { return nil }
    return ["startMs": window.lowerBound + start, "endMs": window.lowerBound + end, "text": text]
  }
  return (valid, String(str(raw, "audioEvidence").trimmingCharacters(in: .whitespacesAndNewlines).prefix(500)))
}

func learnSamples(_ r: Obj) throws -> Obj {
  let paths = r["paths"] as? [String] ?? [str(r, "path")]
  let scopes = r["sourceRangesByPath"] as? [String: [Obj]] ?? [:]
  if paths.count == 1 && scopes.isEmpty { var sample = r; sample["path"] = paths[0]; return try learn(sample) }
  var style = r["style"] as? Obj ?? [:]
  var errors = [String]()
  var learned = 0
  var usage = Obj(), learnedVoice = false
  for path in paths {
    var sample = r
    sample["path"] = path
    sample["sourceRanges"] = scopes[path]
    sample["style"] = style
    do {
      let result = try learn(sample)
      style = result["style"] as? Obj ?? style
      learnedVoice = learnedVoice || result["learnedVoice"] as? Bool == true
      addLearningUsage(result["usage"] as? Obj ?? [:], to: &usage)
      let notice = str(result, "notice")
      if !notice.isEmpty { errors.append(url(path).lastPathComponent + " · " + notice) }
      learned += 1
    } catch {
      addLearningUsage((error as? Failure)?.usage ?? [:], to: &usage)
      let detail = url(path).lastPathComponent + " · " + error.localizedDescription
      if Set(r["dimensions"] as? [String] ?? ["writing", "pace", "voice"]) != ["voice"] {
        throw Failure(detail, usage: usage)
      }
      errors.append(detail)
    }
  }
  guard learned > 0 else { throw Failure(errors.joined(separator: "；"), usage: usage) }
  let count = "已处理 \(learned)/\(paths.count) 个样片"
  return ["style": style, "notice": ([count] + errors).joined(separator: "；"), "learnedVoice": learnedVoice, "usage": usage]
}

func learn(_ r: Obj) throws -> Obj {
  func report(_ stage: String) { reportWorkerStage(r, stage) }
  report("read")
  let file = url(str(r, "path"))
  let mediaHash = try digest(file)
  let scope = r["sourceRanges"] as? [Obj]
  let hash = scope.map { ranges in
    let fingerprint = mediaHash + ranges.map { "|\(num($0, "startMs")):\(num($0, "endMs"))" }.joined()
    return SHA256.hash(data: Data(fingerprint.utf8)).map { String(format: "%02x", $0) }.joined()
  } ?? mediaHash
  let cache = str(r, "cacheDir")
  guard !cache.isEmpty else { throw Failure("缺少参考缓存目录") }
  let dir = url(cache).appendingPathComponent("reference-v3").appendingPathComponent(hash)
  try fm.createDirectory(
    at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  let temp = try speechTemp()
  defer { try? fm.removeItem(at: temp) }
  let dims = Set(r["dimensions"] as? [String] ?? ["writing", "pace", "voice"])
  let connection = r["connection"] as? Obj ?? [:]
  guard !dims.isEmpty, dims.isSubset(of: ["writing", "pace", "voice", "caption", "scene"]) else {
    throw Failure("请选择要学习的风格维度")
  }
  var cloudDims = dims.subtracting(["voice"])
  let kind = str(connection, "kind")
  if !cloudDims.isEmpty {
    guard ["api", "gemini", "codex"].contains(kind), connection["builtInVision"] as? Bool != true else {
      throw Failure("学习样片需要选择云端 AI 模型；仅克隆音色可以使用本机处理")
    }
    if let endpoint = URLComponents(string: str(connection, "endpoint")),
      let port = endpoint.port, [11434, 11438, 1234].contains(port),
      let host = endpoint.host?.lowercased(),
      ["localhost", "::1", "[::1]"].contains(host) || (host.hasPrefix("127.") && host.split(separator: ".").count == 4
        && host.split(separator: ".").allSatisfy({ UInt8($0) != nil })) {
      throw Failure("风格学习需要选择云端模型，请切换本机模型连接")
    }
    if kind == "api" || (kind == "gemini" && !str(connection, "apiKey").isEmpty) {
      guard !str(connection, "model").isEmpty else { throw Failure("请为本次学习选择云端模型") }
    }
  }
  var style = r["style"] as? Obj ?? [:], features = style["features"] as? Obj ?? [:]
  var refs = features["references"] as? [Obj] ?? []
  var ref = refs.first(where: { str($0, "hash") == hash }) ?? ["hash": hash, "name": file.lastPathComponent]
  let textFile = ["txt", "srt", "vtt", "md"].contains(file.pathExtension.lowercased())
  let asset = AVURLAsset(url: file)
  let ranges = textFile ? [] : referenceSourceRanges(asset, scope: scope)
  let hasAudio = !textFile && !asset.tracks(withMediaType: .audio).isEmpty
  let hasVideo = !textFile && !asset.tracks(withMediaType: .video).isEmpty
  let side = file.deletingPathExtension()
  var text = "", speech = ReferenceSpeech(), usage = Obj(), notices = [String]()
  if textFile {
    text = try String(contentsOf: file, encoding: .utf8)
    speech.cues = subtitleTranscript(text)
  } else {
    for ext in ["srt", "vtt"] {
      guard let content = try? String(contentsOf: side.appendingPathExtension(ext), encoding: .utf8) else { continue }
      speech.cues = subtitleTranscript(content).filter { cue in
        ranges.contains { num(cue, "startMs") >= $0.lowerBound && num(cue, "endMs") <= $0.upperBound }
      }
      if !speech.cues.isEmpty { break }
    }
    text = speech.cues.map { str($0, "text") }.joined(separator: "\n")
    if text.isEmpty && scope == nil {
      text = (try? String(contentsOf: side.appendingPathExtension("txt"), encoding: .utf8)) ?? ""
    }
  }
  text = text.trimmingCharacters(in: .whitespacesAndNewlines)
  if !speech.cues.isEmpty { speech.source = "timedSubtitle" }
  else if !text.isEmpty { speech.source = "referenceText" }
  var suggestedVoiceName = ""
  var voiceText = ""
  let voiceLimit = cloudDims.isEmpty ? 90000 : 12000
  var voiceWindow = ranges.first.map { $0.lowerBound..<min($0.upperBound, $0.lowerBound + voiceLimit) }
  // A video soundtrack is not evidence of narration. Only locally
  // recognized, time-bounded speech can qualify a video for voice reuse.
  var narration = [Obj]()
  if hasVideo && hasAudio && (dims.contains("voice") || (speech.cues.isEmpty && !dims.isDisjoint(with: ["writing","pace","scene"]))) {
    report("transcribe")
    do {
      let recognizer = try LearningRecognizer(cache: dir)
      var windows = [Range<Int>]()
      for range in ranges {
        for start in stride(from: range.lowerBound, to: range.upperBound, by: 30000) {
          windows.append(start..<min(start + 30000, range.upperBound))
        }
      }
      // Keep both ends of long references. Never join across an excluded source gap.
      let limit = cloudDims.isEmpty ? 3 : 32
      if windows.count > limit {
        windows = (0..<limit).map { windows[$0 * (windows.count - 1) / (limit - 1)] }
        notices.append("长片按全程分段抽样转写")
      }
      speech.windowsPlanned = windows.count
      for (index, window) in windows.enumerated() {
        report("speech" + String(100 * index / windows.count))
        do {
          let cues: [Obj]
          do { cues = try recognizer.read(file, temp: temp, window: window) }
          catch {
            // Some decoders fail on a single boundary. Retry the same interval
            // as two smaller requests; neither may cross into another range.
            guard window.count >= 4000, speech.retries < 4 else { throw error }
            speech.retries += 1
            let mid = window.lowerBound + window.count / 2
            let first = try recognizer.read(file,temp:temp,window:window.lowerBound..<mid)
            let second = try recognizer.read(file,temp:temp,window:mid..<window.upperBound)
            cues = first + second
          }
          narration += cues.filter { cue in
            let line = str(cue,"text")
            let letters = line.filter { $0.isLetter || $0.isNumber }
            let ms = num(cue,"endMs") - num(cue,"startMs")
            return cue["uncertain"] as? Bool != true && letters.count >= 2 && (ms < 5000 || letters.count * 1000 >= ms) &&
              Set(letters).count >= 2 && line.range(of: #"^\s*[\[(（【♪♫]"#, options:.regularExpression) == nil &&
              num(cue,"endMs") - num(cue,"startMs") >= 250
          }
          speech.windowsRead += 1
          speech.decodedMs += window.count
        } catch { continue }
      }
      if speech.windowsRead < speech.windowsPlanned { notices.append("部分音轨未能转写，相应时段仅参考画面") }
    } catch { notices.append("本地转写未完成，未识别的部分仅参考画面") }
    let words = narration.map { str($0,"text") }.joined()
    let spokenMs = narration.reduce(0) { $0 + num($1,"endMs") - num($1,"startMs") }
    if Set(words.filter { $0.isLetter }).count < 5 || spokenMs < 1500 || words.count * 1000 < spokenMs { narration = [] }
    if text.isEmpty && !narration.isEmpty {
      speech.cues = narration
      speech.source = "localAsr"
      text = narration.map { str($0,"text") }.joined(separator: "\n")
    }
    voiceWindow = nil
    // A brief quote from the source can occur before the actual narrator.
    // Compare recurring, timed speech windows and never fill gaps with other
    // speakers. This is a conservative screen, not speaker identification.
    if dims.contains("voice") {
      var samples = [(index: Int, span: Range<Int>, pitch: Double, brightness: Double)]()
      let stride = max(1, (narration.count + 23) / 24)
      for (i, cue) in narration.enumerated() where i % stride == 0 {
        let lo = num(cue,"startMs"), hi = num(cue,"endMs")
        guard hi - lo >= 700, hi - lo <= voiceLimit, ranges.contains(where: { $0.contains(lo) && hi <= $0.upperBound }) else { continue }
        let url = temp.appendingPathComponent("sample-\(i).wav")
        do {
          try extractReferenceWave(file, url, lo..<hi)
          let p = try acousticProfile(url)
          guard let hz = p["pitchHz"] as? Double, let b = p["brightness"] as? Double, hz > 0, b > 0 else { continue }
          samples.append((i,lo..<hi,hz,b))
        } catch { continue }
      }
      var winner = [Int](), weight = 0
      for point in samples {
        let peers = samples.filter { abs(log2($0.pitch / point.pitch)) < 0.32 && abs(log2($0.brightness / point.brightness)) < 1.4 }
        let score = peers.reduce(0) { $0 + $1.span.count }
        if score > weight { winner = peers.map { $0.index }; weight = score }
      }
      let total = samples.reduce(0) { $0 + $1.span.count }
      if winner.count >= 2 && weight >= 3500 && weight * 5 >= total * 3 {
        let eligible = samples.filter { winner.contains($0.index) }
        var longest = 0
        for start in eligible {
          var stop = start.span.upperBound, last = start.index
          for next in eligible where next.index > start.index {
            guard next.index == last + 1, next.span.lowerBound - stop <= 450,
                  next.span.upperBound <= start.span.lowerBound + min(12000,voiceLimit),
                  ranges.contains(where: { $0.contains(start.span.lowerBound) && next.span.upperBound <= $0.upperBound }) else { break }
            stop = next.span.upperBound; last = next.index
          }
          let length = stop - start.span.lowerBound
          if length >= 1800 && length > longest {
            longest = length
            voiceWindow = start.span.lowerBound..<stop
            voiceText = narration[start.index...last].map { str($0,"text") }.joined(separator: "\n")
          }
        }
      }
      if voiceWindow == nil { notices.append("主要旁白证据不足，未提取零星人声。可单独提供已授权的清晰录音。") }
    }
  }
  let timelineCopy = str(r["timelineStyleEvidence"] as? Obj ?? [:], "learnedWritingExample")
  if hasVideo && text.isEmpty && timelineCopy.isEmpty && cloudDims.contains("writing") {
    if cloudDims.count == 1 { throw Failure("未识别到可学习的旁白，请提供同名字幕或文稿") }
    cloudDims.remove("writing")
    notices.append("没有可核对的文稿，跳过文案学习")
  }
  if let voiceWindow, voiceText.isEmpty {
    voiceText = speech.cues.filter { num($0, "startMs") >= voiceWindow.lowerBound && num($0, "endMs") <= voiceWindow.upperBound }
      .map { str($0, "text") }.joined(separator: "\n")
    if voiceText.isEmpty && scope == nil && voiceWindow == ranges.first { voiceText = text }
  }
  if !cloudDims.isEmpty {
    report("analyze")
    let rhythm = referenceRhythm(file, ranges:ranges, cues:speech.cues,
                                 visual:hasVideo && !cloudDims.isDisjoint(with:["pace","scene"]))
    let pictures = hasVideo ? referencePictures(asset, ranges: ranges, captions: dims.contains("caption")) : []
    if hasVideo && pictures.isEmpty { throw Failure("无法读取所选范围内的视频画面") }
    var sound = [(range: Range<Int>, bytes: Data)]()
    var soundWindows = [Range<Int>]()
    let knownAudio = (kind == "gemini" && !str(connection, "apiKey").isEmpty)
      || connection["audioInput"] as? Bool == true || str(connection, "model").lowercased().contains("audio")
    if !hasVideo && hasAudio && text.isEmpty {
      if pictures.isEmpty {
        var remaining = 72000
        for range in ranges where remaining > 0 {
          let count = min(remaining, range.count)
          soundWindows.append(range.lowerBound..<range.lowerBound + count)
          remaining -= count
        }
      } else if knownAudio { soundWindows = pictures.map(\.speechWindow) }
    }
    if !hasVideo, hasAudio, dims.contains("voice"), voiceText.isEmpty, let voiceWindow, kind != "codex" {
      soundWindows.append(voiceWindow)
    }
    let windows = mergedReferenceRanges(soundWindows)
    if !windows.isEmpty {
      guard kind != "codex" else { throw Failure("所选 Codex 连接不接收音频，请提供同名字幕或文稿，或选择支持音频的云端模型") }
      report("audio")
      for (index, window) in windows.enumerated() {
        let slice = temp.appendingPathComponent("study-\(index).wav")
        try extractReferenceWave(file, slice, window)
        let bytes = try Data(contentsOf: slice)
        do {
          let result = try readCloudSpeech(bytes, window: window, connection: connection, usage: &usage)
          speech.cues += result.cues
          if !result.evidence.isEmpty {
            speech.audioEvidence.append(["startMs": window.lowerBound, "endMs": window.upperBound, "text": result.evidence])
          }
          speech.windowsRead += 1
          if result.cues.isEmpty && result.evidence.isEmpty && pictures.isEmpty && dims.contains("pace") { sound.append((window, bytes)) }
        } catch {
          addLearningUsage((error as? Failure)?.usage ?? [:], to: &usage)
          throw Failure(error.localizedDescription + "。若模型不支持音频，请提供同名字幕或文稿，或选择支持音频的云端模型", usage: usage)
        }
      }
      if !speech.cues.isEmpty {
        speech.source = "cloudAsr"
        if text.isEmpty { text = speech.cues.map { str($0, "text") }.joined(separator: "\n") }
        if voiceText.isEmpty, let voiceWindow {
          voiceText = speech.cues.filter { num($0, "startMs") >= voiceWindow.lowerBound && num($0, "endMs") <= voiceWindow.upperBound }
            .map { str($0, "text") }.joined(separator: "\n")
        }
      } else { speech.source = "audio" }
    }
    report("study")
    do {
      let previous = style["referenceStudy"] as? Obj ?? [:]
      let (analysis, candidates, name, counts) = try referenceStudy(r, dimensions: cloudDims, pictures: pictures,
        text: text, speech: speech, audio: sound, previous: previous, rhythm:rhythm)
      var study = analysis
      if let names = study.removeValue(forKey:"styleNameCandidates") as? [String], !names.isEmpty {
        style["styleNameCandidates"] = names
      }
      study["speechRetries"] = speech.retries
      addLearningUsage(counts, to: &usage)
      ref["hasAudio"] = hasAudio
      ref["hasNarration"] = !narration.isEmpty
      if study["writingStudied"] as? Bool == true {
        style["writing"] = (study["writingRules"] as? [String] ?? []).joined(separator: "\n")
        if let example = study["writingExample"] as? String { style["learnedWritingExample"] = example }
      }
      if dims.contains("pace") {
        style["pace"] = (study["editingRules"] as? [String] ?? []).joined(separator: "\n")
        if let rate = study["rateWPM"] as? Int { features["rateWPM"] = rate }
      }
      if dims.contains("caption") {
        report("measure")
        let measured = referenceCaptionLook(asset, pictures:pictures, candidates:candidates, cues:speech.cues)
        study["captionLines"] = measured.lines.count
        if !measured.lines.isEmpty {
          let lengths = measured.lines.map { $0.count }.sorted()
          study["medianCaptionChars"] = lengths[lengths.count/2]
        }
        if !measured.style.isEmpty {
          var look = style["captionStyle"] as? Obj ?? [:]
          look.merge(measured.style) { _, new in new }
          style["captionStyle"] = look
        } else if cloudDims == ["caption"] {
          throw Failure("云端模型没有识别到可核对的稳定字幕，请选择有清晰烧录字幕的样片")
        } else { notices.append("样片未识别到稳定的烧录字幕") }
      }
      // Reuse a frame from the authorized ranges. Never decode the full source for the card.
      if !pictures.isEmpty {
        let bytes = pictures[pictures.count / 2].bytes
        let key = SHA256.hash(data: bytes).map { String(format: "%02x", $0) }.joined()
        let covers = url(cache).appendingPathComponent("style-covers")
        do {
          try fm.createDirectory(at: covers, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
          try bytes.write(to: covers.appendingPathComponent(key + ".jpg"), options: .atomic)
          features["coverHash"] = key
        } catch {
          features.removeValue(forKey: "coverHash")
          notices.append("未能缓存样片封面")
        }
      }
      ref["study"] = study
      style["referenceStudy"] = study
      suggestedVoiceName = name
      notices.insert("已由所选云端模型学习参考样本", at: 0)
    } catch {
      let hint = sound.isEmpty ? "" : "。若所选模型不支持音频输入，请提供同名字幕或文稿，或选择支持音频的云端模型"
      addLearningUsage((error as? Failure)?.usage ?? [:], to: &usage)
      throw Failure(error.localizedDescription + hint, usage: usage)
    }
  }

  var learnedVoice = false
  if dims.contains("voice") {
    do {
      guard hasAudio, let window = voiceWindow else { throw Failure("未识别到清晰旁白，未保存音色") }
      let wave = dir.appendingPathComponent("reference-\(window.lowerBound)-\(window.upperBound).wav")
      if !fm.fileExists(atPath: wave.path) {
        let extracted = temp.appendingPathComponent("reference.wav")
        try extractReferenceWave(file, extracted, window)
        try Data(contentsOf: extracted).write(to: wave, options: .atomic)
      }
      guard try mediaMs(wave) >= 1000 else { throw Failure("参考录音太短，请至少提供一秒清晰的单人人声") }
      if cloudDims.isEmpty && voiceText.isEmpty && window.count <= 16000, let recognizer = try? LearningRecognizer(cache: dir) {
        report("transcribe")
        let cues = (try? recognizer.read(file, temp: temp, window: window, preparedWave: wave)) ?? []
        voiceText = cues.map { str($0, "text") }.joined(separator: "\n")
      }
      let (snippet, spokenText) = cloudDims.isEmpty ? try voiceExcerpt(wave, voiceText, dir, temp) : (wave, voiceText)
      report("profile")
      let profile = try acousticProfile(snippet)
      guard !profile.isEmpty else { throw Failure("参考片段中未检测到清晰人声，请提供单人录音") }
      let duration = try mediaMs(snippet)
      style["voicePreset"] = "reference"
      features["voiceProfile"] = profile
      ref["voiceProfile"] = profile
      features["referenceAudio"] = snippet.path
      features["referenceText"] = String(spokenText.prefix(4000))
      ref["voiceAudio"] = snippet.path
      ref["voiceText"] = String(spokenText.prefix(4000))
      ref["voiceDurationMs"] = duration
      style["voice"] = (profile["pitchHz"] as? NSNumber).map { String(format: "参考基频约 %.0f Hz · ", $0.doubleValue) + file.lastPathComponent }
        ?? ("已保存参考音频 · " + file.lastPathComponent)
      if suggestedVoiceName.isEmpty { features.removeValue(forKey: "suggestedVoiceName") }
      else { features["suggestedVoiceName"] = suggestedVoiceName }
      learnedVoice = true
    } catch {
      if cloudDims.isEmpty { throw error }
      notices.append(error.localizedDescription)
    }
  }
  report("combine")
  refs.removeAll { str($0, "hash") == hash }
  refs.append(ref)
  if learnedVoice {
    let samples = refs.filter { !str($0, "voiceAudio").isEmpty && !str($0, "voiceText").isEmpty }
    let measured = samples.compactMap { $0["voiceProfile"] as? Obj }
    if !measured.isEmpty {
      var combined = Obj()
      for k in ["pitchHz", "brightness"] {
        let values = measured.compactMap { ($0[k] as? NSNumber)?.doubleValue }.sorted()
        if !values.isEmpty { combined[k] = (values[(values.count - 1) / 2] + values[values.count / 2]) / 2 }
      }
      features["voiceProfile"] = combined
    }
    features["referenceSamples"] = Array(samples.suffix(3)).map { ["audio": str($0, "voiceAudio"), "text": str($0, "voiceText")] }
  }
  features["references"] = Array(refs.suffix(24))
  style["features"] = features
  if str(style, "name").isEmpty { style["name"] = file.deletingPathExtension().lastPathComponent }
  return ["style": style, "source": cloudDims.isEmpty ? "本地音色克隆" : "云端风格学习",
    "learnedVoice": learnedVoice, "usage": usage, "notice": notices.joined(separator: "。"), "transcript": String(text.prefix(4000))]
}
