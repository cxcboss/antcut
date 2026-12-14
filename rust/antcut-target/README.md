# 本机剪辑指令：片段定位试验

工程内的独立试验，默认不开启，不能仅凭本目录的测试发布。当前版本只将初次、单工程、本机、单片段操作的确切目标交给 Rust 判断。云模型、引导/修正、复检、批处理、其他创作工具及编码器不在本次迁移之内。

## 边界

1. 宿主传 UTF-8 指令和本次的片段快照（起止时间、轨道类型、选中/不可用标记），Rust 只返回 **原数组索引**与来源/判决；不保存 ID、不写数据库、不发网络请求。
2. 编号按时间线顺序，在正确轨道内解析，不按素材库或数组顺序排序。明确的“第 N 个”“最后一段”“下一段”优先于无关的当前选择；同起点无法排序、复数歧义、失效选择、编号越界、禁用目标，均不猜。独立音频与视频原声不同。
3. 显式选区与来源可通过调用方传入；本试验仅验证该协议，**没有把这两个输入接入工作台的真实界面**。仅完全落入标记范围的片段可作为候选，部分相交不隐式裁剪。选区内多段且未指明编号时，需要明确目标。
4. 完整删除只允许无额外修饰的单个片段。“删除第二个视频的开头1秒”“删除原声”不能扩大成删除整段。暂不能安全执行的复杂语句保留为后续规划器的输入，不算已支持。
5. Swift / Windows Qt 各自复用原命令生成和参数校验。宿主在确认本机分发且属于本轮任务后，锁定最多一条命令，不会自动补配乐或字幕；在接受方案和执行时检查工程修订，避免覆盖手剪。用户查询只答复，拒绝写入不计为成功。编辑仍走原有事务、撤销和恢复机制。

## 构建和回放

- Rust 1.87+（本轮实测 1.92.0），无第三方 crate。运行 `cargo test --locked --offline` 和 `cargo clippy --all-targets --offline -- -D warnings`。
- `cargo run --offline --bin target-replay` 是只读验算器。输入第一行是指令，第二行是播放头、选区起点、选区终点、范围标记，之后每行一个片段（起点、终点、类型、标记）。值均为整数，时间均为毫秒。
- 下例中的选中项是第1段，输出 `tag=1, index=2`：索引从0计，对应第3段。

```text
删除第3个视频
0 0 0 0
0 2000 1 1
2000 4000 1 0
4000 6000 1 0
```

- 完整 C 调用约定见 [antcut_target.h](include/antcut_target.h)。索引必须即时映射回同一快照中的 ID，不能跨版本缓存索引。
- 项目 CMake 添加 `-DANTCUT_TARGET_PILOT=ON -DBUILD_TESTING=ON`；运行 `cmake --build <构建目录> --target assistant inspector_ui`，Mac 使用 `ctest --test-dir <构建目录> -R local_target_ui --output-on-failure`。发布仍需单独通过 Mac/Windows 打包和产物验收。
- 离线语义回放：`python3 qa/contract.py <AntAssistant>`、`python3 qa/extended_contract.py <AntAssistant>`、`python3 qa/blind_phase1.py <AntAssistant>`、`python3 qa/extended.py <AntAssistant>`。在宿主 Mac 编译 Windows 的规划器适配器可以比较语义，但不能代替原生 Windows 安装与运行。
- 未开启时沿用旧助手；这只用于开发阶段 A/B 定位。已发现旧版尚有误删风险，不能把关闭试验当作安全回退发布。

## 后续

将尚未覆盖的合法局部裁剪、分离原声等请求分派到一个有类型的规划协议，先校验目标、源区间、改动类型及工程修订，再生成可撤销修改。保留原项目能力，在同份素材上完成手动交互与最终成片比对，再考虑默认启用。

可用 `ANT_TEST_BUILT_ASSISTANT=/path/to/AntAssistant python3 src/assistant/check.py` 运行原工程的全套助手兼容测试。
