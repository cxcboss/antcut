# AI 工作台的开源参考

建议让菜单、快捷键和 AI 调用同一套编辑命令。比如 AI 执行「把这段素材在第 120 帧切开」，应该和用户按快捷键得到相同的两个片段、同一个切点和一条可撤销的记录。用户接着拖动其中一个片段，下次 AI 调整时也要读到这个新位置。

## 从十个项目借鉴什么

| 项目 | 源码或文档中可核实的做法 | 在剪辑器里的用途 |
| --- | --- | --- |
| Cutline | 手工切片分发 `split_clip`。文档服务把一次编辑记进共享撤销历史，并向已打开项目的界面广播带来源的工程变化。[手工切片](https://github.com/Aepzie/cutline/blob/ab71520285881d8dfa78f5ebca00f8a166e84962/apps/web/src/editor/commands.ts#L18-L36) · [提交和历史](https://github.com/Aepzie/cutline/blob/ab71520285881d8dfa78f5ebca00f8a166e84962/packages/mcp-server/src/documents.ts#L266-L317) · [界面同步](https://github.com/Aepzie/cutline/blob/ab71520285881d8dfa78f5ebca00f8a166e84962/packages/mcp-server/src/http/ws.ts#L187-L200) | 让右侧轨道、字幕和播放器跟随真实工程变化。再为原生界面分别做好面板定位、帧呈现和逐步落盘。 |
| WeftCut | 桌面应用把打开和新建项目提供给代理。测试还检查通过 MCP 修改的操作会记为相应代理，从界面手动加轨记为用户。[项目工具](https://github.com/WeftCut/WeftCut/blob/096982f702f024a83e8c2f6ecd535e4af2127ad3/apps/desktop/src/main/mcp/projectTools.ts#L20-L60) · [操作来源测试](https://github.com/WeftCut/WeftCut/blob/096982f702f024a83e8c2f6ecd535e4af2127ad3/apps/desktop/src/main/mcp/server.attribution.test.ts#L44-L79) | 在未打开草稿时也能用 AI 管理项目，进入草稿后读取手剪和 AI 剪辑的统一记录。 |
| Zed | 编辑器通过 ACP 承载外部代理的对话，外部代理管理其运行时与登录。它还提供独立的模型 API 接入说明。[外部代理](https://zed.dev/docs/ai/external-agents) · [API 接入](https://zed.dev/docs/ai/use-api-access) | 「AI 连接」页面把官方代理登录和模型 API 列为两种连接，按各自实际提供的能力显示设置和用量。 |
| Blender | 视频序列编辑器的切分命令定义执行函数、可用条件、帧参数和撤销标记。菜单通过同一命令标识调用它。[切分命令](https://github.com/blender/blender/blob/v4.2.0/source/blender/editors/space_sequencer/sequencer_edit.cc#L1493-L1516) · [菜单调用](https://github.com/blender/blender/blob/v4.2.0/scripts/startup/bl_ui/space_sequencer.py#L998-L1008) | 为每项功能登记参数、前置条件和结果。用同一工程检查手工入口和 AI 入口产生的变化是否一致。 |
| Pitivi | 手工切片进入名为 `split clip` 的操作组。操作组遇到异常时回滚，撤销按倒序执行组内动作。[时间线切片](https://github.com/GNOME/pitivi/blob/a6473c5844353eefd2495aa60584538a0b33661e/pitivi/timeline/timeline.py#L2382-L2412) · [操作组实现](https://github.com/GNOME/pitivi/blob/a6473c5844353eefd2495aa60584538a0b33661e/pitivi/undo/undo.py#L115-L165) | AI 与手工按实际提交顺序共用历史。一次剪辑可按意图分组，用户的小幅手调也有独立记录。 |
| OBS Studio | 远程设置位置会修改真实场景对象。对象变化后，事件处理器读取实际位置、尺寸等状态，再发给订阅者。[设置场景对象](https://github.com/obsproject/obs-websocket/blob/bbd1ef0af54598f3f9f105b2d1a79986afcfa910/src/requesthandler/RequestHandler_SceneItems.cpp#L513-L528) · [状态变化事件](https://github.com/obsproject/obs-websocket/blob/bbd1ef0af54598f3f9f105b2d1a79986afcfa910/src/eventhandler/EventHandler_SceneItems.cpp#L282-L306) | AI 调音量时，用户能看到对应轨道的数值变化。引擎报告编辑已提交，预览窗口报告画面已呈现。需要视觉确认时，等待对应工程版本的预览帧。 |
| Ardour | 可按配置保存一定深度的撤销历史，重新打开工程时读取。保存失败时有恢复旧历史文件的处理。[会话历史实现](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/session_state.cc#L4799-L4878) | 重新打开工程后还可以继续撤销和重做。界面可显示编辑者、时间、受影响片段和动作名称。 |
| SQLite | 同一个事务中的修改可以整体提交或回滚。WAL 提供数据库级恢复，掉电持久性取决于同步配置及存储设备。[事务保证](https://www.sqlite.org/transactional.html) · [同步设置](https://sqlite.org/pragma.html#pragma_synchronous) | 把工程变更、步骤编号和完成状态写入同一事务，再通知界面。恢复时跳过已提交步骤。导出文件、云服务请求等另有副作用，要先核对实际结果再决定是否重试。 |
| Immich | 对图像和查询文字分别生成向量，搜索时可按向量距离返回候选资产。[双端编码](https://github.com/immich-app/immich/blob/91d4ccc1ab7b832529d7853998e07999575ab4c8/server/src/repositories/machine-learning.repository.ts#L205-L216) · [候选排序](https://github.com/immich-app/immich/blob/91d4ccc1ab7b832529d7853998e07999575ab4c8/server/src/repositories/search.repository.ts#L320-L334) | 要找到「黄昏下雨的车窗」在视频中出现的几秒，还要按镜头建立索引，结合文件名、转写和时间码，返回可试看、可改选的候选段。 |
| Aider | 按相关性整理代码符号，在 token 预算内发送摘要，需要时才展开具体文件。[上下文预算](https://aider.chat/docs/repomap.html#optimizing-the-map) · [源码](https://github.com/Aider-AI/aider/blob/5dc9490bb35f9729ef2c95d00a19ccd30c26339c/aider/repomap.py#L629-L708) | 完整工程和历史保存在本地。给模型当前选区、有关片段和最近改动，必要时再读取某段字幕、关键帧或命令的完整参数。节省多少要用相同任务、相同完成质量来测。 |

## 第一轮验收场景

让 AI 连续切两刀、移动片段、调低音量。执行时检查右侧的遮罩能拦住指针和编辑快捷键，仍能看见面板切换、切点出现和轨道变化。用户叫停，手动修正其中一个切点，再让 AI 接手。核对它能读到新的切点，也能一键撤销最新一轮而保留此前的手剪。在提交前、提交后但界面收到通知前分别强制退出，再打开同一工程，验证切点、音量、最近完成步骤和撤销顺序。对导出测试「文件已生成但状态尚未登记」时重新打开，确认同一任务可以识别成品。以上均为拟验证的产品行为。
