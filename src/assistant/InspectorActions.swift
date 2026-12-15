import Foundation

func inspectorRange(_ command: String, _ field: String) -> ClosedRange<Double>? {
  if command == "addLibraryAudio" || command == "generateSound" {
    if field == "volumeDb" { return -60...6 }
    if field == "intensity" { return 0.1...1 }
  }
  if command == "addSticker" || command == "setSticker" || command == "createGraphic" {
    switch field {
    case "stickerX", "stickerY", "stickerOpacity", "stickerTextOpacity", "stickerBackgroundOpacity": return 0...1
    case "stickerMotion": return 0...6
    case "stickerMotionMs": return 100...3000
    case "stickerWidth": return 54...320
    case "stickerHeight": return 28...140
    case "stickerPadding": return 4...24
    case "stickerRadius": return 0...32
    case "stickerFontSize": return 10...48
    case "stickerScale": return 0.1...4
    case "stickerRotation": return -180...180
    default: return nil
    }
  }
  if command == "setAdjustments", (optionalEditorFields[command] ?? []).contains(field) {
    return ["sharpness", "vignette"].contains(field) ? 0...100 : -100...100
  }
  switch field {
  case "fontSize": return 8...512
  case "outlineWidth": return 0.5...24
  case "backplateOpacity": return 0...1
  case "letterSpacing", "lineSpacing": return 0...128
  case "scaleX", "scaleY": return 0.01...10
  case "positionX", "positionY": return -32768...32768
  case "rotation": return -360...360
  case "opacity": return 0...1
  case "volume": return 0...4
  case "speed": return 0.1...10
  case "volumeDb": return -60...12
  default: return nil
  }
}

let clipTimbres = [("原声", "original"), ("低沉", "deep"), ("花栗鼠", "chipmunk"), ("机器人", "robot")]
let clipAudioEffects = [("回声", "echo"), ("混响", "room"), ("电话音", "phone"), ("颤音", "tremolo"), ("水下", "underwater")]

func localAudioEffectEdit(_ text: String, _ clip: Obj) -> Obj? {
  guard ["audio", "voice", "video"].contains(str(clip, "track")), exactScript(text) == nil else { return nil }
  var edit: Obj = ["type": "setAudioEffects", "clipId": str(clip, "id")]
  let removal = #"取消|去掉|移除|删除|去除|清除|关闭|不要"#
  let adding = #"添加|加上|加入|加点|加|开启|使用|叠加|应用|设置|改成|切换"#
  var effects = clip["audioEffects"] as? [String] ?? []
  var addingEffects: Bool?
  for clause in text.components(separatedBy: CharacterSet(charactersIn: "，,；;。并和、及与")) {
    if clause.range(of: removal, options: .regularExpression) != nil {
      addingEffects = false
    } else if clause.range(of: adding, options: .regularExpression) != nil {
      addingEffects = true
    }
    let mentioned = clipAudioEffects.filter { clause.contains($0.0) }
    if let addingEffects, !mentioned.isEmpty {
      for (_, id) in mentioned {
        if addingEffects {
          if !effects.contains(id) { effects.append(id) }
        } else { effects.removeAll { $0 == id } }
      }
      edit["audioEffects"] = effects
    } else if mentioned.isEmpty, clause.range(of: "(?:" + removal + ")(?:全部|所有)?(?:声音效果|音效)", options: .regularExpression) != nil {
      effects.removeAll()
      edit["audioEffects"] = effects
    }
    for (word, id) in clipTimbres {
      if clause.range(of: #"(?:换|变|改|调|恢复|使用|设)(?:成|为|到|回|音色|声音|得|更)*"# + word, options: .regularExpression) != nil {
        edit["audioTimbre"] = id
      }
    }
  }
  return edit.count > 2 ? edit : nil
}

