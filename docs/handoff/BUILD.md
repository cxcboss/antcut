# 剪辑蚁构建与验收交接

版本与构建号见 [CMakeLists.txt](../../CMakeLists.txt)。先复现本地编译与离线建稿。编译、手剪和下面的最小测试不需要账户、密钥或在线模型。

## 已实际验证到哪一步

- **Mac（Apple 芯片）**：该快照已独立编译、链接，约 527 秒；编译了 97 个对象，Swift 助手采用 whole-module 优化。39,533,116 字节的本机临时签名私测 ZIP 已解包核对、安装和启动。普通工作台用两支公开视频生成了 3 段、约 7 秒的时间线，正常退出后已对存储的应用数据作停机回读。重新启动到项目列表与进入工作台分别判定，见[实测矩阵](TEST-MATRIX.md)。
- 操作者在 App 内配置通用 Chat Completions 单模型连接，本机选择并记录了 `gpt-6-luna`。有两源返回的画面描述和实际落轨记录；未独立核实服务端实际模型身份和推理档。此次不验证专门的 Luna 最低推理档接线、每条 HTTP 的服务端请求身份、手改后的两轮续剪，也不等于完整发行脚本已通过。
- **Windows x64**：本页给出同一快照的脚本与依赖；历史 Windows 测试包属于另一版。本快照没有 Windows 同包编译、安装、实体机或在线验收结论。

## 1. Mac：先编出工作台

- 必备：Apple 芯片、macOS 15 或更新版本；Xcode SDK、Clang（C++20 / Objective-C++）、`swiftc`、CMake 3.24+、Ninja、Qt 6.9 SDK。建议与版本基线对齐，使用 Qt **6.9.3**。Qt 模块：Core、Gui、Quick、Qml、QuickControls2、Concurrent 和 Network；SQLite 使用系统 SDK。
- `AntCut` 会依赖并打入 `Contents/Helpers/AntAssistant`。Python 3、npm、`macdeployqt` 和固定媒体资源用于完整打包。Rust 三个实验开关默认关闭，常规编译不需要 Rust；若单独验收实验功能，源码锁定 Cargo/Rust 1.92.0。

从仓库根目录运行。先把 `QT_MAC_ROOT` 设为自己的 Qt SDK 根目录，保留 `MAC_BUILD` 供下面的测试使用：

```bash
: "${QT_MAC_ROOT:?请先设置自己的 Qt 6.9.3 SDK 根目录}"
MAC_BUILD="$(mktemp -d "${TMPDIR:-/tmp}/antcut-build.XXXXXX")"
cmake -S . -B "$MAC_BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 "-DCMAKE_PREFIX_PATH=$QT_MAC_ROOT" \
  "-DQt6_DIR=$QT_MAC_ROOT/lib/cmake/Qt6" -DBUILD_TESTING=OFF
cmake --build "$MAC_BUILD" --target AntCut --parallel 4
```

产物是 `$MAC_BUILD/剪辑蚁.app`。这是开发构建，运行依赖本机的 Qt，尚不是含齐可分发插件、FFmpeg 和语音资源的包。

完整本地包入口为 `scripts/build-mac.sh` 的 `--package`。它部署 Qt、复制资源、临时签名，并可能替换**该检出目录**下已有的 `剪辑蚁.app`，只在专用检出使用。`--release-zip` 只是生成本地 ZIP 的模式。默认从 `~/Library/Caches/AntCutSDK/ffmpeg-9.0.3-arm64` 读取已核验的本地组件，可用 `ANTCUT_MAC_MEDIA_RUNTIME` 指定其他非链接目录。编译前和入包时，`src/assistant/package_mac_media.py` 按 Xcode 27.2 或 27.3 的整套校验值检查 `ffmpeg`、`ffprobe`、源码归档/签名及许可证/出处。不要用 PATH 上另一版工具或旧供给脚本替代。完整包另需 Whisper、说话人组件、Node/语音适配器和 HyperFrames 浏览器运行时；依赖未缓存时，脚本会拉取公共依赖。供给缺失或校验失败就留在开发构建，不跳过校验。

## 2. Windows：先编出 x64 Release

- 仓库目标是 Windows 10 1809 或更新的 x64 系统；这个快照仍待实机核对最低系统、驱动与设备。开发需要 Visual Studio 2022 的 x64 C++ 工具/Windows SDK、CMake 3.24+、Qt 6.9.3 MSVC 2022 x64 SDK（另需 Multimedia）、vcpkg 和已准备好的 `sqlite3:x64-windows-static-md`。
- 在 **VS 2022 x64 开发者 PowerShell** 中把 `QT_ROOT_DIR`、`VCPKG_INSTALLATION_ROOT` 设为自己的工具根目录。以下用于已备好依赖的本地环境：

