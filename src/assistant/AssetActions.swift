import Foundation

private func selectedAsset(_ request: Obj) -> String? {
  let project = request["project"] as? Obj ?? [:]
  let selected = str(request, "selectedClipId")
  guard !selected.isEmpty,
    let clip = (project["clips"] as? [Obj])?.first(where: { str($0, "id") == selected }),
    !str(clip, "assetId").isEmpty
  else { return nil }
  return str(clip, "assetId")
}

private func attachmentPaths(_ request: Obj) -> [String] {
  (request["attachments"] as? [Any] ?? []).compactMap {
    let path = ($0 as? String) ?? str($0 as? Obj ?? [:], "path")
    return path.isEmpty ? nil : path
  }
}

private func relinkPathAllowed(_ path: String, _ request: Obj) -> Bool {
  guard path.hasPrefix("/") else { return false }
  let target = url(path).standardizedFileURL.resolvingSymlinksInPath()
  guard (try? target.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile) == true
  else { return false }
  if attachmentPaths(request).contains(where: {
    url($0).standardizedFileURL.resolvingSymlinksInPath() == target
  }) {
    return true
  }
  let sources = (request["library"] as? Obj)?["sources"] as? [Obj] ?? []
  return sources.contains { source in
    guard source["explicitDirectory"] as? Bool == true else { return false }
    let path = str(source, "path")
    guard !path.isEmpty else { return false }
    let root = url(path).standardizedFileURL.resolvingSymlinksInPath().pathComponents
    let actual = target.pathComponents
    return actual.count > root.count && actual.starts(with: root)
  }
}

private func projectAction(_ prompt: String, _ r: Obj) -> Obj? {
  if ["不要", "别", "取消", "永久", "彻底", "清空", "能否", "如何", "怎么"].contains(where: prompt.contains) {
    return nil
  }
  let restore = prompt.contains("恢复") || prompt.contains("还原")
  if restore
    && ["音量", "颜色", "设置", "默认", "速度", "节奏", "预设", "滤镜", "字幕", "旁白"].contains(where: prompt.contains)
  {
    return nil
  }
  let trash =
    prompt.range(
      of: "(?:移.{0,6}|放.{0,5})(?:最近删除|回收站)|删除.{0,24}(?:项目|草稿)|(?:项目|草稿).{0,24}删除",
      options: .regularExpression) != nil
  guard restore || trash else { return nil }
  let library = r["library"] as? Obj ?? [:]
  let projects = library[restore ? "trashedProjects" : "projects"] as? [Obj] ?? []
  let current = r["project"] as? Obj ?? [:]
  let named = projects.filter { !str($0, "name").isEmpty && prompt.contains(str($0, "name")) }
  let attached = Set((r["attachments"] as? [Obj] ?? []).compactMap { $0["projectId"] as? String })
  let matches: [Obj]
  if !named.isEmpty {
    let maxLength = named.map { str($0, "name").count }.max()
    matches = named.filter { str($0, "name").count == maxLength }
  } else if !restore && ["当前项目", "当前草稿", "这个项目", "这个草稿", "本项目"].contains(where: prompt.contains),
    !str(current, "id").isEmpty
  {
    matches = [current]
  } else {
    guard ["项目", "草稿", "最近删除", "回收站"].contains(where: prompt.contains) else { return nil }
    matches = projects.filter { attached.contains(str($0, "id")) }
  }
  guard matches.count == 1 else { return nil }
  return ["type": restore ? "restoreProject" : "trashProject", "projectId": str(matches[0], "id")]
}

func protectedAssetCommand(_ p: String, _ r: Obj) -> Obj? {
  if let project = projectAction(p, r) { return project }
  guard !["不要", "取消", "别"].contains(where: p.contains), let id = selectedAsset(r) else {
    return nil
  }
  if p.contains("代理"), !["关闭", "移除", "取消", "不要", "删除", "别"].contains(where: p.contains),
    ["生成", "创建", "制作", "做", "建立"].contains(where: p.contains)
  {
    return ["type": "makeProxy", "assetId": id]
  }
  guard ["重定位", "重关联", "重新关联", "重新定位", "重新链接", "重新连接", "重新绑定"].contains(where: p.contains) else {
    return nil
  }
  let files = attachmentPaths(r).filter { relinkPathAllowed($0, r) }
  let typed = extract(p, #"((?:/|~/)[^「」“”"，。]+)"#).map {
    NSString(string: $0).expandingTildeInPath
  }
  let path =
    typed
    ?? (files.count == 1 ? files[0] : files.first(where: { p.contains(url($0).lastPathComponent) }))
  guard let path, relinkPathAllowed(path, r) else { return nil }
  return ["type": "relinkAsset", "assetId": id, "path": path]
}

func checkProtectedAction(_ c: Obj, _ r: Obj) throws {
  switch str(c, "type") {
  case "makeProxy", "relinkAsset":
    guard selectedAsset(r) == str(c, "assetId") else { throw Failure("只可处理发消息时所选片段的素材") }
    if str(c, "type") == "relinkAsset", !relinkPathAllowed(str(c, "path"), r) {
      throw Failure("重关联文件应来自本条附件或素材目录")
    }
  case "trashProject", "restoreProject":
    let clauses = str(r, "prompt").components(separatedBy: CharacterSet(charactersIn: "，,；;\n"))
    guard
      clauses.compactMap({ projectAction($0, r) }).contains(where: {
        str($0, "type") == str(c, "type") && str($0, "projectId") == str(c, "projectId")
      })
    else { throw Failure("请在本条消息明确指定要移入最近删除或恢复的项目") }
  default: break
  }
}
