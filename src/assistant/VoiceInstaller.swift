import Darwin
import Foundation

let voiceRuntime = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
  "Library/Application Support/剪辑蚁/VoiceRuntime")
private let modelRepo = "mlx-community/Qwen3-TTS-12Hz-0.6B-Base-4bit"
private let revision = "0d6bb6fe33f92d47a507e23b9148940e8366ab5b"
let managedModel = voiceRuntime.appendingPathComponent("Qwen3-TTS-0.6B-Base-4bit")
let managedPythonBin = voiceRuntime.appendingPathComponent("managed/bin")
private let weights: [(String, Int, String)] = [
  (
    "model.safetensors", 1_024_490_700,
    "07dcb37b323614af64624af687876edd5c9a8b442da2a7b549d62f9ba2770ec1"
  ),
  (
    "speech_tokenizer/model.safetensors", 682_293_092,
    "836b7b357f5ea43e889936a3709af68dfe3751881acefe4ecf0dbd30ba571258"
  ),
]

private let metadataDigests: [(String, String)] = [
  ("config.json", "ba59b8d2d47746e844f6a96e2232a969d8d89dcc34450fbad94d912bb9ee2e27"),
  ("generation_config.json", "f1b90b4513f3b34c62851049e2492d7b4c5940daf1276f89c82b8ef04127f3aa"),
  ("merges.txt", "599bab54075088774b1733fde865d5bd747cbcc7a547c5bc12610e874e26f5e3"),
  (
    "model.safetensors.index.json",
    "86f65f69204f3fb9dc5ec22ed94da4865594c901b45d2508c60a5931d12787d4"
  ),
  ("preprocessor_config.json", "efdde1022ea9d76928bf7a9cd53139138f5ba2e466e837f08f6105ab1af1c119"),
  (
    "speech_tokenizer/config.json",
    "ee65bb901c876664ab8707c487157aa1a6ee57c65969b28fb5ec9dc211e68167"
  ),
  (
    "speech_tokenizer/configuration.json",
    "6bc26d64eb5024b4d1dab5a52371958b429256d6c9d59787f1f5294a54e0cebd"
  ),
  (
    "speech_tokenizer/preprocessor_config.json",
    "fcb3805e597e786d4067706e602f6688524640f8d3396790e2e09b5942fcbdfb"
  ),
  ("tokenizer_config.json", "dc3c31c3bdaedd5016382bb3cbe07323026775ad51f5a4fb564505992ae4a670"),
  ("vocab.json", "ca10d7e9fb3ed18575dd1e277a2579c16d108e32f27439684afa0e10b1440910"),
]
private func modelMatchesRevision() -> Bool {
  let files = weights.map { ($0.0, $0.2) } + metadataDigests
  return files.allSatisfy { (try? digest(managedModel.appendingPathComponent($0.0))) == $0.1 }
}
private let totalWeightBytes = weights.reduce(0) { $0 + $1.1 }
private let installStamp = voiceRuntime.appendingPathComponent("installed-v2.json")
private let installState = voiceRuntime.appendingPathComponent("install-state.json")

