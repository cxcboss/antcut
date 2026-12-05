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
  let fitRate = slot > 0 ? min(1.16, Double(original) / Double(slot)) : desired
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
    model = environment["ANT_WHISPER_MODEL"].map { url($0) } ?? fm.homeDirectoryForCurrentUser.appendingPathComponent(
      "Library/Application Support/whisper.cpp/models/ggml-tiny.bin")
    guard fm.fileExists(atPath: model.path) else { throw Failure("缺少本地 Whisper 语音模型") }
    cli = try binary(environment["ANT_WHISPER_CLI"] ?? "whisper-cli")
    let signature = try [model, cli].map { file -> String in
      let values = try file.resourceValues(forKeys: [.fileSizeKey, .contentModificationDateKey])
      return "\(file.path)|\(values.fileSize ?? 0)|\(values.contentModificationDate?.timeIntervalSince1970 ?? 0)"
    }.joined(separator: "\n")
    let fingerprint = SHA256.hash(data: Data(signature.utf8)).map { String(format: "%02x", $0) }.joined()
    self.cache = cache.appendingPathComponent("speech-windows-v1").appendingPathComponent(fingerprint)
    try fm.createDirectory(at: self.cache, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  }

  func read(_ file: URL, temp: URL, window: Range<Int>, preparedWave: URL? = nil) throws -> [Obj] {
    let name = "\(window.lowerBound)-\(window.upperBound)"
    let record = cache.appendingPathComponent(name + ".json")
    if let bytes = try? Data(contentsOf: record), let saved = try? object(bytes),
      num(saved, "startMs") == window.lowerBound, num(saved, "endMs") == window.upperBound,
      let cues = saved["cues"] as? [Obj], cues.allSatisfy({ cue in
        let start = num(cue, "startMs"), end = num(cue, "endMs")
        return window.contains(start) && end > start && end <= window.upperBound && !str(cue, "text").isEmpty
      }) {
      return cues
    }
    let output = temp.appendingPathComponent("cues-" + name)
    let wave = preparedWave ?? temp.appendingPathComponent("slice-" + name + ".wav")
    if preparedWave == nil { try extractReferenceWave(file, wave, window) }
    _ = try run(cli.path, ["-m", model.path, "-f", wave.path, "-l", "auto", "-oj", "-of", output.path, "-nt"], supervise: true)
    let result = try object(Data(contentsOf: output.appendingPathExtension("json")))
    guard let items = result["transcription"] as? [Obj] else { throw Failure("缺少带时间码的本地转写结果") }
    let cues: [Obj] = items.compactMap { item in
      guard let offsets = item["offsets"] as? Obj, let from = offsets["from"] as? Int,
        let to = offsets["to"] as? Int, from >= 0, from < window.count, to > from else { return nil }
      let line = str(item, "text").trimmingCharacters(in: .whitespacesAndNewlines)
      guard line.contains(where: { $0.isLetter || $0.isNumber }) else { return nil }
      let simplified = line.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? line
      return ["startMs": from + window.lowerBound, "endMs": min(to, window.count) + window.lowerBound,
        "text": String(simplified.prefix(200))]
    }
    // Only completed results can satisfy a future window. An empty recognition is retried.
    if !cues.isEmpty {
      try? data(["startMs": window.lowerBound, "endMs": window.upperBound, "cues": cues]).write(to: record, options: .atomic)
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

func learnSamples(_ r: Obj) throws -> Obj {
  let paths = r["paths"] as? [String] ?? [str(r, "path")]
  let scopes = r["sourceRangesByPath"] as? [String: [Obj]] ?? [:]
  if paths.count == 1 && scopes.isEmpty { return try learn(r) }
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
      errors.append(url(path).lastPathComponent + " · " + error.localizedDescription)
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
  let online = connection["vision"] as? Bool == true && !str(connection, "model").isEmpty
  var style = r["style"] as? Obj ?? [:]
  var features = style["features"] as? Obj ?? [:]
  let transcript = dir.appendingPathComponent("transcript.txt")
  var usedTranscription = false
  var sourceText = ""
  var speech = ReferenceSpeech(), usage = Obj(), onlineNotice = ""
  let textFile = ["txt", "srt", "vtt", "md"].contains(file.pathExtension.lowercased())
  let asset = AVURLAsset(url: file)
  let ranges = textFile ? [] : referenceSourceRanges(asset, scope: scope)
  let hasAudio = !textFile && !asset.tracks(withMediaType: .audio).isEmpty
  var captionNotice = ""
  var captionLines = [String]()
  var learnedCaptions = false
  let side = file.deletingPathExtension().appendingPathExtension("txt")
  let subtitle = file.deletingPathExtension().appendingPathExtension("srt")
  let webSubtitle = file.deletingPathExtension().appendingPathExtension("vtt")
  if !textFile {
    for path in [subtitle, webSubtitle] {
      guard let text = try? String(contentsOf: path, encoding: .utf8) else { continue }
      let selected = subtitleTranscript(text).filter { cue in
        ranges.contains { num(cue, "startMs") >= $0.lowerBound && num(cue, "endMs") <= $0.upperBound }
      }
      if !selected.isEmpty {
        speech.cues = selected
        speech.source = "timedSubtitle"
        break
      }
    }
  }
  if dims.contains("caption") && scope == nil {
    report("ocr")
    let learned = referenceCaptionLook(asset)
    captionLines = learned.lines
    if learned.style.isEmpty {
      captionNotice = "样片没有识别到稳定的字幕样式"
    } else {
      var look = style["captionStyle"] as? Obj ?? [:]
      for (key, value) in learned.style { look[key] = value }
      style["captionStyle"] = look
      learnedCaptions = true
      var findings = ["位置", "字号"]
      if learned.style["color"] != nil { findings.append("字色") }
      if learned.style["outlineEnabled"] != nil { findings.append("描边") }
      captionNotice = "已学习字幕" + findings.joined(separator: "、")
    }
  }
  if dims == ["caption"] && !online {
    guard learnedCaptions else { throw Failure(captionNotice + "，请选有清晰字幕的样片。") }
    return ["style": style, "notice": captionNotice]
  }
  let pictures = online ? referencePictures(asset, ranges: ranges) : []
  let timedSidecar = speech.cues.map { str($0, "text") }.joined(separator: "\n")
  // The 12 frame windows need at most 72 seconds, leaving up to 50 seconds for pace and voice.
  let primaryLimit = !pictures.isEmpty && timedSidecar.isEmpty ? 50000 : 90000
  let primary = ranges.first.map { $0.lowerBound..<min($0.upperBound, $0.lowerBound + primaryLimit) }
  let waveName = primary.map { "reference-\($0.lowerBound)-\($0.upperBound).wav" } ?? "reference.wav"
  let wav = dir.appendingPathComponent(waveName)
  var hasPrimaryWave = false
  var primaryText = ""
  if !textFile && !hasAudio {
    if !online && !dims.contains("writing") && learnedCaptions {
      return ["style": style, "notice": captionNotice + "。样片没有音轨。"]
    }
    guard online || dims.contains("writing") else { throw Failure("参考素材没有音轨，无法学习语速或音色。") }
    report("ocr")
    sourceText = timedSidecar.isEmpty ? captionLines.joined(separator: "\n") : timedSidecar
    if sourceText.isEmpty && !online && scope == nil {
      let analysis = (try analyze(r))["analysis"] as? Obj ?? [:]
      var seen = Set<String>()
      sourceText = (analysis["segments"] as? [Obj] ?? []).flatMap { $0["ocr"] as? [String] ?? [] }
        .filter { seen.insert($0).inserted }.joined(separator: "\n")
    }
    guard online || !sourceText.isEmpty else { throw Failure("参考没有音轨，抽帧也没有识别到可供学习的文字。") }
  } else if textFile {
    guard online || dims.contains("writing") else { throw Failure("学习语速或音色需要带有人声的录音或视频。") }
    report("text")
    sourceText = try String(contentsOf: file, encoding: .utf8)
    speech.cues = subtitleTranscript(sourceText)
    if !speech.cues.isEmpty { speech.source = "timedSubtitle" }
  } else {
    if scope == nil, let exact = try? String(contentsOf: side, encoding: .utf8),
      !exact.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
      sourceText = exact
    } else if !timedSidecar.isEmpty {
      sourceText = timedSidecar
    } else if !online, let saved = try? String(contentsOf: transcript, encoding: .utf8) {
      sourceText = saved
      usedTranscription = true
    }
    let recognizer = try? LearningRecognizer(cache: dir)
    let needsPrimaryText = pictures.isEmpty && (sourceText.isEmpty || (online && speech.cues.isEmpty))
    if let window = primary, needsPrimaryText || dims.contains("pace") || dims.contains("voice") {
      report("audio")
      do {
        if !fm.fileExists(atPath: wav.path) {
          let extracted = temp.appendingPathComponent("reference.wav")
          try extractReferenceWave(file, extracted, window)
          try Data(contentsOf: extracted).write(to: wav, options: .atomic)
        }
        hasPrimaryWave = true
        report("text")
        if !timedSidecar.isEmpty {
          primaryText = speech.cues.filter { num($0, "startMs") >= window.lowerBound && num($0, "endMs") <= window.upperBound }
            .map { str($0, "text") }.joined(separator: "\n")
        } else if needsPrimaryText || sourceText.isEmpty || (online && dims.contains("pace")) {
          report("transcribe")
          let primary = (try? recognizer?.read(file, temp: temp, window: window, preparedWave: wav)) ?? []
          primaryText = primary.map { str($0, "text") }.joined(separator: "\n")
          if pictures.isEmpty && speech.cues.isEmpty && !primary.isEmpty {
            speech.cues = primary
            speech.source = "localAsr"
          }
        } else {
          primaryText = sourceText
        }
      } catch {
        guard online else { throw error }
        onlineNotice = "未能读取参考音轨。"
      }
    } else {
      report("text")
    }
    if online && speech.cues.isEmpty && !pictures.isEmpty {
      let windows = mergedReferenceRanges(pictures.map(\.speechWindow))
      speech.windowsPlanned = windows.count
      if let recognizer {
        report("transcribe")
        for window in windows {
          if let extracted = try? recognizer.read(file, temp: temp, window: window) {
            speech.cues += extracted
            speech.windowsRead += 1
          }
        }
        if !speech.cues.isEmpty { speech.source = "localAsr" }
      }
    }
    if sourceText.isEmpty {
      sourceText = pictures.isEmpty || speech.cues.isEmpty ? primaryText : speech.cues.map { str($0, "text") }.joined(separator: "\n")
      usedTranscription = !sourceText.isEmpty
      if !online && usedTranscription { try Data(sourceText.utf8).write(to: transcript, options: .atomic) }
    }
  }
  if sourceText.isEmpty && dims.contains("writing") {
    sourceText = captionLines.joined(separator: "\n")
  }
  report("analyze")
  if usedTranscription {
    sourceText =
      sourceText.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? sourceText
  }
  let clean = sourceText.replacingOccurrences(
    of: #"(?m)^\s*(?:WEBVTT|\d+|\d\d:\d\d:[^\n]*-->[^\n]*)\s*$"#, with: "",
    options: .regularExpression
  ).trimmingCharacters(in: .whitespacesAndNewlines)
  var refs = features["references"] as? [Obj] ?? []
  var ref =
    refs.first(where: { str($0, "hash") == hash }) ?? [
      "hash": hash, "name": file.lastPathComponent,
    ]
  let sentences = clean.components(separatedBy: CharacterSet(charactersIn: "。！？.!?\n")).filter {
    !$0.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
  }
  if dims.contains("writing"), !clean.isEmpty {
    ref["characters"] = clean.filter { !$0.isWhitespace }.count
    ref["sentences"] = max(1, sentences.count)
    ref["example"] = String(clean.prefix(160))
    ref["questionCount"] = clean.filter { "？?".contains($0) }.count
    ref["exclamationCount"] = clean.filter { "！!".contains($0) }.count
    ref["addressCount"] = clean.components(separatedBy: "你").count - 1
  }
  if dims.contains("pace"), hasPrimaryWave, !primaryText.isEmpty {
    ref["durationMs"] = try mediaMs(wav)
    ref["spokenCharacters"] = primaryText.filter { $0.isLetter || $0.isNumber }.count
  }
  var learnedVoice = false
  if dims.contains("voice"), hasAudio {
    do {
      guard hasPrimaryWave, try mediaMs(wav) >= 1000 else { throw Failure("参考录音太短，请至少提供一秒清晰的单人人声。") }
      let (snippet, spokenText) = try voiceExcerpt(wav, primaryText, dir, temp)
      report("profile")
      let profile = try acousticProfile(snippet)
      guard !profile.isEmpty else {
        throw Failure("参考片段中未检测到清晰人声，请添加单人说话的录音，或先裁掉静音和背景音乐。")
      }
      let sampleDuration = try mediaMs(snippet)
      style["voicePreset"] = "reference"
      features["voiceProfile"] = profile
      ref["voiceProfile"] = profile
      features["referenceAudio"] = snippet.path
      features["referenceText"] = String(spokenText.prefix(4000))
      ref["voiceAudio"] = snippet.path
      ref["voiceText"] = String(spokenText.prefix(4000))
      ref["voiceDurationMs"] = sampleDuration
      style["voice"] =
        (profile["pitchHz"] as? NSNumber).map { String(format: "参考基频约 %.0f Hz · ", $0.doubleValue) }
        .map { $0 + file.lastPathComponent } ?? ("已保存参考音频 · " + file.lastPathComponent)
      learnedVoice = true
    } catch {
      guard online || learnedCaptions || (dims.contains("writing") && !clean.isEmpty) else { throw error }
      captionNotice = [captionNotice, "缺少可学习的清晰单人配音"].filter { !$0.isEmpty }.joined(separator: "。")
    }
  }
  var studied = false
  if learnedVoice { features.removeValue(forKey: "suggestedVoiceName") }
  if online {
    report("study")
    do {
      let (profile, voiceName, counts) = try referenceStudy(r, pictures: pictures, text: clean, speech: speech,
                                                          previous: style["referenceStudy"] as? Obj ?? [:])
      addLearningUsage(counts, to: &usage)
      ref["study"] = profile
      style["referenceStudy"] = profile
      if learnedVoice && !voiceName.isEmpty { features["suggestedVoiceName"] = voiceName }
      studied = true
      if let count = profile["sampledFrames"] as? Int, count > 0 {
        let matched = num(profile, "matchedFrames")
        if matched > 0 {
          let source = speech.source == "timedSubtitle" ? "样片字幕" : "本地语音转写"
          onlineNotice += "抽取 \(count) 帧，其中 \(matched) 帧附近有\(source)。"
        } else {
          onlineNotice += "抽取 \(count) 帧，画面附近未取得带时间码的台词。"
        }
      } else {
        onlineNotice += "已分析参考文案。"
      }
      if speech.windowsRead < speech.windowsPlanned {
        onlineNotice += "本地语音转写完成 \(speech.windowsRead)/\(speech.windowsPlanned) 段。"
      }
    } catch {
      addLearningUsage((error as? Failure)?.usage ?? [:], to: &usage)
      if r["requireOnlineStudy"] as? Bool == true { throw Failure(error.localizedDescription, usage: usage) }
      onlineNotice += "在线风格分析未完成 · " + error.localizedDescription
    }
  } else if dims.contains("scene") {
    onlineNotice = "本次为本地学习，画面与台词的深度分析需要支持图片的在线模型。"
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
        if !values.isEmpty {
          combined[k] = (values[(values.count - 1) / 2] + values[values.count / 2]) / 2
        }
      }
      features["voiceProfile"] = combined
    }
    features["referenceSamples"] = Array(samples.suffix(3)).map {
      ["audio": str($0, "voiceAudio"), "text": str($0, "voiceText")]
    }
  }
  if dims.contains("writing"), !clean.isEmpty {
    let chars = refs.reduce(0) { $0 + num($1, "characters") }
    let count = refs.reduce(0) { $0 + num($1, "sentences") }
    features["questionStyle"] =
      refs.reduce(0) { $0 + num($1, "questionCount") } * 3 >= max(1, count)
    features["addressStyle"] = refs.reduce(0) { $0 + num($1, "addressCount") } * 2 >= max(1, count)
    features["exclamationStyle"] =
      refs.reduce(0) { $0 + num($1, "exclamationCount") } * 2 >= max(1, count)
    style["learnedWritingExample"] = Array(refs.suffix(8)).map { str($0, "example") }
      .filter { !$0.isEmpty }.joined(separator: "\n")
    let measured = (chars / max(1, count) < 16 ? "短句" : "长句") + "，参考片平均每句约 "
      + String(chars / max(1, count)) + " 字。"
    let previous = str(style, "writing")
    let measuredFormat = #"^(短句|长句)，参考片平均每句约 [0-9]+ 字。$"#
    if previous.isEmpty || previous.range(of: measuredFormat, options: .regularExpression) != nil {
      style["writing"] = measured
    }
  }
  if dims.contains("pace"), num(ref, "durationMs") > 0 {
    let chars = refs.reduce(0) { $0 + num($1, "spokenCharacters") }
    let ms = refs.reduce(0) { $0 + num($1, "durationMs") }
    let rate = Double(chars) * 1000 / Double(max(1, ms))
    features["rateWPM"] = min(300, max(100, Int(rate * 54)))
    style["pace"] = String(format: "每秒约 %.1f 字（含停顿）", rate)
  }
  guard studied || !clean.isEmpty || learnedVoice || learnedCaptions else {
    throw Failure("未取得参考文案。可提供同名 TXT 或安装 whisper.cpp 及本地模型。")
  }
  features["references"] = Array(refs.suffix(24))
  style["features"] = features
  if str(style, "name").isEmpty { style["name"] = file.deletingPathExtension().lastPathComponent }
  return [
    "style": style, "transcribed": usedTranscription, "transcript": String(clean.prefix(4000)),
    "source": studied ? "在线风格分析" : "本地参考分析", "notice": [captionNotice, onlineNotice].filter { !$0.isEmpty }.joined(separator: "。"),
    "learnedVoice": learnedVoice, "usage": usage,
  ]
}
