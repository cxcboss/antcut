import Foundation

// Estimate pitch from voiced windows only. The high-band ratio is a brightness
// proxy. These two measurements can adapt a system voice without a voice model.
func acousticProfile(_ file: URL) throws -> Obj {
  let pcm = try run(
    "ffmpeg",
    [
      "-nostdin", "-loglevel", "error", "-i", file.path, "-vn", "-t", "90", "-ac", "1", "-ar",
      "8000", "-f", "f32le", "pipe:1",
    ])
  let samples: [Float] = pcm.withUnsafeBytes { Array($0.bindMemory(to: Float.self)) }
  let window = 320
  guard samples.count > window else { return [:] }
  var pitch = [Double]()
  var brightness = [Double]()
  let strideFrames = max(window * 2, samples.count / 220)
  for start in stride(from: 0, to: samples.count - window, by: strideFrames) {
    var energy: Double = 0
    var delta: Double = 0
    for i in start + 1..<start + window {
      let x = Double(samples[i])
      let d = x - Double(samples[i - 1])
      energy += x * x
      delta += d * d
    }
    guard energy / Double(window) > 0.00006 else { continue }
    var correlations = [Double](repeating: 0, count: 116)
    for lag in 18..<correlations.count {
      var dot = 0.0
      var a = 0.0
      var b = 0.0
      for i in 0..<window - lag {
        let x = Double(samples[start + i])
        let y = Double(samples[start + i + lag])
        dot += x * y
        a += x * x
        b += y * y
      }
      correlations[lag] = dot / max(0.0000001, sqrt(a * b))
    }
    let peak = correlations.max() ?? 0
    guard peak > 0.72 else { continue }
    if let lag = (19..<correlations.count - 1).first(where: {
      correlations[$0] >= max(0.72, peak * 0.91) && correlations[$0] >= correlations[$0 - 1]
        && correlations[$0] >= correlations[$0 + 1]
    }) {
      pitch.append(8000 / Double(lag))
      brightness.append(delta / energy)
    }
  }
  guard pitch.count >= 3 else { return [:] }
  pitch.sort()
  brightness.sort()
  return [
    "pitchHz": pitch[pitch.count / 2], "brightness": brightness[brightness.count / 2],
    "voicedWindows": pitch.count,
  ]
}
func referenceFilter(_ measured: Obj, _ target: Obj) -> String? {
  guard let targetPitch = target["pitchHz"] as? NSNumber,
    let base = measured["pitchHz"] as? NSNumber, base.doubleValue > 0
  else { return nil }
  let ratio = min(1.25, max(0.78, targetPitch.doubleValue / base.doubleValue))
  let targetBrightness = (target["brightness"] as? NSNumber)?.doubleValue ?? 0.1
  let brightness = (measured["brightness"] as? NSNumber)?.doubleValue ?? 0.1
  let db = max(-4, min(4, 10 * log10(max(0.001, targetBrightness) / max(0.001, brightness))))
  return String(
    format: "aresample=48000,asetrate=%d,aresample=48000,atempo=%.6f,treble=g=%.2f",
    Int(48000 * ratio), 1 / ratio, db)
}

func voiceExcerpt(_ source: URL, _ transcript: String, _ directory: URL, _ temp: URL) throws -> (
  URL, String
) {
  let duration = try mediaMs(source)
  guard duration > 16000 else { return (source, transcript) }
  let audio = directory.appendingPathComponent("voice-12s.wav")
  let words = directory.appendingPathComponent("voice-12s.txt")
  if fm.fileExists(atPath: audio.path), let text = try? String(contentsOf: words, encoding: .utf8),
    !text.isEmpty
  {
    return (audio, text)
  }
  let model = fm.homeDirectoryForCurrentUser.appendingPathComponent(
    "Library/Application Support/whisper.cpp/models/ggml-tiny.bin")
  let canTranscribe = fm.fileExists(atPath: model.path) && (try? binary("whisper-cli")) != nil
  if !canTranscribe && !transcript.isEmpty && duration <= 30000 { return (source, transcript) }
  let segment = temp.appendingPathComponent("voice-short.wav")
  let result = temp.appendingPathComponent("voice-short")
  _ = try run(
    "ffmpeg",
    [
      "-nostdin", "-loglevel", "error", "-i", source.path, "-t", "12", "-c:a", "pcm_s16le",
      segment.path,
    ])
  var simplified = ""
  if canTranscribe,
    (try? run(
      "whisper-cli",
      ["-m", model.path, "-f", segment.path, "-l", "auto", "-otxt", "-of", result.path, "-nt"]
    )) != nil,
    let decoded = try? String(contentsOf: result.appendingPathExtension("txt"), encoding: .utf8)
      .trimmingCharacters(in: .whitespacesAndNewlines), decoded.filter({ $0.isLetter }).count >= 2
  {
    simplified = decoded.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? decoded
  }
  // A whole-file transcript paired with this 12-second excerpt would make the
  // model read the wrong words. Without aligned text, use its speaker encoder.
  try Data(contentsOf: segment).write(to: audio, options: .atomic)
  try Data(simplified.utf8).write(to: words, options: .atomic)
  return (audio, simplified)
}

func styleRate(_ style: Obj) -> Int {
  let pace = str(style, "pace")
  if let value = extract(pace, #"每秒[约为\s]*([0-9]+(?:\.[0-9]+)?)\s*字"#).flatMap(Double.init) {
    return min(300, max(100, Int(value * 54)))
  }
  if pace.range(of: "慢|舒缓|从容|缓缓|较多停顿", options: .regularExpression) != nil { return 145 }
  if pace.range(of: "快|紧凑|紧促|少停顿", options: .regularExpression) != nil { return 235 }
  let n = num(style["features"] as? Obj ?? [:], "rateWPM")
  return n > 0 ? min(330, max(95, n)) : 185
}
