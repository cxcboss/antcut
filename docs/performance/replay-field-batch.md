# 批量撤销与重做：索引现有草稿

上一个试点优化了合拢空白段，但撤销其 2,000 条字幕草稿仍需约 210 ms。原 Edit::replay 每处理一个字段都从文档取出 Qt JSON 数组并线性找 ID；只要写一个字段就重新把数组放回文档。

此试点只处理至少 32 项的纯字段补丁。对实际用到的表按需扫描和缓存 ID→首个同名实体的索引。若一大批属性都作用于开头几个片段，不为草稿其余实体预分配索引。在一个本地数组上按原顺序逐项比较与修改，最终写回一次。该逻辑处理的是 Qt 自己持有的 JSON；没有新增 Rust 接口或重新序列化草稿。没有变更 Store、AI job 或媒体后端。

以下情况沿用原逻辑：添加/删除实体、实体 ID 变更、项目 clips/assets 整表替换、未知命令以及小补丁。新旧路径共享字段校验、嵌套属性、后续手动编辑冲突、重排保护和帧率处理。回退时仍先恢复被引用的素材、再处理对应片段，删除时仍检查实际引用。未命中 ID、缺失字段与显式 null 维持原行为。

## 验证

- Qt 6.9.3、Apple M1 Max，Release、macOS 15.0 目标。与阶段1 commit 3169d272 比较相同的真实 Studio/SQLite 工程；每规模每实现 20 个有效样本，4 个交错进程块，含单独暖机。该组为共享机器上的探索数据。

| 字幕 | 撤销 P50：原 → 候选 | 重做 P50：原 → 候选 |
|---:|---:|---:|
| 50 | 25.11 → 25.40 ms | 24.74 → 25.53 ms |
| 500 | 39.02 → 28.26 ms | 39.10 → 28.44 ms |
| 2,000 | 205.35 → 38.84 ms | 208.87 → 39.65 ms |

2,000 条的撤销和重做中位数分别为 5.29× 和 5.27×。50 条没有实质性提速，小样本尾部不可当成稳定上限。需要更长的空闲机重复测量、Windows x64及真实用户工作负荷再认定发行表现。
- replay_batch_test：360 个确定性场景，每个检查正向、反向、重复、再反向，共 1,440 次实际重放。逐个与保留的标量路径比较整份 JSON 和冲突数；相同驱动单独链接阶段1库，全部输出摘要一致。覆盖嵌套属性、缺失/空值、Unicode、重复/缺失 ID、结构/ID 修改回退、人工改动、失效素材关联及表替换。
- replay_store_test：测试子进程只操作临时目录；在 SQLite 已标记撤销并写入草稿、尚未提交时退出。重启检查无半提交状态；接着验证后续人工编辑仍保留，撤销/重做的 revision、选择和顺序正确，重复重做为空，新编辑切断旧的重做分支。
- 原有 edit_test、beat_draft（含旧方案拒绝）和 timeline_gap_parity 通过。未据此推断所有并发云端模型场景、所有机器或整个应用都变快。

    cmake --build build-pilot --target replay_batch_test replay_store_test timeline_gap_studio_bench beat_draft edit_test timeline_gap_parity
    ctest --test-dir build-pilot -R '^(replay_batch_test|replay_store_test|timeline_gap_parity|beat_draft|edit_test)$' --output-on-failure
    python3 scripts/bench-timeline.py --baseline ../stage1-build/timeline_gap_studio_bench --candidate build-pilot/timeline_gap_studio_bench --output history-results --blocks 4 --samples 5

比较输入时，studio 驱动会核验实际落库剪辑数组、所有改动的时间点，以及撤销和重做结果；基准不需要模型密钥。