func voiceModelStatus() -> Obj {
  let stamp = (try? object(Data(contentsOf: installStamp))) ?? [:]
  var downloaded = 0
  for (name, _, _) in weights {
    downloaded +=
      (try? managedModel.appendingPathComponent(name).resourceValues(forKeys: [.fileSizeKey])
        .fileSize) ?? 0
  }
  let installed =
    downloaded == totalWeightBytes && str(stamp, "revision") == revision
    && fm.isExecutableFile(
      atPath: managedPythonBin.appendingPathComponent("mlx_audio.tts.generate").path)
    && fm.isExecutableFile(atPath: managedPythonBin.appendingPathComponent("ffmpeg").path)
  if !installed {
    let cache = managedModel.appendingPathComponent(".cache/huggingface/download")
    if let files = fm.enumerator(at: cache, includingPropertiesForKeys: [.fileSizeKey]) {
      for case let file as URL in files where file.pathExtension == "incomplete" {
        downloaded += (try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
      }
    }
  }
  let state = (try? object(Data(contentsOf: installState))) ?? [:]
  return [
    "installed": installed, "modelPath": managedModel.path, "cloneModel": managedModel.path,
    "phase": installed ? "已安装" : (state["phase"] as? String ?? "未安装"),
    "downloadedBytes": min(downloaded, totalWeightBytes), "totalBytes": totalWeightBytes,
    "bytes": totalWeightBytes,
  ]
}
private func installPhase(_ text: String) throws {
  try data(["phase": text]).write(to: installState, options: .atomic)
}
private func resolveUV() throws -> URL {
  if let existing = try? binary("uv") { return existing }
  let target = voiceRuntime.appendingPathComponent("uv")
  if fm.isExecutableFile(atPath: target.path) { return target }
  let tmp = try speechTemp()
  defer { try? fm.removeItem(at: tmp) }
  let archive = tmp.appendingPathComponent("uv.tar.gz")
  _ = try run(
    "/usr/bin/curl",
    [
      "--fail", "--location", "--retry", "2", "--proto", "=https", "--proto-redir", "=https",
      "--output", archive.path,
      "https://github.com/astral-sh/uv/releases/download/0.12.11/uv-aarch64-apple-darwin.tar.gz",
    ])
  guard try digest(archive) == "e01b69ee15e81918d5e8fc9cf39b3db7f59c5576e5e306cd9b7aeb2c7b7321c3"
  else { throw Failure("Python 安装工具的校验值不匹配") }
  _ = try run("/usr/bin/tar", ["-xzf", archive.path, "-C", tmp.path, "uv-aarch64-apple-darwin/uv"])
  try fm.copyItem(at: tmp.appendingPathComponent("uv-aarch64-apple-darwin/uv"), to: target)
  return target
}
func installVoiceModel() throws -> Obj {
  #if !arch(arm64)
    throw Failure("此本地参考音色模型需要 Apple 芯片 Mac。")
  #else
    try fm.createDirectory(
      at: voiceRuntime, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
    let existing = voiceModelStatus()
    if existing["installed"] as? Bool == true, modelMatchesRevision() {
      var result = existing
      result["reply"] = "本地参考音色模型已安装。"
      return result
    }
    let lock = open(
      voiceRuntime.appendingPathComponent("install.lock").path, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR)
    guard lock >= 0 else { throw Failure("无法创建安装锁") }
    defer { close(lock) }
    guard flock(lock, LOCK_EX | LOCK_NB) == 0 else { throw Failure("同一模型正在另一个窗口安装") }
    do {
      try installPhase("准备 Python 环境")
      let uv = try resolveUV()
      let env = managedPythonBin.deletingLastPathComponent()
      let python = managedPythonBin.appendingPathComponent("python")
      if !fm.isExecutableFile(atPath: python.path) {
        _ = try run(
          uv.path, ["venv", "--managed-python", "--no-project", "--python", "3.12", env.path])
      }
      _ = try run(
        uv.path,
        [
          "pip", "install", "--no-config", "--default-index", "https://pypi.org/simple", "--python",
          python.path, "mlx-audio==0.6.9", "soundfile==0.14.0", "imageio-ffmpeg==0.8.2",
        ])
      let packagedFF = String(
        decoding: try run(
          python.path, ["-c", "import imageio_ffmpeg; print(imageio_ffmpeg.get_ffmpeg_exe())"]),
        as: UTF8.self
      ).trimmingCharacters(in: .whitespacesAndNewlines)
      let ff = managedPythonBin.appendingPathComponent("ffmpeg")
      guard packagedFF.hasPrefix(env.path + "/"), fm.isExecutableFile(atPath: packagedFF) else {
        throw Failure("音频运行环境缺少 FFmpeg")
      }
      if !fm.isExecutableFile(atPath: ff.path) {
        try fm.createSymbolicLink(at: ff, withDestinationURL: url(packagedFF))
      }
      if !modelMatchesRevision() {
        try installPhase("下载 Qwen3-TTS 权重")
        let hf = managedPythonBin.appendingPathComponent("hf")
        // huggingface_hub trusts its local metadata for completed files. Restore
        // any present but corrupted pinned artifacts without redownloading valid weights.
        let pins = weights.map { ($0.0, $0.2) } + metadataDigests
        let damaged = pins.filter { name, expected in
          let file = managedModel.appendingPathComponent(name)
          return fm.fileExists(atPath: file.path) && (try? digest(file)) != expected
        }.map { $0.0 }
        let arguments = [
          "download", modelRepo, "--revision", revision, "--local-dir", managedModel.path,
        ]
        func download(_ endpoint: String) throws {
          if !damaged.isEmpty {
            _ = try run(
              hf.path,
              ["download", modelRepo] + damaged
                + ["--force-download", "--revision", revision, "--local-dir", managedModel.path],
              environment: ["HF_ENDPOINT": endpoint])
          }
          _ = try run(hf.path, arguments, environment: ["HF_ENDPOINT": endpoint])
        }
        do {
          try download("https://huggingface.co")
        } catch {
          try installPhase("从镜像续传 Qwen3-TTS 权重")
          try download("https://hf-mirror.com")
        }
        try installPhase("校验模型和语音分词器")
        guard modelMatchesRevision() else { throw Failure("Qwen 模型、分词器或权重未通过固定版本校验。请重试下载。") }
      }
      _ = try run(python.path, ["-c", "import mlx.core, mlx_audio.tts.generate, soundfile"])
      try data(["repo": modelRepo, "revision": revision]).write(to: installStamp, options: .atomic)
      try installPhase("已安装")
      var result = voiceModelStatus()
      result["reply"] = "本地 Qwen3-TTS 参考音色已安装。"
      guard result["installed"] as? Bool == true else { throw Failure("模型安装后检查失败") }
      return result
    } catch {
      try? installPhase("安装失败：" + error.localizedDescription)
      throw error
    }
  #endif
}