```powershell
$WinBuild = Join-Path ([IO.Path]::GetTempPath()) ("antcut-build-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B $WinBuild -G "Visual Studio 17 2022" -A x64 `
  "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR" `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_INSTALLATION_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -DBUILD_TESTING=OFF
cmake --build $WinBuild --config Release --target AntCut --parallel
```

`Release/AntCut.exe` 与 `Release/AntAssistant.exe` 是开发产物，运行需对应 Qt DLL/插件，不要仅拷主 EXE。完整本地包入口是 `scripts/build-windows.ps1`（可传 `-QtRoot`/`-VcpkgRoot`、`-Test -Package`）。脚本会准备 vcpkg 依赖；测试或打包还需固定 FFmpeg/ffprobe，打包会部署 Qt、VC++ x64 CRT、语音、本机视觉和动效组件。完整打包需 Python、`windeployqt`、VS Redistributable 目录及公共依赖供给，建议用 PowerShell 7 的 x64 开发者环境。便携 ZIP 要整包解压再运行其中的 `AntCut.exe`。包内验收包括 `qwindows.dll`、`qschannelbackend.dll` 和 Qt Multimedia，不依赖验收机上预装的 SDK 补漏。`-RustTimeline`/`-RustTarget` 和 `-CandidateGate` 属于独立候选验收，不是常规编译前置。当前公开交接未附保留盲验答案；`-RustTarget` 额外调用的保留测试不能只靠公开分支完成，不要跳过断言把它算作通过。

## 3. 最小离线小测与普通入口

- 把本平台配置的 `BUILD_TESTING` 改为 `ON`（需 SDK 的 Qt Test 和 QuickTest）。最小集合：`replay_store_test` 用独立临时库复核中断事务回放，`caption_timing_test` 用合成 WAV 复核字幕时间。以 Mac 为例；Windows 使用 `$WinBuild`，构建加 `--config Release`，CTest 加 `-C Release`。

```bash
cmake -S . -B "$MAC_BUILD" -DBUILD_TESTING=ON
cmake --build "$MAC_BUILD" --target replay_store_test caption_timing_test --parallel 4
ctest --test-dir "$MAC_BUILD" --output-on-failure --no-tests=error \
  -R '^(replay_store_test|caption_timing_test)$'
```

- 用**独立空库**启动，从普通工作台新建空稿，导入两条自己合成的 H.264/AAC 小样。两段上轨，手动改一处切点与字幕，验撤销/重做；正常关窗后用**同一测试目录**重开，再导出本地 MP4。核对时间线和字幕确实保存，以及导出可播、时码和声音正确。裸开发构建若缺媒体组件，单独记录，不据此判定完整包。小测不配置连接，不点模型安装、连接测试或手动更新。

```bash
TEST_DATA="$(mktemp -d "${TMPDIR:-/tmp}/antcut-smoke.XXXXXX")"
"$MAC_BUILD/剪辑蚁.app/Contents/MacOS/剪辑蚁" \
  --data-dir "$TEST_DATA" --no-auto-update-check
```

```powershell
$TestData = Join-Path ([IO.Path]::GetTempPath()) ("antcut-smoke-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $TestData | Out-Null
# 在独立测试包解压后的目录：
& .\AntCut.exe --data-dir $TestData --no-auto-update-check
```

`src/main.cpp` 的 `--data-dir` 固定草稿和分析库；默认模式会读写应用数据目录。`--no-auto-update-check` 只关本次自动更新，不是网络沙箱。若提示测试库已占用，先正常退出占用它的测试实例，不删锁、不借用现有库、不改系统安全设置。

## 4. 私测签装与发行门槛

- ad hoc 临时签名只作本机授权私测。可用 `codesign --verify --deep --strict` 核验独立解包的 Mac 副本；不清安全标记、不关 Gatekeeper、不重签现有安装。正式分发仍需核对 Developer ID 签名、公证和干净机器正常安装。Windows 核对所用 ZIP 的 SHA-256，正式签名另核 Authenticode 信任链；能启动不是签名通过。
- 公开源码不会自动更新用户的 App。稳定分发须另行确认，并让两端构建、版本/构建号、签名与归档摘要对应**同一个审核过的源码提交**。分平台验首次启动、旧库迁移、导入、音画同步、字幕、导出和更新；实际线上结论须与模拟测试分开，并另核服务及素材范围。
- 随包保留依赖版本、来源和适用许可证/声明，分别核对 Qt、FFmpeg、Whisper 等再分发组件。真实项目、媒体、密钥、个人截图、缓存和日志不进源码分支。

定位代码：`CMakeLists.txt` 定义构建目标，`src/main.cpp` 接收启动参数，普通界面在 `ui/Main.qml` 和 `ui/Editor.qml`，编辑、时码与存储在 `src/core/`。另见 [开发说明](../开发说明.md)、[发布准则](../发布准则.md)、[Windows 验收说明](../qa/windows-candidate.md)。
