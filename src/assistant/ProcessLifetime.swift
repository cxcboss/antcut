import Darwin
import Foundation

// The Qt app can SIGKILL a worker when a job is cancelled. A separate watcher
// outlives that worker just long enough to cancel its active provider or model.
func supervised(_ process: Process, executable: URL, arguments: [String]) {
  process.executableURL = Bundle.main.executableURL
  process.arguments = ["--watch-parent", String(getpid()), executable.path] + arguments
}
func watchParentIfNeeded() {
  let arguments = CommandLine.arguments
  guard arguments.count > 1, arguments[1] == "--watch-parent" else { return }
  guard arguments.count >= 4, let owner = Int32(arguments[2]), getppid() == owner else {
    _exit(120)
  }
  let executable = url(arguments[3])
  let allowed = [
    "codex", "agy", "mlx_audio.tts.generate", "whisper-cli", "uv", "hf", "python", "curl", "tar",
    "sherpa-onnx-offline-source-separation", "ffmpeg",
  ]
  let toolArgs = Array(arguments.dropFirst(4))
  let configuredProvider = toolArgs.starts(with: ["exec", "--ignore-user-config", "--ephemeral"])
    || toolArgs == ["login", "status"]
    || toolArgs.starts(with: ["acp", "--app-data-dir", "ant-editor-acp", "--sandbox"])
  let packagedSpeech = executable.lastPathComponent == "node" && toolArgs.count == 1
    && url(toolArgs[0]).lastPathComponent == "speak.cjs"
    && url(toolArgs[0]).deletingLastPathComponent().lastPathComponent == "EdgeSpeech"
  guard allowed.contains(executable.lastPathComponent) || configuredProvider || packagedSpeech else { _exit(121) }
  let child = Process()
  child.executableURL = executable
  child.arguments = Array(arguments.dropFirst(4))
  child.standardInput = FileHandle.standardInput
  child.standardOutput = FileHandle.standardOutput
  child.standardError = FileHandle.standardError
  do { try child.run() } catch {
    FileHandle.standardError.write(Data(error.localizedDescription.utf8))
    _exit(122)
  }
  let target = child.processIdentifier
  func stopChild() {
    guard child.isRunning else { return }
    // Foundation normally creates a process group for its child. Never
    // signal a group shared with another application.
    let pid = getpgid(target) == target ? -target : target
    kill(pid, SIGTERM)
    DispatchQueue.global().asyncAfter(deadline: .now() + 1.5) {
      if child.isRunning { kill(pid, SIGKILL) }
    }
  }
  let parent = DispatchSource.makeProcessSource(
    identifier: owner, eventMask: .exit, queue: .global())
  parent.setEventHandler { stopChild() }
  parent.resume()
  signal(SIGTERM, SIG_IGN)
  let cancelled = DispatchSource.makeSignalSource(signal: SIGTERM, queue: .global())
  cancelled.setEventHandler { stopChild() }
  cancelled.resume()
  if getppid() != owner { stopChild() }
  child.waitUntilExit()
  parent.cancel()
  cancelled.cancel()
  _exit(child.terminationReason == .exit ? child.terminationStatus : 128 + child.terminationStatus)
}
