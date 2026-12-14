# Rust 时间线试点：收拢无画面空白

只迁移同轨区间冲突扫描。草稿格式、AI 动作名称、字幕文字、轨道分组、撤销记录及渲染器保持原有行为。旧工程中缺失/null/数字/数组/对象形态的轨道标识按原 Qt JSON 相等语义分组。剪辑结果先在副本上计算；新重叠和跨空白声音/字幕仍拒绝，不盲目改动同步。旧实现可能发生有符号整数溢出的损坏时间戳现在会报错。

原实现双层检查所有同轨片段，字幕量大时反复反序列化 JSON。新方案按旧时间排序，用前缀最大值回答新区间是否重叠（O(n log n)），并复用排序后的空白区间和前缀长度。Rust 通过唯一的 C ABI 接口读取借用数组；不跨边界传递 Qt、对象所有权、字符串或异常。Rust 自动拒绝不满足 ABI 契约的输入，转用同复杂度的 C++ 扫描；不会退回二次循环。关闭开关会直接选用 C++ 扫描。

## 已测速度：完整 Studio 动作

M1 Max / 32 GB，macOS 27.3，Qt 6.12.0，arm64，Apple Clang 21、CMake 4.4.4、Ninja 1.13.2、rustc/cargo 1.92.0。原版 f7aa3db 与试点均为 Release；此组开发机计时未指定 deployment target，产物 minOS 27.2。不能按该产物推断旧系统支持。

| 字幕数 | 原版 P50 | 试点 P50 | P50 加速 | 原版 / 试点 P95 |
|---:|---:|---:|---:|---:|
| 50 | 25.63 ms | 24.45 ms | 1.05× | 30.49 / 25.94 ms |
| 500 | 136.73 ms | 30.18 ms | 4.53× | 162.22 / 48.12 ms |
| 2,000 | 1,732.14 ms | 45.77 ms | 37.84× | 1,789.28 / 78.68 ms |

![相同素材、相同命令的耗时](timeline-stage1.svg)

每个规模每版本 6 个随机交错进程块，每块 1 次预热 + 5 次计入，合计 180 个有效样本。每次新建临时 SQLite 工程，两个图像片段、一个 2 秒空白段和指定数目的合成字幕。真实调用 Studio::perform，计时包含同步校验、变更、保存及同步刷新；不含后续异步绘制、模型网络等待或编码。两侧每轮核对所有剪辑位置、完整剪辑数组 SHA-256、撤销和重做实际存储值。在 2,000 条时，排队 UI 事件中位等待 1,732.14→45.78 ms；撤销 232.95→231.72 ms，重做 241.15→238.00 ms，六轮进程中最大 RSS 193.9→193.6 MiB。该动作当前仍在主线程，不能宣称零卡顿或支持执行中途取消。

另用 1,000 条字幕测试 1 / 100 / 1,000 个空白段（真实命令，不含 Studio 保存，每组预热后 3 次）：成功情况分别 389→1.81、381→2.07、626→3.83 ms；1 个空白的提前拒绝 1.21→2.03 ms，1,000 个空白的提前拒绝 4.84→3.81 ms。拒绝路径并非总能加速。相同算法的 C++ 对照与 Rust 量级相近，收益主要来自数据结构与复杂度，不能由此推算导出、云端模型或整款软件提升 50–100 倍。

## 复现、回退和验收

安装项目要求的 Qt 和 C++ 工具链，试点另需 Rust 1.85+ 与对应 target；已验证工具链为 1.92.0。Cargo 没有第三方依赖，构建使用锁文件和离线模式。Windows 使用 x86_64-pc-windows-msvc，macOS 按构建架构选择 aarch64-apple-darwin / x86_64-apple-darwin，并传递 MACOSX_DEPLOYMENT_TARGET。Rust 编译器不进入最终应用。

    cmake -S . -B build-pilot -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DANTCUT_RUST_TIMELINE=ON
    cmake --build build-pilot --target AntCut timeline_gap_parity timeline_gap_studio_bench
    ctest --test-dir build-pilot -R timeline_gap_parity --output-on-failure
    build-pilot/timeline_gap_parity --stress
    cargo test --release --locked --offline --manifest-path rust/timeline-core/Cargo.toml
    cargo clippy --all-targets --locked --offline --manifest-path rust/timeline-core/Cargo.toml -- -D warnings

替换开关为 OFF 即可验证无 Rust 的回退构建。发行 SDK 验证应另建目录，明确 Qt 6.9.3、macOS 15.0 目标和架构。打包脚本可选择 ANT_RUST_TIMELINE=ON（macOS）或 -RustTimeline（Windows）；默认关闭。Mac/Windows 最终签名、解包、离线启动和真实场景回放需要独立验收。

从仓库根目录比较同一基准驱动与原版：

    git worktree add --detach ../antcut-v088 f7aa3db
    cmake -S ../antcut-v088 -B build-v088 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PROJECT_INCLUDE="$PWD/scripts/bench-timeline-baseline.cmake"
    cmake --build build-v088 --target timeline_gap_studio_bench
    python3 scripts/bench-timeline.py --baseline build-v088/timeline_gap_studio_bench --candidate build-pilot/timeline_gap_studio_bench --output bench-results

Windows 多配置构建需将上述可执行路径指向 Release 子目录；两侧使用相同架构、SDK、编译优化和素材，保留完整样本，不挑最快的一次。该驱动仅使用合成图片、字幕和临时目录，不读取个人素材、不调用模型服务。

阶段验收：在 arm64、Qt 6.9.3、macOS 15.0 deployment target 下，Rust 打开的完整应用和编辑用例已构建，edit_test / timeline_gap_parity 通过；Mach-O 最低系统版本为 15.0，运行主机仍是 27.3，不能代替 macOS 15 真机验证。Qt 6.12 的 Rust 关闭构建及同一组测试亦通过。Windows 仍需用项目原 Windows runner 验证，未经该门槛不可标记为新发布版。
