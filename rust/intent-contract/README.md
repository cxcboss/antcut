# AntCut：有类型剪辑计划验证器 v1（独立 Phase 3 原型）

此目录是针对原版 v0.8.8 (f7aa3dba85f92f4814921fb2601f25a9e259df42) 与监督集成版 (2ad8b70edc55470b522445a09c99afc173f83747) 的**私密研发原型**。不会修改原仓库、用户草稿、素材、正式软件或发布版本。实际 macOS ARM64 官方 Qt 6.9.3 Release SDK 验证见随附证据。Windows / Intel Mac 尚未运行。没有访问真实模型 API 或使用凭据。

## 1. 权限与意图

只接受版本化、类型明确的计划。无正则关键词解释自然语言的能力，也不假装能判断任意模糊指令。现阶段通过冻结样例中独立作者编排的计划做验证，未来可接模型和本地解析器。

| 输入 | 权限来源与责任 |
|---|---|
| Guard（可信宿主） | 当前真实项目 ID/修订、回合、完整快照 SHA、选择、播放头、被授权的操作/片段/素材/轨道、必须保留的字段/源区间/客观条件、导出许可及宿主签发 ticket。模型不得自报这些权限。 |
| Intent（不可信 planner） | 最多提交 Query、Edit、Export、EditAndExport、Clarify、Blocked 之一，目标/具体动作/条件。不得附带文件路径、任意 native 命令、新项目、未知字段、允许访问等覆盖宿主权限。 |
| Journal / Artifact（可信宿主） | 当前 SQLite 事务回执、文件读取和独立解码证据。决不能来自 planner 的“已经完成”消息。 |

需要真实宿主负责把用户的明确范围、手工选择和可靠证据分别转为 Guard；模糊、有多重候选或保护范围打架时保守询问。此原型不能自动从中文推导 Guard/Intent，也不能靠来源不明的字幕推定事实。对于事实字幕，更正仅接受用户明确文字或由宿主独立核实源片、原声区间、内容和 SHA 的证据；仅 ASR 推测不允许写入。样片中的 28→23 是人工构造的更正练习，实际之前 Studio 离线 ASR 正确识别 23，未复现原软件数字识别故障。

## 2. 当前能力

| 操作族 | 通过条件 | 不支持/必须澄清 |
|---|---|---|
| trim | 已有授权片段，固定位置，缩入当前源区间，普通单位速度、明确毫秒；音频/画面范围与 fade 派生字段有界 | 扩展源范围、非单位倍率、精确任意 29.97 帧数推断、联动字幕/分离音频、复杂转场 |
| remove | 授权单个片段，显式 non-ripple；可组成多片段计划 | 关联画面/声音/转场、自动缩拢其它轨、删除原文件/素材库 |
| volume | 已有有原声的媒体片段，0–4 倍增益，画面其他字段保持 | 局部毫秒静音需要分割新 ID、复杂混音/人声分离 |
| caption_text | 替换**现存**手动计时字幕，精确文本证据，时间/样式可保护 | 不自动转录、新增字幕、听写事实校验、自动阅读时长重算 |
| track_enabled | 精确已存在 track/lane，授权覆盖该轨每个片段 | 跨轨默默调整、轨道不存在或与目标不符 |
| assemble_primary | 已有普通主轨、每源唯一片段、计划引用明确原片 ID 与区间、顺序/时长/保留源片可验 | 叠轨、未知素材、新片段ID、重复片段/重复源、复杂转场、分离原声、非空标记/导出区间 |
| export | 宿主签发独立 MP4 ticket，草稿修订与内容完整绑定；实际文件大小、摘要、真实解码、时长验证 | 用户未许可导出、任意路径、擅自发布、其它容器 |
| query / clarify / blocked | 无写入、无导出、不冒充修改已经完成 | 由模型越权与其它动作混合 |

五类 QA 输入：店铺/口播事实、亲子手作顺序（两类已实现独立 native 成片盲剪回放）、多轨音频、节拍落点（结构化边界条件）、混合 6 分钟画面/贴纸/字幕/4K、HEVC、旋转/29.97fps 资料字段（最后两类为纯验证器测试，不是媒体实际解码或 4K 性能证据）。

原本单目标分流安全止步的 9 条可明确表达的复杂提示（8 条 safe_abstention + 1 条 safe_noop）：后1秒剪掉、前1秒剪掉、第3段只保留1.2秒并保护第2段、第3段保留1.5秒/不加配乐、删除指定第2段而非第3段、全角序号静音、调音50%且不删除、只静音保留画面、第3段去开头200ms。在 Rust+native 受控目标/计划回放中均有明确修改，其余片段不变。5 条保持澄清回放（可信 fixture 预先提供不确定范围；并未证明自动发现这些歧义）：局部静音0.5秒、前2帧（本版本不做帧率释义）、选择与序号冲突、多轨同序号、同名两片段。注意该通过仅指 host 提供正确目标与结构化 plan 的执行，原软件裸输入路由仍未替换。

## 3. 验证与事务

