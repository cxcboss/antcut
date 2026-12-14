# 候选补丁，不是已启用功能

这三份文本没有加入构建。**只能选一条线，从未改过的 H01c02 分支各自开始**。01 与 02 有先后依赖；03 属于独立方向，不能叠在 02 上。每份是在已有文件上做的 LF 统一差异，没有执行程序、凭据、真实工程或媒体。公开的 [清单](manifest.json) 给出每件补丁、各文件前后 SHA-256 与依赖顺序。用 [离线校验器](../verify_handoff.py) 可在内存中核对准确上下文及结果，不写工作树。

| 路线与前置 | 意义 | 还不能做什么 |
| --- | --- | --- |
| [01](01-connection-check.patch) · H01c02 起步，8 文件 | H01c03：智谱专用的合成单图视觉回包检查 | 未在实际安装版跑通，不是对原失败的鉴权结论，更不是整片剪辑。 |
| [02](02-explicit-effort.patch) · 必须先有 01，10 文件 | H01e-04：Luna 显式 `none`、单图与整剪分开、核对抽样/发送内容和回执 | **不要直接用于付费测试。** 补丁版 `Providers.swift` 中一个助手可能继续把同一素材的剩余批次送出。宿主拒收迟到结果，不保证已经阻止了后续请求；也不证明任何费用被撤销。先补主程序逐批取件、隔离取消和授权后再实测。 |
| [03](03-history-draft.patch) · 直接基于 H01c02，13 文件 | H01d：窄范围父稿查询、手改记录、字幕编辑和历史保护的试验；含先前 5 文件试验，不必再次叠加 | 只读父稿查询仍查 Flash 专用来源记录与手改切点、首字幕等条件，成功只说明 `saved_parent_only`；**不适用于已经成功的通用 Luna 稿**。输入法、同稿应用、批量操作、撤销分叉仍待原生验证。 |

实际检查：23 份源文件、31 个文件状态、201 个差异块，经离线按行号和上下文核对前后摘要。另用系统 Git 在两份独立临时文本树上运行 `apply --check`、应用、反向预检、反向应用，三份合计 12 步，全部恢复为基线原字节。没有编译或运行这些候选。

补丁不适合自动合并。两路都动到 `src/studio.h`，02 与 03 也涉及 `ui/Chat.qml`，上下文和前置摘要不等。保留原来的非 Flash 稿作为普通可编辑稿；不要往旧稿补造原本不存在的来源记录。

## 在独立工作目录只检查补丁

在仓库根、干净检出、没有换行重写时执行下列命令。先看差异；不要把试验目录打包发给用户。示例仅验证应用顺序，不运行产品、脚本或 API。

```sh
git worktree add --detach ../antcut-effort-review HEAD
git worktree add --detach ../antcut-history-review HEAD
git -C ../antcut-effort-review apply --check docs/handoff/experiments/01-connection-check.patch
git -C ../antcut-effort-review apply docs/handoff/experiments/01-connection-check.patch
git -C ../antcut-effort-review apply --check docs/handoff/experiments/02-explicit-effort.patch
git -C ../antcut-history-review apply --check docs/handoff/experiments/03-history-draft.patch
```

上例仅在第一个临时工作目录展开 01，才能检查 02；03 在第二个目录独立检查。任一步失败就停止并核对检出和前置补丁，不用模糊上下文、忽略换行或强行套用。不要误把“可以应用”写成“编译通过”。
