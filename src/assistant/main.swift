import AVFoundation
import CoreImage
import CryptoKit
import Foundation
import ImageIO
import Vision

typealias Obj = [String: Any]
let fm = FileManager.default
struct Failure: LocalizedError {
  let message: String
  let usage: Obj
  init(_ message: String, usage: Obj = [:]) {
    self.message = message
    self.usage = usage
  }
  var errorDescription: String? { message }
}
func str(_ o: Obj, _ k: String) -> String { o[k] as? String ?? "" }
func num(_ o: Obj, _ k: String) -> Int { (o[k] as? NSNumber)?.intValue ?? 0 }
func data(_ obj: Any) throws -> Data {
  try JSONSerialization.data(withJSONObject: obj, options: [.sortedKeys])
}
func object(_ d: Data) throws -> Obj {
  guard let v = try JSONSerialization.jsonObject(with: d) as? Obj else {
    throw Failure("需要 JSON 对象")
  }
  return v
}
func url(_ path: String) -> URL { URL(fileURLWithPath: path) }
func whisperModelURL() -> URL {
  if let path = ProcessInfo.processInfo.environment["ANT_WHISPER_MODEL"] { return url(path) }
  if let helpers = Bundle.main.executableURL?.deletingLastPathComponent() {
    let bundled = helpers.deletingLastPathComponent().appendingPathComponent("Resources/models/ggml-tiny.bin")
    if fm.fileExists(atPath: bundled.path) { return bundled }
  }
  return fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/whisper.cpp/models/ggml-tiny.bin")
}
func binary(_ name: String) throws -> URL {
  if name.hasPrefix("/"), fm.isExecutableFile(atPath: name) { return url(name) }
  if name == "ffmpeg", let dir = Bundle.main.executableURL?.deletingLastPathComponent() {
    let packaged = dir.appendingPathComponent("ffmpeg")
    if fm.isExecutableFile(atPath: packaged.path) { return packaged }
  }
  if name == "mlx_audio.tts.generate" || name == "ffmpeg" {
    let cli = managedPythonBin.appendingPathComponent(name)
    if fm.isExecutableFile(atPath: cli.path) { return cli }
  }
  let dirs =
    [Bundle.main.executableURL?.deletingLastPathComponent().path ?? ""]
    + (ProcessInfo.processInfo.environment["PATH"] ?? "").components(separatedBy: ":") + [
      fm.homeDirectoryForCurrentUser.path + "/.local/bin", "/opt/homebrew/bin", "/usr/local/bin",
      "/usr/bin",
    ]
  for dir in dirs where !dir.isEmpty {
    let p = url(dir).appendingPathComponent(name)
    if fm.isExecutableFile(atPath: p.path) { return p }
  }
  throw Failure("缺少运行工具 " + name)
}
func run(
  _ name: String, _ args: [String], input: Data? = nil, dir: URL? = nil,
  environment: [String: String] = [:], supervise: Bool = false,
  failureDetail: ((Data, String, Int32) -> Failure)? = nil
) throws -> Data {
  let tmp = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
  try fm.createDirectory(
    at: tmp, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  defer { try? fm.removeItem(at: tmp) }
  let out = tmp.appendingPathComponent("out")
  let err = tmp.appendingPathComponent("err")
  let src = tmp.appendingPathComponent("input")
  try Data().write(to: out)
  try Data().write(to: err)
  try (input ?? Data()).write(to: src)
  let p = Process()
  let exe = try binary(name)
  if supervise
    || ["codex", "mlx_audio.tts.generate", "whisper-cli", "hf", "uv", "python", "curl", "tar"]
      .contains(exe.lastPathComponent)
  {
    supervised(p, executable: exe, arguments: args)
  } else {
    p.executableURL = exe
    p.arguments = args
  }
  p.currentDirectoryURL = dir
  var env = ProcessInfo.processInfo.environment
  for key in [
    "OPENAI_API_KEY", "CODEX_API_KEY", "GEMINI_API_KEY", "GOOGLE_API_KEY", "DEEPSEEK_API_KEY",
  ] { env.removeValue(forKey: key) }
  if name == "mlx_audio.tts.generate" {
    env["HF_HUB_OFFLINE"] = "1"
    env["TRANSFORMERS_OFFLINE"] = "1"
  }
  if url(name).lastPathComponent == "hf" {
    env["HF_HUB_DISABLE_IMPLICIT_TOKEN"] = "1"
    env["HF_HUB_DISABLE_XET"] = "1"
    env["HF_HUB_DISABLE_TELEMETRY"] = "1"
    env.removeValue(forKey: "HF_TOKEN")
  }
  for (k, v) in environment { env[k] = v }
  p.environment = env
  p.standardOutput = try FileHandle(forWritingTo: out)
  p.standardError = try FileHandle(forWritingTo: err)
  p.standardInput = try FileHandle(forReadingFrom: src)
  try p.run()
  p.waitUntilExit()
  guard p.terminationStatus == 0 else {
    let msg = String(decoding: (try Data(contentsOf: err)).suffix(1500), as: UTF8.self)
    if let failureDetail {
      throw failureDetail(try Data(contentsOf: out), msg, p.terminationStatus)
    }
    throw Failure(name + " 执行失败 " + msg)
  }
  return try Data(contentsOf: out)
}
func digest(_ file: URL) throws -> String {
  let handle = try FileHandle(forReadingFrom: file)
  defer { try? handle.close() }
  var h = SHA256()
  while let d = try handle.read(upToCount: 1024 * 1024), !d.isEmpty { h.update(data: d) }
  return h.finalize().map { String(format: "%02x", $0) }.joined()
}
private let frameColorContext = CIContext(options: [.useSoftwareRenderer: false])
func frameEvidence(_ image: CGImage) throws -> Obj {
  let labels = VNClassifyImageRequest()
  let ocr = VNRecognizeTextRequest()
  ocr.recognitionLevel = .accurate
  ocr.recognitionLanguages = ["zh-Hans", "en-US"]
  let handler = VNImageRequestHandler(cgImage: image)
  try? handler.perform([labels])
  try? handler.perform([ocr])
  let words = (ocr.results ?? []).compactMap { $0.topCandidates(1).first }.filter {
    $0.confidence > 0.55
  }.prefix(5).map { String($0.string.prefix(72)) }
  let tags = (labels.results ?? []).filter { $0.confidence > 0.30 }.prefix(4)
  let chinese = [
    "outdoor": "户外", "sky": "天空", "tree": "树木", "plant": "植物", "water": "水面", "building": "建筑",
    "vehicle": "车辆", "car": "汽车", "mountain": "山", "road": "道路", "animal": "动物", "dog": "狗",
    "cat": "猫", "food": "食物", "flower": "花", "people": "人物", "screen": "屏幕", "illustration": "插画",
    "illustrations": "插画", "screenshot": "屏幕截图", "graphics": "图形", "cartoon": "卡通形象", "grass": "草地",
    "beach": "海滩", "sunset": "日落", "forest": "森林",
  ]
  let items = tags.compactMap { chinese[$0.identifier.lowercased()] }
  let ci = CIImage(cgImage: image)
  let filter = CIFilter(
    name: "CIAreaAverage",
    parameters: [kCIInputImageKey: ci, kCIInputExtentKey: CIVector(cgRect: ci.extent)])!
  var pixel = [UInt8](repeating: 0, count: 4)
  frameColorContext.render(
    filter.outputImage!, toBitmap: &pixel, rowBytes: 4,
    bounds: CGRect(x: 0, y: 0, width: 1, height: 1), format: .RGBA8,
    colorSpace: CGColorSpace(name: CGColorSpace.sRGB))
  let rgb = pixel.prefix(3).map(Int.init)
  let hi = rgb.max()!
  let lo = rgb.min()!
  let tone =
    hi < 64
    ? "暗色"
    : lo > 195
      ? "浅色"
      : hi - lo < 25
        ? "灰色"
        : rgb[0] == hi ? (rgb[1] > rgb[0] * 3 / 4 ? "暖黄色" : "暖红色") : rgb[1] == hi ? "绿色" : "蓝色"
  let description =
    !words.isEmpty
    ? "画面上写着「" + words.prefix(1).joined() + "」。"
    : !items.isEmpty
      ? "画面中可以看到" + items.prefix(2).joined(separator: "和") + "。" : "这一段画面以" + tone + "为主。"
  return [
    "description": description, "ocr": words,
    "labels": tags.map { ["label": $0.identifier, "confidence": Double($0.confidence)] as Obj },
    "tone": tone,
  ]
}
func evidenceTitle(_ segments: [Obj], _ file: URL) -> String {
  for s in segments {
    for word in s["ocr"] as? [String] ?? [] {
      let candidate =
        word.components(separatedBy: CharacterSet(charactersIn: "，。！？!?；;|")).first ?? word
      guard candidate.filter({ $0.isLetter }).count >= 3 else { continue }
      return String(candidate.prefix(22))
    }
  }
  if let s = segments.first {
    let tone = str(s, "tone")
    let subjects = str(s, "description").replacingOccurrences(of: "画面中可以看到", with: "")
      .trimmingCharacters(in: CharacterSet(charactersIn: "。"))
    if str(s, "description").hasPrefix("画面中可以看到") { return String((tone + subjects).prefix(24)) }
    if !tone.isEmpty { return tone + "画面" }
  }
  return file.deletingPathExtension().lastPathComponent
}
func analyze(_ r: Obj) throws -> Obj {
  let file = url(str(r, "path"))
  let originalHash = try digest(file)
  let requestedRanges = r["sourceRanges"] as? [Obj]
  let hash: String
  if let requestedRanges {
    let identity = requestedRanges.map { "\(num($0, "startMs")):\(num($0, "endMs"))" }.joined(separator: ",")
    hash = SHA256.hash(data: Data((originalHash + "|ranges|" + identity).utf8))
      .map { String(format: "%02x", $0) }.joined()
  } else {
    hash = originalHash
  }
  let cache = str(r, "cacheDir")
  guard !cache.isEmpty else { throw Failure("缺少缓存目录") }
  let store = url(cache).appendingPathComponent("vision-v5")
  try fm.createDirectory(at: store, withIntermediateDirectories: true)
  let record = store.appendingPathComponent(hash + ".json")
  if let d = try? Data(contentsOf: record), var a = try? object(d) {
    a["fileName"] = file.lastPathComponent
    return ["analysis": a, "cached": true]
  }
  let asset = AVURLAsset(url: file)
  let sec = CMTimeGetSeconds(asset.duration)
  let ms = sec.isFinite ? max(0, Int(sec * 1000)) : 0
  var segments = [Obj]()
  if asset.tracks(withMediaType: .video).first != nil && ms > 0 {
    let gen = AVAssetImageGenerator(asset: asset)
    gen.appliesPreferredTrackTransform = true
    gen.maximumSize = CGSize(width: 800, height: 800)
    let ranges: [Range<Int>] = (requestedRanges ?? [["startMs": 0, "endMs": ms]]).compactMap {
      let start = max(0, num($0, "startMs"))
      let end = min(ms, num($0, "endMs"))
      return end > start ? start..<end : nil
    }
    let milliseconds = ranges.reduce(0) { $0 + $1.count }
    let interval = max(2000, (milliseconds + 63) / 64)
    let tolerance = requestedRanges == nil ? CMTime(value: 1, timescale: 4) : .zero
    gen.requestedTimeToleranceBefore = tolerance
    gen.requestedTimeToleranceAfter = tolerance
    for range in ranges {
      let n = max(1, (range.count + interval - 1) / interval)
      for i in 0..<n {
        try autoreleasepool {
          let start = range.lowerBound + range.count * i / n
          let end = range.lowerBound + range.count * (i + 1) / n
          let requested = start + (end - start) / 2
          var actual = CMTime.zero
          let image = try gen.copyCGImage(
            at: CMTime(value: Int64(requested), timescale: 1000), actualTime: &actual)
          let actualMs = Int((CMTimeGetSeconds(actual) * 1000).rounded(.down))
          if requestedRanges != nil && !range.contains(actualMs) { return }
          var s = try frameEvidence(image)
          s["startMs"] = start
          s["endMs"] = end
          s["sampleMs"] = actualMs
          segments.append(s)
        }
      }
    }
  } else if let source = CGImageSourceCreateWithURL(file as CFURL, nil),
    let image = CGImageSourceCreateThumbnailAtIndex(
      source, 0,
      [
        kCGImageSourceCreateThumbnailFromImageAlways: true,
        kCGImageSourceThumbnailMaxPixelSize: 800, kCGImageSourceCreateThumbnailWithTransform: true,
      ] as CFDictionary)
  {
    var s = try frameEvidence(image)
    s["startMs"] = 0
    s["endMs"] = 3000
    segments = [s]
  } else if asset.tracks(withMediaType: .audio).isEmpty {
    throw Failure("无法读取视频、图片或音频")
  }
  let title = evidenceTitle(segments, file)
  let a: Obj = [
    "title": title, "fileName": file.lastPathComponent, "sha256": hash, "durationMs": ms,
    "hasAudio": (!asset.tracks(withMediaType: .audio).isEmpty), "segments": segments,
    "source": "Apple Vision · 本地抽帧",
  ]
  try data(a).write(to: record, options: .atomic)
  return ["analysis": a, "cached": false]
}
func reportWorkerStage(_ r: Obj, _ stage: String) {
  let token = str(r, "progressToken")
  guard !token.isEmpty,
    var line = try? data(["event": "workerStage", "token": token, "stage": stage])
  else { return }
  line.append(0x0a)
  FileHandle.standardError.write(line)
}
func worker(_ r: Obj) throws -> Obj {
  switch str(r, "op") {
  case "analyze": return try analyzeWithProvider(r)
  case "plan": return try plan(r)
  case "reviewEditor": return try reviewEditor(r)
  case "manage": return try homeManagementPlan(r)
  case "speak": return try cachedSpeech(r)
  case "learn": return try learnSamples(r)
  case "separateVocals": return try separateStemAudio(r)
  case "models": return try chatModels(r["connection"] as? Obj ?? [:], detectVision: r["detectVision"] as? Bool == true)
  case "test": return try connectionTest(r)
  case "codexRuntime":
    let runtime = try CodexRuntime(r["connection"] as? Obj ?? [:])
    return ["cliPath": runtime.executable.path, "searchPath": runtime.searchPath]
  case "installVoiceModel": return try installVoiceModel()
  case "voiceModelStatus": return voiceModelStatus()
  default: throw Failure("未知助手操作")
  }
}
watchParentIfNeeded()
signal(SIGPIPE, SIG_IGN)
do {
  let r = try object(FileHandle.standardInput.readDataToEndOfFile())
  FileHandle.standardOutput.write(try data(worker(r)))
} catch {
  var result: Obj = ["error": error.localizedDescription]
  if let failure = error as? Failure, !failure.usage.isEmpty { result["usage"] = failure.usage }
  FileHandle.standardOutput.write((try? data(result)) ?? Data())
}
