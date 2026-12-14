# 剪辑蚁 · 2026-12-15 开发交接

**从这个分支继续，不从发布 ZIP 反推代码。** 本分支以 macOS 实机生成第一份真实在线草稿的 H01c02 为工作树。版本字段仍是 0.8.8 / Mac build 46，和正式下载相同的版本号不代表相同代码。这里没有新 Release、签名安装包或已验证的 Windows 同版成品。

## 本机开始

用全新目录，保留已有工作副本和项目。以下命令不切换旧目录的分支，也不触发模型：

```sh
git clone --single-branch --branch handoff/antcut-20261215 -c core.autocrlf=false https://github.com/cxcboss/antcut.git antcut-handoff
cd antcut-handoff
git rev-parse HEAD
git status --short
python3 -I -B docs/handoff/verify_handoff.py
git switch -c dev/continue-saved-draft
```

Windows 可用 `py -3 -I -B docs/handoff/verify_handoff.py`。先将 HEAD 与交接时单独给出的提交号比对。校验使用 Python 3.9+ 标准库，只读检查交接快照、实验补丁上下文与剪辑时码，不安装依赖、不碰实际资料库、不请求 API；不等于编译或实机验收。已有未提交工作不要强行覆盖、重置或放弃，另开工作目录即可。

## 当前进度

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

正式版继续看 [主分支](https://github.com/cxcboss/antcut) 和 [发布记录](https://github.com/cxcboss/antcut/releases)。本分支保留原始说明及历史实验记录；理解当前状态时以本页和实测矩阵为准。
