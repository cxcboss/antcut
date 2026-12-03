import AVFoundation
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
func learnSamples(_ r: Obj) throws -> Obj {
  guard let paths = r["paths"] as? [String], paths.count > 1 else { return try learn(r) }
  var style = r["style"] as? Obj ?? [:]
  var errors = [String]()
  var learned = 0
  for path in paths {
    var sample = r
    sample["path"] = path
    sample["style"] = style
    do {
      let result = try learn(sample)
      style = result["style"] as? Obj ?? style
      let notice = str(result, "notice")
      if !notice.isEmpty { errors.append(url(path).lastPathComponent + " · " + notice) }
      learned += 1
    } catch {
      errors.append(url(path).lastPathComponent + " · " + error.localizedDescription)
    }
  }
  guard learned > 0 else { throw Failure(errors.joined(separator: "；")) }
  let count = "已处理 \(learned)/\(paths.count) 个样片"
  return ["style": style, "notice": ([count] + errors).joined(separator: "；")]
}

func learn(_ r: Obj) throws -> Obj {
  func report(_ stage: String) { reportWorkerStage(r, stage) }
  report("read")
  let file = url(str(r, "path"))
  let hash = try digest(file)
  let cache = str(r, "cacheDir")
  guard !cache.isEmpty else { throw Failure("缺少参考缓存目录") }
  let dir = url(cache).appendingPathComponent("reference-v3").appendingPathComponent(hash)
  try fm.createDirectory(
    at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  let temp = try speechTemp()
  defer { try? fm.removeItem(at: temp) }
  let dims = Set(r["dimensions"] as? [String] ?? ["writing", "pace", "voice"])
  var style = r["style"] as? Obj ?? [:]
  var features = style["features"] as? Obj ?? [:]
  let wav = dir.appendingPathComponent("reference.wav")
  let transcript = dir.appendingPathComponent("transcript.txt")
  var usedTranscription = false
  var sourceText = ""
  let textFile = ["txt", "srt", "vtt", "md"].contains(file.pathExtension.lowercased())
  let asset = AVURLAsset(url: file)
  let hasAudio = !textFile && !asset.tracks(withMediaType: .audio).isEmpty
  var captionNotice = ""
  var captionLines = [String]()
  var learnedCaptions = false
  if dims.contains("caption") {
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
  if dims == ["caption"] {
    guard learnedCaptions else { throw Failure(captionNotice + "，请选有清晰字幕的样片。") }
    return ["style": style, "notice": captionNotice]
  }
  if !textFile && !hasAudio {
    if !dims.contains("writing") && learnedCaptions {
      return ["style": style, "notice": captionNotice + "。样片没有音轨。"]
    }
    guard dims.contains("writing") else { throw Failure("参考素材没有音轨，无法学习语速或音色。") }
    report("ocr")
    sourceText = captionLines.joined(separator: "\n")
    if sourceText.isEmpty {
      let analysis = (try analyze(r))["analysis"] as? Obj ?? [:]
      var seen = Set<String>()
      sourceText = (analysis["segments"] as? [Obj] ?? []).flatMap { $0["ocr"] as? [String] ?? [] }
        .filter { seen.insert($0).inserted }.joined(separator: "\n")
    }
    guard !sourceText.isEmpty else { throw Failure("参考没有音轨，抽帧也没有识别到可供学习的文字。") }
  } else if textFile {
    guard dims.contains("writing") else { throw Failure("学习语速或音色需要带有人声的录音或视频。") }
    report("text")
    sourceText = try String(contentsOf: file, encoding: .utf8)
  } else {
    report("audio")
    if !fm.fileExists(atPath: wav.path) {
      let extracted = temp.appendingPathComponent("reference.wav")
      _ = try run(
        "ffmpeg",
        [
          "-nostdin", "-loglevel", "error", "-i", file.path, "-t", "90", "-vn", "-ar", "16000",
          "-ac", "1", "-c:a", "pcm_s16le", extracted.path,
        ])
      try Data(contentsOf: extracted).write(to: wav, options: .atomic)
    }
    let side = file.deletingPathExtension().appendingPathExtension("txt")
    report("text")
    if let exact = try? String(contentsOf: side, encoding: .utf8) {
      sourceText = exact
    } else if let saved = try? String(contentsOf: transcript, encoding: .utf8) {
      sourceText = saved
      usedTranscription = true
    } else {
      let model = fm.homeDirectoryForCurrentUser.appendingPathComponent(
        "Library/Application Support/whisper.cpp/models/ggml-tiny.bin")
      if fm.fileExists(atPath: model.path), (try? binary("whisper-cli")) != nil {
        report("transcribe")
        let path = temp.appendingPathComponent("transcribed")
        _ = try run(
          "whisper-cli",
          ["-m", model.path, "-f", wav.path, "-l", "auto", "-otxt", "-of", path.path, "-nt"])
        sourceText = try String(contentsOf: path.appendingPathExtension("txt"), encoding: .utf8)
        usedTranscription = true
        if !sourceText.isEmpty { try Data(sourceText.utf8).write(to: transcript, options: .atomic) }
      }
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
  if dims.contains("pace"), hasAudio, !clean.isEmpty {
    ref["durationMs"] = try mediaMs(wav)
    ref["spokenCharacters"] = clean.filter { $0.isLetter || $0.isNumber }.count
  }
  var learnedVoice = false
  if dims.contains("voice"), hasAudio {
    do {
      guard try mediaMs(wav) >= 1000 else { throw Failure("参考录音太短，请至少提供一秒清晰的单人人声。") }
      let (snippet, spokenText) = try voiceExcerpt(wav, clean, dir, temp)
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
      guard learnedCaptions || (dims.contains("writing") && !clean.isEmpty) else { throw error }
      captionNotice = [captionNotice, "缺少可学习的清晰单人配音"].filter { !$0.isEmpty }.joined(separator: "。")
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
    if str(style, "writing").isEmpty { style["writing"] = measured }
  }
  if dims.contains("pace"), num(ref, "durationMs") > 0 {
    let chars = refs.reduce(0) { $0 + num($1, "spokenCharacters") }
    let ms = refs.reduce(0) { $0 + num($1, "durationMs") }
    let rate = Double(chars) * 1000 / Double(max(1, ms))
    features["rateWPM"] = min(300, max(100, Int(rate * 54)))
    style["pace"] = String(format: "每秒约 %.1f 字（含停顿）", rate)
  }
  guard !clean.isEmpty || learnedVoice || learnedCaptions else {
    throw Failure("未取得参考文案。可提供同名 TXT 或安装 whisper.cpp 及本地模型。")
  }
  features["references"] = refs
  style["features"] = features
  if str(style, "name").isEmpty { style["name"] = file.deletingPathExtension().lastPathComponent }
  return [
    "style": style, "transcribed": usedTranscription, "transcript": String(clean.prefix(4000)),
    "source": "本地参考分析", "notice": captionNotice,
  ]
}
