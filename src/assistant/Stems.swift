import AVFoundation
import Darwin
import Foundation

// Fixed upstream CPU releases. The source media never leaves this process and its local tools.
private let runtimeVersion = "v2.0.3"
private let separator = "sherpa-onnx-offline-source-separation"
private let weight = "UVR-MDX-NET-Voc_FT.onnx"
private let weightSHA = "e411182ce2c53541fefdcc99a8f46f2fe03978eb22038b9497c1d9d95a00fad4"
#if arch(arm64)
private let machine = "arm64"
private let archiveSize = 20_241_643
private let archiveSHA = "611aee84500fbc8a1295c05c15afeefa74380602ddc1a212e8a703cfe76981fd"
private let executableSHA = "bb1197f275d10226f127de229a7c376abf6e30d4c92b5dab0aa4c0e5794a4044"
private let librarySHA = "3567d114f7299d559993e536d605a6f46d7bc9d2542004accc80ee9bf5457f0b"
#else
private let machine = "x64"
private let archiveSize = 22_792_603
private let archiveSHA = "d44a9a15dfd318e4db403676056fd89a4984b363dd466a74f130928eb62a325d"
private let executableSHA = "9ead4b5fe83709adccf8f5d4e67e7ff7e41d3cbfcad06125d31b349490b50c5e"
private let librarySHA = "2bf27180c09e6fd3f407c9ab25205ebf1ff95f2d53bfa35e35409b5849e0ac70"
#endif

private func downloadStemFile(_ address: String, to file: URL, size: Int, sha: String, stage: String, request: Obj) throws {
  func downloadedBytes() -> Int {
    ((try? fm.attributesOfItem(atPath: file.path)[.size]) as? NSNumber)?.intValue ?? 0
  }
  let queue = DispatchQueue(label: "stem-download")
  let timer = DispatchSource.makeTimerSource(queue: queue)
  var lastPercent = -1
  timer.setEventHandler {
    let bytes = downloadedBytes()
    let percent = min(99, bytes * 100 / size)
    if percent != lastPercent {
      reportWorkerStage(request, stage + "/" + String(percent))
      lastPercent = percent
    }
  }
  timer.schedule(deadline: .now(), repeating: .milliseconds(350))
  timer.resume()
  defer { timer.cancel(); queue.sync {} }
  _ = try run("/usr/bin/curl", ["--fail", "--location", "--silent", "--show-error", "--retry", "2",
                                "--connect-timeout", "20", "--speed-limit", "1024", "--speed-time", "100",
                                "--proto", "=https", "--proto-redir", "=https", "-o", file.path, address])
  guard downloadedBytes() == size, try digest(file) == sha
  else { throw Failure("人声分离组件下载校验失败，请重试。") }
}

private func installStems(_ r: Obj, cache: URL, scratch: URL) throws -> (URL, URL) {
  try fm.createDirectory(at: cache, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  let lock = open(cache.appendingPathComponent("install.lock").path, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR)
  guard lock >= 0 else { throw Failure("无法创建人声分离运行库安装锁") }
  defer { close(lock) }
  guard flock(lock, LOCK_EX) == 0 else { throw Failure("无法准备人声分离模型") }
  let exe = cache.appendingPathComponent("bin/" + separator)
  let lib = cache.appendingPathComponent("lib/libonnxruntime.dylib")
  let model = cache.appendingPathComponent(weight)
  let root = "https://github.com/k2-fsa/sherpa-onnx/releases/download/"
  func install(_ from: URL, _ to: URL) throws {
    try fm.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true)
    // scratch and cache can reside on different volumes. Rename only inside the managed cache.
    let incoming = cache.appendingPathComponent(UUID().uuidString)
    defer { try? fm.removeItem(at: incoming) }
    try fm.copyItem(at: from, to: incoming)
    guard rename(incoming.path, to.path) == 0 else { throw Failure("无法写入人声分离运行库") }
  }
  if !fm.isExecutableFile(atPath: exe.path) || (try? digest(exe)) != executableSHA || (try? digest(lib)) != librarySHA {
    let name = "sherpa-onnx-" + runtimeVersion + "-osx-" + machine + "-shared-no-tts"
    let archive = scratch.appendingPathComponent("runtime.tar.bz2")
    try downloadStemFile(root + runtimeVersion + "/" + name + ".tar.bz2", to: archive, size: archiveSize,
                         sha: archiveSHA, stage: "runtime", request: r)
    _ = try run("/usr/bin/tar", ["-xjf", archive.path, "-C", scratch.path, name + "/bin/" + separator,
                                 name + "/lib/libonnxruntime.dylib"])
    let built = scratch.appendingPathComponent(name)
    try install(built.appendingPathComponent("lib/libonnxruntime.dylib"), lib)
    try install(built.appendingPathComponent("bin/" + separator), exe)
  }
  if (try? digest(model)) != weightSHA {
    let downloaded = scratch.appendingPathComponent(weight)
    try downloadStemFile(root + "source-separation-models/" + weight, to: downloaded, size: 66_762_795,
                         sha: weightSHA, stage: "model", request: r)
    try install(downloaded, model)
  }
  try Data(runtimeVersion.utf8).write(to: cache.appendingPathComponent("ready"), options: .atomic)
  return (exe, model)
}