func localInspectorEdit(_ text: String, _ clip: Obj) -> Obj? {
  let id = str(clip, "id")
  let number = #"\s*(?:设为|调至|调到|设成|到|为)?\s*([+-]?\d+(?:\.\d+)?)"#
  func read(_ word: String, _ unit: String = "") -> Double? {
    extract(text, word + number + unit).flatMap(Double.init)
  }
  if str(clip, "track") == "subtitle" {
    var style: Obj = ["type": "subtitle", "clipId": id]
    if let size = read("字号"), (8...512).contains(size) { style["fontSize"] = size.rounded() }
    let colors = [("白色","#ffffff"), ("黄色","#ffdb69"), ("黑色","#000000"), ("红色","#ff3b30")]
    for clause in text.components(separatedBy: CharacterSet(charactersIn: "，,。；;、")) {
      let outline = clause.contains("描边")
      let plate = clause.contains("底板")
      let field = outline ? "outlineColor" : plate ? "backplateColor" : "color"
      if let color = extract(clause, #"(#[0-9a-fA-F]{6})"#) {
        style[field] = color
      } else if let color = colors.first(where: { clause.contains($0.0) }) {
        style[field] = color.1
      }
      let disabled = ["关闭", "取消", "去掉", "不要"].contains(where: clause.contains)
      if outline {
        style["outlineEnabled"] = !disabled
        if let size = extract(clause, #"(?:描边(?:宽度|粗细)?\s*(?:设为|调到|为|到)?\s*)(\d+(?:\.\d+)?)"#).flatMap(Double.init),
           (0.5...24).contains(size) { style["outlineWidth"] = size }
      }
      if plate {
        style["backplate"] = !disabled
        if let percent = extract(clause, #"不透明度\s*(?:设为|调到|为|到)?\s*(\d+(?:\.\d+)?)\s*[%％]"#).flatMap(Double.init),
           (0...100).contains(percent) { style["backplateOpacity"] = percent / 100 }
      }
    }
    for (word, anchor) in [("顶部","top"),("居中","center"),("底部","bottom")] where text.contains(word) {
      style["verticalAlign"] = anchor
    }
    if let family = extract(text, #"字体(?:改成|改为|设为|换成|用)\s*([^，。；、\n]+)"#) { style["fontFamily"] = family }
    for (word, key) in [("斜体","italic"),("下划线","underline")] where text.contains(word) {
      style[key] = !["取消","不要","关闭","去掉"].contains(where: text.contains)
    }
    for (word, key) in [("字间距","letterSpacing"),("行间距","lineSpacing")] {
      if let spacing = read(word), (0...128).contains(spacing) { style[key] = spacing.rounded() }
    }
    for (word, anchor) in [("左对齐","left"),("水平居中","center"),("右对齐","right")] where text.contains(word) {
      style["horizontalAlign"] = anchor
    }
    if text.contains("水平居中") && !text.contains("垂直居中") { style.removeValue(forKey:"verticalAlign") }
    if text.contains("粗体") || text.contains("加粗") { style["bold"] = !text.contains("取消") && !text.contains("不要") }
    return style.count > 2 ? style : nil
  }
  if let value = read("音量", #"\s*(?:dB|db|分贝)"#), (-60...12).contains(value) {
    return ["type": "volume", "clipId": id, "volumeDb": value]
  }
  if let value = read("变速", #"\s*(?:倍|x|×)"#) ?? read("速度", #"\s*(?:倍|x|×)"#),
    (0.1...10).contains(value), str(clip, "track") != "subtitle" {
    return ["type": "setSpeed", "clipId": id, "speed": value]
  }
  guard str(clip, "track") == "video" else { return nil }
  var transform: Obj = ["type": "setTransform", "clipId": id]
  if let percent = read("缩放", #"\s*[%％]"#), (1...1000).contains(percent) {
    transform["scaleX"] = percent / 100
    transform["scaleY"] = percent / 100
  }
  if let degrees = read("旋转"), (-360...360).contains(degrees) { transform["rotation"] = degrees }
  if text.contains("镜像") { transform["flipX"] = !text.contains("取消") }
  if transform.count > 2 { return transform }
  var adjustments: Obj = ["type": "setAdjustments", "clipId": id]
  for (name,key) in [("色温","temperature"),("色调","tint"),("高光","highlights"),("阴影","shadows"),
                     ("白色","whites"),("黑色","blacks"),("锐化","sharpness"),("暗角","vignette")] {
    if let value = read(name), inspectorRange("setAdjustments", key)?.contains(value) == true {
      adjustments[key] = value
    }
  }
  return adjustments.count > 2 ? adjustments : nil
}