- Pure Rust preflight 在独立文档副本上逐步模拟。原生 JSON 格式不重建，不删除未知字段/素材 metadata。拒绝非法范围、重复 ID、越权、模式冲突、未满足保护或目的条件。
- 完整 JSON canonical SHA-256 拒绝同修订但实际内容变更、跨项目、过期计划；仅 openedAt/updatedAt 是易变的打开/保存时间，revision 仍参与绑定。一个回合的 Guard + Intent 也哈希并进入每步回执，不能把另一计划碰巧相同的变化当作同一次执行。
- 每步实际原生 before/after 与计划 hash **精确比较**。差分过程中发现原生 Qt 非 const JSON 访问会物化缺失字段：trim 改长度时 speed:null + sourceDurationMs；（旧版本曾物化 volume 的 audioDetached:null，现保持缺失、显式 null 与 false 的原始区别）；（旧版本曾物化 assemble 的 markers/workRange/exportSegments:null，现分别保留缺失、显式 null 与空容器原状，并拒绝非空保护项）；（旧版本曾物化固定字幕的 autoReadingMs:null；现已改为保留缺失/显式 null 的精确区别，只对真正自动时长字幕生成显式时长锁定）；指定轨操作的 videoLane:null。逐项按旧格式明确映射，不能全局将 null 与 missing 混为一谈。只为识别**无真实变化**而做很窄的已知默认值归一化（不用于实际回执、保护字段、CAS）。自动 FPS 若发生变化，本原型停下，未来需显式合法授权并验证。
- 本原型纯库**从不写数据库或文件**。独立 native harness 使用真实 Store/Edit：native simulate copy → Rust exact verify → SQLite 单事务内再读 CAS → saveDocument + history + applied + typed receipt；跨 Store reopen 可以凭同一前缀恢复。历史 applied 而无回执、迟到修订或 hash 不符必须停，不能自动重放。真实人工 Studio 修改后验证旧计划被拒绝。
- Verified 只在独立实际状态证据和完整回执满足时成立。Cancelled 无修改；Partial 清楚区分已真实提交的前缀及未做部分。AlreadySatisfied 仅在宿主允许且有明确已满足的客观要求、无实质变化时返回，不作为修改完成。合法 query 不修改或引发额外编辑/导出。
- 只导出: draft 不变且单独授权。EditAndExport: 编辑回执与输出分别验证。文件创建和 SQLite 无法简单同一事务；生产应按宿主 ticket 保留临时目标文件，原子替换/校验并持久化输出证据，重启发现既有临时产物要确认实际 bytes/hash/解码后才吸收，不得重复导出。当前 harness 使用真实 MP4、FFmpeg 解码和文件 SHA；库仅核验可信宿主输入的证据，不自行读取/验证真实音轨语义。

## 4. 可移植用法与 ABI

锁定 Rust 1.92.0，3 个直接依赖 serde/serde_json/sha2，Cargo.lock 固定传递依赖。

    cargo +1.92.0 test --locked --offline
    cargo +1.92.0 clippy --locked --offline --all-targets -- -D warnings
    cargo +1.92.0 build --release --locked --offline

测试机器使用现有 stable 工具链（实际 rustc/cargo 是 1.92.0）执行相同命令，不需登录或 Token。缺少 crates 缓存时先在合法构建环境准备已锁定依赖，离线阶段不拉网络。

Host-only JSON CLI：stdin 单个 {document,guard,intent,action}、stdout {ok,result} 或 {ok:false,failure}。--hash-document 接受完整 host document，仅返回绑定 hash。命令是测试桥，无编辑副作用。目标静态库 antcut_intent_contract；native/antcut_intent_v1.h 为固定 C ABI 一代入口，返回 opaque buffer handle，宿主只可读取长度限定的 UTF-8 字节，释放一次。不暴露 Rust/Qt 结构布局或混用分配器；排序和回执计算纯 Rust；FFI panic 边界 fail closed。错误 tag 见 Failure enum，null ABI handle 也必须拒绝继续。限制：32 MiB 输入、64 MiB 输出、最多 120 计划步、最多 10000 片段/素材，时间范围不超过 i32::MAX ms。解析拒绝未知字段与重复关键目标 ID。Rust 直接 API 仅可信宿主内部使用；绝不能让 planner 同时构造 Guard、文档、Journal 或输出证据。

Native C++ harness 在临时数据库、静态链接匹配阶段2源码的原生 Release core + Rust gap kernel + 本 Rust 静态库中运行（C ABI，不启动用户桌面，不使用模型）。native/run_native.sh 记录复现命令。真实 Studio 导入/人工修改、原生 edit/Store、真实 exporter 与 app 重开 Undo/Redo；不属于正式 Studio::send 的执行路径。

## 5. 接下来正式集成的门

1. 单独冻结当前生产 baseline，保留原项目 JSON/旧版任务兼容；新字段版本化。当前 P0 修复和已有 Rust pilot 不回退。
2. Host 逐功能产生可信 Guard，模型只返回 IntentSpec；先 shadow compare。若旧 EditPlan::prepare 会额外补音乐/字幕/转场、挪位置或修错目标，必须用独立预演差异检查，不能直接执行不同计划。
3. 明确支持能力表，不在未支持的合法复杂需求上打开全局开关导致原功能消失；保留旧路径仅在原安全闸有效且能够独立验证其允许范围时走，危险/未绑定操作不得偷偷 fallback。split、ripple、插入新ID、AI画面与声音识别、事实来源、复杂效果和字幕生成逐项迁移验证。
4. 正式数据库 receipt 与恢复机制迁移，原子 CAS/历史/回执必须同真实 Studio job 一致；取消、超时、旧任务、人工操作、后台多项目、卸载/升级、断电各有回归；输出 ticket 查验真实产物再恢复。
5. 再进行 Mac ARM64/Intel、Windows 真机、旧安装升级、完整媒体/长工程/真实 AI provider 与画面质量盲测、包安装和签名。该原型不证明生产模型理解能力或提速 50/100 倍，不能据此正式发布。

