import CryptoKit
import Darwin
import Foundation

let voiceResources: URL = {
  let bin = (Bundle.main.executableURL ?? url(CommandLine.arguments[0])).standardizedFileURL
    .deletingLastPathComponent()
  if bin.lastPathComponent == "Helpers" {
    return bin.deletingLastPathComponent().appendingPathComponent("Resources/Voices")
  }
  return bin.appendingPathComponent("Voices")
}()

struct CatalogVoice: Decodable {
  let id, name, backend: String
  let profileId, archive, archiveSha256, audioSha256, referenceText: String?
  let excerptMs: Int?
}

enum SpeechVoice {
  case system(String)
  case fish
  case localReference
  case preset(CatalogVoice)
  case edge(CatalogVoice)

  var id: String {
    switch self {
    case .system: return "system"
    case .localReference, .fish: return "reference"
    case .preset(let preset), .edge(let preset): return preset.id
    }
  }
  var source: String {
    switch self {
    case .system: return "macOS 系统语音"
    case .fish: return "Fish Audio 参考音色"
    case .localReference: return "本地 Qwen3-TTS 参考音色"
    case .preset(let preset): return "本地 Qwen3-TTS · " + preset.name
    case .edge(let preset): return (preset.backend == "azure" ? "Azure Speech · " : "微软神经语音 · ") + preset.name
    }
  }
}

func speechVoice(_ style: Obj, _ connection: Obj) throws -> SpeechVoice {
  // Studio supplies a Fish endpoint only when the user selected that voice service.
  if str(connection, "kind") == "fish" || str(connection, "ttsProvider") == "fish" { return .fish }
  var id = str(style, "voicePreset")
  let systemVoice = str(style, "systemVoice")
  let features = style["features"] as? Obj ?? [:]
  if id.isEmpty {
    if !str(features, "referenceAudio").isEmpty {
      id = "reference"
    } else if !systemVoice.isEmpty {
      id = "system"
    }
  }
  if id == "system" { return .system(systemVoice.isEmpty ? "Tingting" : systemVoice) }
  if id == "reference" { return .localReference }
  let catalog = voiceResources.appendingPathComponent("catalog.json")
  guard let bytes = try? Data(contentsOf: catalog),
    let voices = try? JSONDecoder().decode([CatalogVoice].self, from: bytes),
    let normal = voices.first(where: { $0.backend == "antbot" })
  else { throw Failure("找不到内置音色清单，请重新安装剪辑蚁。") }
  guard let entry = id.isEmpty ? normal : voices.first(where: { $0.id == id })
  else { throw Failure("找不到所选音色，请在剪辑风格中重新选择。") }
  switch entry.backend {
  case "antbot": return .preset(entry)
  case "edge", "azure": return .edge(entry)
  default: throw Failure("该音色缺少合成后端")
  }
}

func localSpeechModel(_ style: Obj, _ connection: Obj) throws -> URL {
  let configured = [str(style, "cloneModel"), str(connection, "cloneModel")].first { !$0.isEmpty }
  let model = configured.map(url) ?? managedModel
  if model.standardizedFileURL == managedModel.standardizedFileURL,
    voiceModelStatus()["installed"] as? Bool != true
  {
    throw Failure("请在剪辑风格中点击安装本地音色模型（约 1.7 GB），完成后即可离线合成。")
  }
  guard let raw = try? Data(contentsOf: model.appendingPathComponent("config.json")),
    let config = try? object(raw), str(config, "model_type") == "qwen3_tts",
    str(config, "tts_model_type") == "base"
  else { throw Failure("所选路径缺少可用的 Qwen3-TTS Base 模型，请重新选择或安装。") }
  return model
}