private let rate: Int64 = 44100
private let pcm: [String: Any] = [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: Double(rate),
                                 AVNumberOfChannelsKey: 2, AVLinearPCMBitDepthKey: 16,
                                 AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false,
                                 AVLinearPCMIsNonInterleaved: false]

private func readPCM(_ source: AVAudioFile, from: Int64, count: Int64) throws -> AVAudioPCMBuffer {
  guard count > 0, from >= 0, from + count <= source.length,
        let buffer = AVAudioPCMBuffer(pcmFormat: source.processingFormat, frameCapacity: AVAudioFrameCount(count))
  else { throw Failure("分离音轨的采样长度不一致") }
  source.framePosition = from
  try source.read(into: buffer, frameCount: AVAudioFrameCount(count))
  guard buffer.frameLength == count else { throw Failure("无法完整读取分离音频") }
  return buffer
}

func separateStemAudio(_ r: Obj) throws -> Obj {
  let input = str(r, "path"), directory = str(r, "outputDir"), cache = str(r, "runtimeDir")
  let durationMs = num(r, "durationMs")
  guard !input.isEmpty, !directory.isEmpty, !cache.isEmpty, durationMs > 0 else {
    throw Failure("缺少原片、有效时长或分离输出位置")
  }
  let folder = url(directory)
  let scratch = folder.appendingPathComponent("work")
  try fm.createDirectory(at: scratch, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  defer { try? fm.removeItem(at: scratch) }
  let (exe, model) = try installStems(r, cache: url(cache), scratch: scratch)
  let inference = open(url(cache).appendingPathComponent("inference.lock").path, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR)
  guard inference >= 0 else { throw Failure("无法启动本地分离引擎") }
  defer { close(inference) }
  // Multiple drafts can queue work without loading multiple ONNX sessions into a small Mac.
  if flock(inference, LOCK_EX | LOCK_NB) != 0 {
    reportWorkerStage(r, "waiting")
    guard flock(inference, LOCK_EX) == 0 else { throw Failure("无法取得本地分离引擎") }
  }
  reportWorkerStage(r, "decode")
  let inputPCM = scratch.appendingPathComponent("source.caf")
  // A leading empty edit also exists in audio-only M4A files. Container start_time can exclude that silence.
  let asset = AVURLAsset(url: url(input))
  guard let track = asset.tracks(withMediaType: .audio).first else { throw Failure("原片没有音轨") }
  let firstAudio = track.segments.first(where: { !$0.isEmpty })?.timeMapping.target.start ?? track.timeRange.start
  let seconds = firstAudio.seconds
  guard seconds.isFinite else { throw Failure("无法确定原声音轨的起点") }
  let pts = String(format: "asetpts=PTS-STARTPTS+%.9f/TB,aresample=44100:async=1:first_pts=0,apad", max(0, seconds))
  _ = try run("ffmpeg", ["-nostdin", "-v", "error", "-copyts", "-i", input, "-map", "0:a:0",
                        "-vn", "-af", pts, "-ac", "2", "-c:a", "pcm_s16le",
                        "-t", String(format: "%.3f", Double(durationMs) / 1000), inputPCM.path], supervise: true)
  let source = try AVAudioFile(forReading: inputPCM)
  guard source.length > 0 else { throw Failure("未解码到可分离的音轨") }
  let outputFormat: [String: Any] = [AVFormatIDKey: kAudioFormatAppleLossless, AVSampleRateKey: Double(rate),
                                    AVNumberOfChannelsKey: 2, AVEncoderBitDepthHintKey: 16]
  let names = ["vocals", "backing"]
  let keep = r["keep"] as? String ?? "both"
  guard ["both", "vocals", "backing"].contains(keep) else { throw Failure("请选择要保留的声音") }
  let outputs: [AVAudioFile?] = try names.map { name in
    if keep != "both" && keep != name { return nil }
    return try AVAudioFile(forWriting: folder.appendingPathComponent(name + ".m4a"), settings: outputFormat)
  }
  let bins = min(200, max(12, Int(source.length * 16 / rate)))
  var peaks = names.map { _ in [Float](repeating: 0, count: bins) }
  let fast = str(r, "speechMode") == "fast"
  // Each call batches more STFT windows in fast mode, with fewer process startups.
  let window = rate * (fast ? 27 : 9), context = rate
  let threads = fast ? min(6, max(3, ProcessInfo.processInfo.activeProcessorCount - 2)) : 3
  // Each inference includes neighboring audio. Keep the central samples so adjacent chunks join at the original frame.
  var tails = [AVAudioPCMBuffer?](repeating: nil, count: names.count)
  var offset: Int64 = 0
  while offset < source.length {
    let first = max(0, offset - context)
    let end = min(source.length, offset + window)
    let last = min(source.length, end + context)
    reportWorkerStage(r, "split/" + String(offset * 100 / source.length))
    try autoreleasepool {
      let chunk = scratch.appendingPathComponent("chunk.wav")
      try AVAudioFile(forWriting: chunk, settings: pcm).write(from: readPCM(source, from: first, count: last - first))
      let files = names.map { scratch.appendingPathComponent($0 + ".wav") }
      _ = try run(exe.path, ["--uvr-model=" + model.path, "--num-threads=\(threads)", "--input-wav=" + chunk.path,
                             "--output-vocals-wav=" + files[0].path, "--output-accompaniment-wav=" + files[1].path],
                  supervise: true)
      for i in outputs.indices {
        guard let target = outputs[i] else { continue }
        let stem = try AVAudioFile(forReading: files[i])
        guard stem.processingFormat.sampleRate == Double(rate), stem.processingFormat.channelCount == 2 else {
          throw Failure("人声分离模型返回了异常的音频格式")
        }
        let decoded = try readPCM(stem, from: offset - first, count: end - offset)
        if let previous = tails[i], let old = previous.floatChannelData, let next = decoded.floatChannelData {
          // Both estimates cover exactly the same original frames. Blend across the join to avoid per-stem clicks.
          let overlap = Int(min(decoded.frameLength, previous.frameLength))
          for frame in 0..<overlap {
            let mix = Float(frame + 1) / Float(overlap)
            for channel in 0..<2 { next[channel][frame] = mix * next[channel][frame] + (1 - mix) * old[channel][frame] }
          }
        }
        try target.write(from: decoded)
        if end < source.length {
          tails[i] = try readPCM(stem, from: end - first, count: min(rate / 8, source.length - end))
        }
        if let samples = decoded.floatChannelData {
          for frame in stride(from: 0, to: Int(decoded.frameLength), by: 16) {
            let bin = Int((offset + Int64(frame)) * Int64(bins) / source.length)
            peaks[i][bin] = max(peaks[i][bin], abs(samples[0][frame]), abs(samples[1][frame]))
          }
        }
      }
    }
    offset = end
  }
  reportWorkerStage(r, "split/100")
  return ["frames": source.length, "sampleRate": rate, "model": "UVR-MDX-NET-Voc_FT",
          "vocalsWaveform": peaks[0], "backingWaveform": peaks[1]]
}
