# 剪辑蚁开发交接

开发主线为 `main`。在新目录中运行以下命令获取最新代码。

```sh
git clone --branch main -c core.autocrlf=false https://github.com/cxcboss/antcut.git
cd antcut
git status --short
```

## 从哪里开始

| 工作 | 入口 |
| --- | --- |
| 构建、测试和本机交付 | [必读](必读.md)、[开发说明](docs/开发说明.md)、[发布准则](docs/发布准则.md) |
| 工作台、时间线与连接设置 | [Qt 界面](ui/)、[Studio](src/studio.cpp)、[模型连接](src/settings.cpp) |
| 智能剪辑、多轮追加和成片复核 | [操作与验收](docs/智能剪辑测试说明.md)、[任务流程](src/film.cpp)、[多轮要求](src/filmbrief.h)、[效果核对](src/effectdirector.h) |
| 工程数据、编辑与撤销 | [核心模块](src/core/)、[诊断日志](docs/诊断日志.md) |
| AI 剪辑与在线复检 | [模型辅助进程](src/assistant/)、[任务执行](src/execution.cpp)、[复检](src/editreview.cpp) |
| 媒体、花字、图表与动画 | [媒体模块](src/media/)、[动效模板](motion/)、[第三方曲线](src/third_party/aheasing/) |
| 回归与平台构建 | [测试](tests/)、[构建脚本](scripts/)、[持续集成](.github/workflows/) |

## 当前进度

Mac 开发版已在独立资料库实测普通在线连接的人机接力、风格学习、配对字幕与片尾复检、复检中断重试、模型目录和可编辑花字与图表。单视觉模型首剪仍要求空时间线。双端一致性、网络中断覆盖范围、启动及返回首页性能仍需复核。版本和构建号以 [CMakeLists.txt](CMakeLists.txt) 为准。主线的测试改动不等同于新的稳定发行版。

首页助手可查询项目与收藏、学习命名风格、把指定项目交给剪辑助手。复测时按[使用指南](docs/使用指南.md)依次操作，手动加一条字幕后关闭项目，再次打开并要求只修剪结尾。检查字幕、撤销记录以及导出音画时长。单独说“复检时间线”应保留草稿，明确要求修复片尾越界时才清理片尾。相关回归见 `home_workflow`、`chat_routing` 和 `tests/inspector_ui/tst_project_drag.qml`。

## 2026-12-15 原始交接快照

以下结论只适用于历史提交 [4326a7d](https://github.com/cxcboss/antcut/tree/4326a7dcfca3c885787ad607721dbc68aadb55a5)。需要复核当时的快照时，在单独的空目录执行以下命令。日常开发使用上面的主线。

```sh
git clone --no-checkout -c core.autocrlf=false https://github.com/cxcboss/antcut.git antcut-handoff
cd antcut-handoff
git switch --detach 4326a7dcfca3c885787ad607721dbc68aadb55a5
python3 -I -B docs/handoff/verify_handoff.py
```

Windows 可用 `py -3 -I -B docs/handoff/verify_handoff.py`。先将 HEAD 与交接时单独给出的提交号比对。校验使用 Python 3.9+ 标准库，只读检查交接快照、实验补丁上下文与剪辑时码，不安装依赖、不碰实际资料库、不请求 API；不等于编译或实机验收。已有未提交工作不要强行覆盖、重置或放弃，另开工作目录即可。

### 原始快照验收范围

| 能确认的事 | 结论 |
| --- | --- |
| Mac 普通界面，两个真实公开视频，单视觉模型首剪 | **已实测。** 两个源分别留下 26、24 个观察；生成并保存 3 段、7 秒、可继续编辑的主轨，项目修订从 1 到 2。 |
| 成片质量 | **未过。** 当前自动选择只用无声补画面，没有用到带声口播；没有字幕或旁白。不能从写入成功推断内容、节奏和音画都好。 |
| 同一稿人机交替剪辑 | **未过。** 这条单模型入口要求空时间线。保存稿能作为本地项目存在，不代表可以把它再交给 AI。不要用清空重剪冒充续剪。 |
| Windows | **旧版有真机证据，当前版待验。** 不要将早先的手剪、字幕与导出结果算作 H01c02 的在线结果。 |

## 接手顺序

1. [构建与最小离线检查](docs/handoff/BUILD.md)：先编源码目标，核手剪和重开。完整打包还有单独的运行时供给与签名要求。
2. [修改记录和代码地图](docs/handoff/CHANGES.md) · [实测矩阵](docs/handoff/TEST-MATRIX.md)：区分现在检出的代码、早期试验和未复原的中间版本。
3. [真实首剪的调用与保存](docs/handoff/ONLINE.md) · [脱敏数据](docs/handoff/first-cut.json)：排查时优先看已保存的结果，不要为了复现重复付费。真实项目库、凭据和视频不在 Git 中。
4. [同一份稿的两轮接力](docs/handoff/CONTINUATION.md)：**建议第一笔本地改动**是把已保存的一个片段交给只读预演，显示将改哪些字段。先做手改保护、过期拒绝和一次可撤销写入，再接新的真实模型授权。
5. [后续目标与验收顺序](docs/handoff/ROADMAP.md) · [未编译的实验补丁](docs/handoff/experiments/README.md)。补丁仅供评审，不能顺序全部套用。

## 安全与范围

不要在仓库、命令行参数、日志或截图中放凭据。真实测试需有权使用相应服务和素材，并核对所选模型、外发内容及费用。当前连接在本机存储凭据，文件访问限制不等于加密；优先使用独立、可撤销的测试凭据。不提交真实工程、逐帧内容、模型正文、个人目录或历史原始日志。第三方许可文件按原组件保留，本交接不新增对模型、视频、整套程序或第三方运行时的再分发授权。