func presetRecording(_ preset: CatalogVoice, _ temporary: URL) throws -> URL {
  guard let soundHash = preset.audioSha256, let archiveHash = preset.archiveSha256,
    let archiveName = preset.archive, let profileId = preset.profileId,
    let excerpt = preset.excerptMs, excerpt > 0, !(preset.referenceText ?? "").isEmpty
  else { throw Failure("内置音色清单不完整，请重新安装剪辑蚁。") }
  let folder = voiceRuntime.appendingPathComponent("Presets")
  let saved = folder.appendingPathComponent(soundHash + ".wav")
  if (try? digest(saved)) == soundHash { return saved }
  try fm.createDirectory(
    at: folder, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  // Only accept an installed recording when its bytes match this exact published voice.
  let antbot = fm.homeDirectoryForCurrentUser.appendingPathComponent(
    "AntBot/voicebox-data/profiles"
  )
  .appendingPathComponent(profileId)
  let recordings = (try? fm.contentsOfDirectory(at: antbot, includingPropertiesForKeys: nil)) ?? []
  let bytes: Data
  if let local = recordings.first(where: {
    $0.pathExtension.lowercased() == "wav" && (try? digest($0)) == soundHash
  }) {
    bytes = try Data(contentsOf: local)
  } else {
    let archive = temporary.appendingPathComponent("preset.zip")
    let release = "https://github.com/cxcboss/antbot-voice-models/releases/download/v1.0/"
    do {
      _ = try run(
        "/usr/bin/curl",
        [
          "--disable", "--silent", "--show-error", "--fail", "--location", "--retry", "1",
          "--connect-timeout", "12", "--max-time", "75", "--max-filesize", "2000000",
          "--proto", "=https", "--proto-redir", "=https", "--output", archive.path,
          release + archiveName,
        ])
    } catch {
      throw Failure("首次使用「" + preset.name + "」需要从搬运蚁音库下载参考录音，请联网重试。")
    }
    guard try digest(archive) == archiveHash else { throw Failure("下载的音色包未通过校验，请重试。") }
    bytes = try run("/usr/bin/unzip", ["-p", archive.path, "ref.wav"])
  }
  guard SHA256.hash(data: bytes).map({ String(format: "%02x", $0) }).joined() == soundHash
  else { throw Failure("参考录音与搬运蚁发布版本不一致。") }
  try bytes.write(to: saved, options: .atomic)
  return saved
}

func localReference(_ features: Obj) throws -> URL {
  let path = str(features, "referenceAudio")
  guard !path.isEmpty else { throw Failure("请先在剪辑风格中添加含清晰单人人声的参考录音。") }
  let recording = url(path)
  guard fm.isReadableFile(atPath: recording.path) else {
    throw Failure("已学习的参考录音已移动或删除，请重新添加。")
  }
  return recording
}

func synthesizeLocal(
  _ model: URL, _ reference: URL, _ transcript: String, _ excerptMs: Int, _ line: String,
  _ output: URL, fast: Bool
) throws -> Double? {
  let script = voiceResources.appendingPathComponent("synthesize.py")
  guard fm.isReadableFile(atPath: script.path) else { throw Failure("缺少本地语音生成组件，请重新安装剪辑蚁。") }
  let python = try binary("mlx_audio.tts.generate").deletingLastPathComponent()
    .appendingPathComponent("python")
  let report = output.deletingLastPathComponent().appendingPathComponent("model-report.json")
  let request: Obj = [
    "text": line, "model": model.path, "reference": reference.path, "transcript": transcript,
    "excerptMs": excerptMs, "output": output.path, "report": report.path, "fast": fast,
  ]
  // Performance mode uses the model exclusively. Fast mode can share it across
  // two helpers (for example a voice audition and ongoing synthesis).
  try fm.createDirectory(
    at: voiceRuntime, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
  let lock = open(
    voiceRuntime.appendingPathComponent("inference.lock").path, O_CREAT | O_RDWR, 0o600)
  guard lock >= 0 else { throw Failure("无法打开本地语音模型，请检查配音目录的权限。") }
  defer { close(lock) }
  var slot: Int32 = -1
  defer { if slot >= 0 { close(slot) } }
  if fast {
    while slot < 0 {
      for index in 0..<2 {
        let handle = open(voiceRuntime.appendingPathComponent("inference-\(index).lock").path, O_CREAT | O_RDWR, 0o600)
        guard handle >= 0 else { throw Failure("无法打开本地语音并行通道。") }
        if flock(handle, LOCK_EX | LOCK_NB) == 0 {
          slot = handle
          break
        }
        close(handle)
      }
      if slot < 0 { Thread.sleep(forTimeInterval: 0.1) }
    }
  }
  guard flock(lock, fast ? LOCK_SH : LOCK_EX) == 0 else { throw Failure("无法调度本地语音模型，请重试。") }
  _ = try run(
    python.path, ["-I", "-B", script.path], input: data(request),
    environment: [
      "HF_HUB_OFFLINE": "1", "TRANSFORMERS_OFFLINE": "1", "HF_HUB_DISABLE_TELEMETRY": "1",
    ])
  guard fm.isReadableFile(atPath: output.path) else { throw Failure("本地模型没有生成音频，请检查参考录音。") }
  return try object(Data(contentsOf: report))["modelPeakMemoryGB"] as? Double
}
