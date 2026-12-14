# 修改记录和可追溯范围

## 选定的交接点

Git 基线：`5edeb8a007e31e157c689025c5e1df95d1775801`。在此之上放入**已实测的 H01c02**，不是把未验证代码塞进已通过的版本。历史版本号是研发标记，不是 Git 提交号。本次整理以前没有为每一步生成公开 commit；以下按已有源码和实测记录归纳，不能按这些编号执行 checkout。

| 内部里程碑 | 发生了什么 | 本分支如何处理 |
| --- | --- | --- |
| 早期接力、素材索引和可选试点 | 在 Qt 工作台、原生命令、SQLite 之外增加范围校验、视觉/编排角色、来源时间与试点测试；有过人工中转的首剪和真实导出 | 保留可复核代码和历史文档；人工中转不等于原生直连。 |
| T30c、B30–B48 | Windows 便携版普通界面测试；Mac 离屏建立了手改保护、单卡拖入、成组改时长、活动父稿的回归 | 这些是不同构建的记录。重启后未找到若干后期临时树的完整同字节副本，不能断言其修复已全部进入此处。请复跑矩阵对应行。 |
| R18q 回收基线 → H01a | 从 976 项可核验源记录恢复，接入历史/发布校验、小范围编辑记录、显式关闭本次自动更新等 | 见下表；正常发行仍默认检查更新。 |
| H01b → **H01c02** | 选择单模型视觉与编排、首剪范围冻结、回复及落稿核对、工作台只导入素材库的快捷键、输入与关联控件调整 | **当前检出的主程序和助手。** Swift 助手、Qt 主程序、本机临时签名私测件及实际首剪在这一线上。 |
| H01c03 → H01e-04；或 H01c02 → H01d | 单图连接诊断、显式低思考档方案；另一路是历史和手改保护预案 | 仅[文本补丁](experiments/README.md)，不是活动代码，不能据此声称已编译、已安装或已在线。 |

## 从回收基线到当前的主要改动

这 23 处是相对 R18q 的文件，不是相对 Git 主分支的全部差异。

| 环节 | 定位 | 接手时要核对 |
| --- | --- | --- |
| 构建、启动 | `CMakeLists.txt`、`src/main.cpp` | 常规构建与试点开关分离；`--no-auto-update-check` 只影响本次启动。 |
| 事务、历史 | `src/core/store.cpp`、`src/core/store.h`、`src/studio.cpp`、`src/studio.h`、`src/selectedplanhistory_p.h`、`src/selectedplanworkbench.cpp`、`src/wholemultirolecommit.h` | 项目、修订、来源及当前历史；撤销或另建分支后不能拿历史末笔代替有效父稿。不同入口接入程度有别。 |
| 连接、路由、写入 | `src/settings.cpp`、`src/jobs.cpp`、`src/execution.cpp` | 单模型连接需锁定视觉与规划角色、只可空轨整剪；强回执和兼容链不是同一种凭证。 |
| Mac 助手 | `src/assistant/Providers.swift`、`src/assistant/VisionProvider.swift`、`src/assistant/main.swift` | 图片分批、请求/解析、结果和计数；Windows 有独立实现，不能把 Swift 测试结论套到 Windows。 |
| 工作台 | `ui/CaptionInspector.qml`、`ui/ChatModels.qml`、`ui/ClipInspector.qml`、`ui/ConnectionDialog.qml`、`ui/Editor.qml`、`ui/EditorKeys.qml`、`ui/Main.qml`、`ui/StickerInspector.qml` | 普通模型选择与锁定、新增「导入到素材库」Ctrl/⌘+Shift+I；原 Ctrl/⌘+I 仍是「导入媒体」。留意文本编辑焦点、文件框重入和取消。 |

## 公开投影和核对

- 原 977 项私测源码清单中，排除 2 项预留盲验答案，3 份历史文档去掉机器路径，给 README 加分支提醒，候选工作流移至 [只读参考](reference/windows-candidate.yml.txt)。**程序源、构建入口没有为交接另改逻辑。** 不随附原始素材、模型、私有脚本环境、运行时供给目录和曾用密钥。需要保留答案的历史限定测试不是普通开发构建的先决条件。
- [snapshot.json](snapshot.json) 记录公开投影的 975 项 SHA-256 和长度。另保留基线已有的使用指南和工作台截图；新增的交接资料与实验补丁不属于这 975 项。相对上述 Git 基线，投影中 217 项字节相同，117 项修改，641 项新增；两个仅基线有的文件不删除。
- 如果只想看正式代码差异，执行 `git diff --stat 5edeb8a007e31e157c689025c5e1df95d1775801 HEAD -- CMakeLists.txt cmake src ui scripts rust`。Git 只承载已核对的公开投影，下面是生成私测件时的独立源清单摘要，不是整个公开目录的哈希：

| 源清单 | SHA-256（仅作归属识别） |
| --- | --- |
| 恢复基线 | `7398db5c202d062b7981b998790f2f0ba515416b993fd4d438bbc5655a6df482` |
| H01a | `8163885df2cf45331453303a24c8aa90d17f3bfaa5be327c1cd142eea319b7c6` |
| H01b05 | `0e56e6c3a72d0777bd45013b2a9c4ead2b763c2dd4d65311f6a861b3d8e2d079` |
| H01c02 | `f3373651b79855480184adde15c6ceba625b2305437ae8467c07b96bf9ba074b` |
