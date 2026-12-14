#if ANTCUT_TARGET_PILOT
  import Foundation
  import AntTargetAPI

  /// Resolves only the explicitly enabled pilot grammar. nil means unrelated to a single-clip edit.
  /// All ambiguous, missing and out-of-range outcomes are terminal and carry no commands.
  func targetedLocalPlan(_ prompt: String, _ req: Obj, _ clips: [Obj]) -> Obj? {
    guard req["targetPilotEligible"] as? Bool != false, req["isSteering"] as? Bool != true,
      req["manualContinuation"] as? Bool != true, req["reviewRevision"] as? Obj == nil,
      req["executionFeedback"] as? Obj == nil, req["remainingCommands"] as? [Obj] == nil,
      ["", "plan"].contains(str(req, "executionMode"))
    else { return nil }
    var selection = Set(req["selectedClipIds"] as? [String] ?? [])
    let sel = req["selection"] as? Obj ?? [:]
    for key in [
      str(req, "selectedClipId"), req["selection"] as? String ?? "", str(sel, "clipId"),
      str(sel, "id"),
    ] where !key.isEmpty { selection.insert(key) }
    let ids = clips.map { str($0, "id") }
    let scope = str(req, "targetSourceAssetId")
    let mark = req["targetMarkRange"] as? Obj
    let kind: [String: UInt32] = ["video": 1, "audio": 2, "subtitle": 3, "voice": 4]
    let rows: [AntTargetClipV1] = clips.enumerated().map { (idx, c) in
      let t = Int64(num(c, "startMs"))
      let d = Int64(num(c, "durationMs"))
      let (end, overflow) = t.addingReportingOverflow(d)
      let track = str(c, "track")
      let off = (c["disabled"] as? Bool == true || c["enabled"] as? Bool == false)
      return AntTargetClipV1(
        start_ms: t, end_ms: overflow ? -1 : end, kind: kind[track] ?? 0,
        flags: (selection.contains(ids[idx]) ? 1 : 0) | (off ? 2 : 0)
          | (!scope.isEmpty && str(c, "assetId") == scope ? 4 : 0))
    }
    let unknown = !selection.isSubset(of: Set(ids))
    let ctx = AntTargetContextV1(
      playhead_ms: (req["playheadMs"] as? NSNumber)?.int64Value ?? -1,
      mark_start_ms: Int64(num(mark ?? [:], "startMs")),
      mark_end_ms: Int64(num(mark ?? [:], "endMs")),
      flags: (!scope.isEmpty ? 1 : 0) | (unknown ? 2 : 0) | (mark == nil ? 0 : 4), reserved: 0)
    let out = Array(prompt.utf8).withUnsafeBufferPointer { buf in
      rows.withUnsafeBufferPointer { r in
        antcut_resolve_target_v1(buf.baseAddress, buf.count, r.baseAddress, r.count, ctx)
      }
    }
    if out.tag == 0 { return nil }
    if out.tag == ANT_TARGET_PROJECT_MANAGER {
      // This is a management request. Never run the legacy clip parser for a missing project.
      let expected = prompt.contains("恢复") ? "restoreProject" : "trashProject"
      guard let cmd = protectedAssetCommand(prompt, req), str(cmd, "type") == expected,
        !str(cmd, "projectId").isEmpty else {return commandReply([], "没有找到对应项目。")}
      if expected == "trashProject", str(cmd,"projectId") != str(req["project"] as? Obj ?? [:],"id") {
        return commandReply([], "请选择目标项目。")
      }
      if expected == "restoreProject" {
        let records = (req["library"] as? Obj)?["trashedProjects"] as? [Obj] ?? []
        let suffix = String(prompt.dropFirst("从最近删除恢复".count))
          .trimmingCharacters(in: CharacterSet(charactersIn: " ：:「」『』“”《》\"。！!"))
        let names = records.filter { row in
          let name = str(row, "name")
          return !name.isEmpty && [name, "项目" + name, "草稿" + name].contains(suffix)
        }
        guard names.count == 1, str(names[0], "id") == str(cmd, "projectId")
        else {return commandReply([], "请选择目标项目。")}
      }
      return commandReply([cmd], expected == "restoreProject" ? "已生成恢复操作。" : "已生成移入最近删除操作。")
    }
    func refused(_ why: Int32) -> Obj {
      let msg: [Int32: String] = [
        2: "没有找到对应片段。", 3: "要修改哪个片段？", 4: "片段编号超出范围。", 5: "请指定单个片段。", 6: "未修改时间线。", 7: "片段信息无效。",
        8: "目标片段当前不可用。",
      ]
      var reply = commandReply([], msg[why] ?? "未修改时间线。")
      reply["targetResolution"] = ["version": 1, "code": why, "anchor": out.anchor]
      return reply
    }
    guard out.tag == 1, ids.allSatisfy({ !$0.isEmpty }), Set(ids).count == ids.count,
      clips.indices.contains(Int(out.index))
    else { return refused(out.tag == 1 ? 7 : out.tag) }
    let i = Int(out.index)
    let clip = clips[i]
    var context = req
    context["selectedClipId"] = ids[i]
    var actionText = prompt.replacingOccurrences(
      of: #"最后一[个段条]|末镜头|末段|(?:开头|结尾|末尾)(?:的)?(?=视频|镜头|画面)"#, with: "选中",
      options: .regularExpression)
    // Resolver only grants removal of an entire, single, unambiguous clip.
    if ["删除", "移除"].contains(where: prompt.contains) { actionText = "删除选中片段" }

    if ["静音", "音量"].contains(where: actionText.contains) {
      let asset = ((req["project"] as? Obj)?["assets"] as? [Obj] ?? []).first {
        str($0, "id") == str(clip, "assetId")
      }
      if !["video", "audio", "voice"].contains(str(clip, "track"))
        || clip["audioDetached"] as? Bool == true || str(asset ?? [:], "kind") == "image"
        || asset?["hasAudio"] as? Bool == false || asset?["sourceAvailable"] as? Bool == false
      {
        return refused(8)
      }
    }
    guard let command = localEdit(actionText, context, [clip]), str(command, "clipId") == ids[i]
    else { return refused(5) }
    var reply = commandReply([command], "本地助手已生成片段编辑操作。")
    reply["targetResolution"] = ["version": 1, "code": 1, "anchor": out.anchor, "clipId": ids[i]]
    return reply
  }
#endif
