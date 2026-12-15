import AVFoundation
import ImageIO
import Vision

private struct CaptionColor: Hashable {
  var r: Int
  var g: Int
  var b: Int
  var hex: String { String(format: "#%02x%02x%02x", r, g, b) }
  func distance(to other: Self) -> Int {
    max(abs(r - other.r), abs(g - other.g), abs(b - other.b))
  }
}

private struct CaptionPaletteEntry {
  var inside = 0
  var outside = 0
  var red = 0
  var green = 0
  var blue = 0
  var rgb: CaptionColor { CaptionColor(r: red / inside, g: green / inside, b: blue / inside) }
}

private struct CaptionInk {
  var fill: CaptionColor
  var stroke: CaptionColor?
  var strokePixels: Double
  var glyphHeight: Double? = nil
}

private struct CaptionObservation {
  var line: String
  var bounds: CGRect
  var sample: Int
  var confidence: Double
}

private func captionLane(_ a: CGRect, _ b: CGRect) -> Bool {
  abs(a.midY - b.midY) <= 0.036 && abs(a.height - b.height) <= max(0.012, min(a.height, b.height) * 0.42) &&
    min(abs(a.midX - b.midX), abs(a.minX - b.minX), abs(a.maxX - b.maxX)) <= 0.06
}

private func captionTextKey(_ line: String) -> [Character] {
  Array(line.precomposedStringWithCompatibilityMapping.lowercased().filter(\.isLetter).prefix(72))
}

private func sameCaptionText(_ a: [Character], _ b: [Character]) -> Bool {
  if a == b { return true }
  let tolerance = min(a.count, b.count) <= 4 ? 1 : min(2, min(a.count, b.count) / 6 + 1)
  guard abs(a.count - b.count) <= tolerance else { return false }
  var row = Array(0...b.count)
  for (i, letter) in a.enumerated() {
    var diagonal = row[0]
    row[0] = i + 1
    for (j, other) in b.enumerated() {
      let previous = row[j + 1]
      row[j + 1] = min(previous + 1, row[j] + 1, diagonal + (letter == other ? 0 : 1))
      diagonal = previous
    }
  }
  return (row.last ?? 0) <= tolerance
}

private func dialogueGroup(_ found: [CaptionObservation]) -> [CaptionObservation] {
  var candidates = [(score: Double, bounds: CGRect, lines: [CaptionObservation])]()
  for anchor in found {
    var perFrame = [Int: CaptionObservation]()
    for observation in found where captionLane(observation.bounds, anchor.bounds) {
      let known = perFrame[observation.sample].map { $0.bounds.width * $0.confidence } ?? 0
      if observation.bounds.width * observation.confidence > known {
        perFrame[observation.sample] = observation
      }
    }
    let lines = perFrame.values.sorted { $0.sample < $1.sample }
    guard lines.count >= 2 else { continue }
    var phrases = [(key: [Character], count: Int)]()
    for line in lines {
      let key = captionTextKey(line.line)
      guard key.count >= 2 else { continue }
      if let index = phrases.firstIndex(where: { sameCaptionText(key, $0.key) }) {
        phrases[index].count += 1
      } else {
        phrases.append((key, 1))
      }
    }
    let dominant = phrases.map(\.count).max() ?? 0
    guard phrases.count >= 2, lines.count <= 4 || dominant * 4 < lines.count * 3 else { continue }
    let middle = Double(lines.filter { abs($0.bounds.midX - 0.5) < 0.17 }.count)
    let confidence = lines.map(\.confidence).reduce(0, +) / Double(lines.count)
    let score = Double(lines.count) + Double(phrases.count) * 2 + middle * 0.65 + confidence
    candidates.append((score, anchor.bounds, lines))
  }
  guard let best = candidates.max(by: { $0.score < $1.score }) else { return [] }
  if candidates.contains(where: { !captionLane(best.bounds, $0.bounds) && $0.score >= best.score * 0.94 }) {
    return []
  }
  return best.lines
}

// Score colors concentrated around the OCR box against the surrounding pixels.
// Distinguish the stroke by its proximity to the fill, so a flat dark background
// is never sufficient evidence of a dark outline.
private func captionInk(_ image: CGImage, _ bounds: CGRect) -> CaptionInk? {
  let box = CGRect(x: bounds.minX * Double(image.width), y: (1 - bounds.maxY) * Double(image.height),
                   width: bounds.width * Double(image.width), height: bounds.height * Double(image.height))
  let bleed = max(4, box.height * 0.25)
  let region = box.insetBy(dx: -bleed * 2, dy: -bleed * 2).integral.intersection(
    CGRect(x: 0, y: 0, width: image.width, height: image.height))
  let width = Int(region.width), height = Int(region.height)
  guard width > 0, height > 0, let sample = image.cropping(to: region),
    let bitmap = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8,
      bytesPerRow: width * 4, space: CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB(),
      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue)
  else { return nil }
  bitmap.draw(sample, in: CGRect(x: 0, y: 0, width: width, height: height))
  guard let bytes = bitmap.data?.assumingMemoryBound(to: UInt8.self) else { return nil }
  let count = width * height
  let textRegion = box.insetBy(dx: -bleed, dy: -bleed)
  var palette = [Int: CaptionPaletteEntry]()
  var pixels = [CaptionColor]()
  pixels.reserveCapacity(count)
  var insideArea = 0
  for row in 0..<height {
    for col in 0..<width {
      let offset = (row * width + col) * 4
      let color = CaptionColor(r: Int(bytes[offset]), g: Int(bytes[offset + 1]), b: Int(bytes[offset + 2]))
      pixels.append(color)
      let key = (color.r >> 4) * 256 + (color.g >> 4) * 16 + (color.b >> 4)
      let inside = textRegion.contains(CGPoint(x: region.minX + Double(col), y: region.minY + Double(row)))
      if inside {
        insideArea += 1
        palette[key, default: CaptionPaletteEntry()].inside += 1
        palette[key, default: CaptionPaletteEntry()].red += color.r
        palette[key, default: CaptionPaletteEntry()].green += color.g
        palette[key, default: CaptionPaletteEntry()].blue += color.b
      } else {
        palette[key, default: CaptionPaletteEntry()].outside += 1
      }
    }
  }
  let ratio = Double(insideArea) / Double(max(1, count - insideArea))
  func support(_ entry: CaptionPaletteEntry) -> Double {
    Double(entry.inside) - Double(entry.outside) * ratio * 1.6
  }
  let candidates = palette.values.filter { support($0) >= max(12, Double(insideArea) * 0.004) }
    .sorted { support($0) == support($1) ? $0.rgb.hex < $1.rgb.hex : support($0) > support($1) }
  var colors = [CaptionColor]()
  for candidate in candidates where colors.allSatisfy({ $0.distance(to: candidate.rgb) > 32 }) {
    let color = candidate.rgb
    var estimate = (inside: 0, outside: 0)
    for (key, entry) in palette {
      let center = CaptionColor(r: (key >> 8) * 16 + 8, g: ((key >> 4) & 15) * 16 + 8, b: (key & 15) * 16 + 8)
      if color.distance(to: center) <= 30 {
        estimate.inside += entry.inside
        estimate.outside += entry.outside
      }
    }
    guard Double(estimate.outside) * ratio < Double(estimate.inside) * 0.50 else { continue }
    colors.append(color)
    if colors.count == 16 { break }
  }
  guard let leadingColor = colors.first else { return nil }
  let labels = pixels.map { pixel -> Int in
    var closest = -1, distance = 26
    for (index, color) in colors.enumerated() {
      let difference = pixel.distance(to: color)
      if difference < distance { closest = index; distance = difference }
    }
    return closest
  }

  // At the edge of a filled glyph, short rays mostly meet its outline.
  // At the edge of the outline, many rays instead meet the background.
  let rayLength = min(6, max(3, Int(box.height * 0.13)))
  let directions = [(1, 0), (-1, 0), (0, 1), (0, -1)]
  var boundaries = Array(repeating: 0, count: colors.count)
  var contacts = Array(repeating: Array(repeating: 0, count: colors.count), count: colors.count)
  for (index, label) in labels.enumerated() where label >= 0 {
    let x = index % width, y = index / width
    for (dx, dy) in directions {
      let nextX = x + dx, nextY = y + dy
      guard (0..<width).contains(nextX), (0..<height).contains(nextY),
            labels[nextY * width + nextX] != label else { continue }
      boundaries[label] += 1
      var seen = 0
      for step in 1...rayLength {
        let targetX = x + dx * step, targetY = y + dy * step
        guard (0..<width).contains(targetX), (0..<height).contains(targetY) else { break }
        let target = labels[targetY * width + targetX]
        if target == label { break }
        if target >= 0 {
          let bit = 1 << target
          if seen & bit == 0 { contacts[label][target] += 1 }
          seen |= bit
        }
      }
    }
  }

  var enclosed: (fill: Int, stroke: Int, score: Double)?
  for fill in colors.indices where boundaries[fill] >= 24 {
    for stroke in colors.indices where contacts[fill][stroke] >= 24 && colors[fill].distance(to: colors[stroke]) > 54 {
      let inward = Double(contacts[fill][stroke]) / Double(boundaries[fill])
      let outward = Double(contacts[stroke][fill]) / Double(max(1, boundaries[stroke]))
      guard inward >= 0.46, inward - outward >= 0.14 else { continue }
      let contrast = Double(colors[fill].distance(to: colors[stroke])) / 255
      let score = (inward - outward) * sqrt(Double(contacts[fill][stroke])) * contrast
      if score > (enclosed?.score ?? 0) { enclosed = (fill, stroke, score) }
    }
  }
  guard let enclosed else { return CaptionInk(fill: leadingColor, stroke: nil, strokePixels: 0) }

  func inkMetrics(fill: Int, stroke: Int) -> (strokeWidth: Double, glyphHeight: Double?) {
    let far = Double(width + height)
    var distances = labels.map { $0 == fill ? 0.0 : far }
    // Eight-neighbor distance transform measured in frame pixels.
    for y in 0..<height {
      for x in 0..<width {
        let i = y * width + x
        if x > 0 { distances[i] = min(distances[i], distances[i - 1] + 1) }
        if y > 0 {
          distances[i] = min(distances[i], distances[i - width] + 1)
          if x > 0 { distances[i] = min(distances[i], distances[i - width - 1] + 1.414) }
          if x + 1 < width { distances[i] = min(distances[i], distances[i - width + 1] + 1.414) }
        }
      }
    }
    for y in (0..<height).reversed() {
      for x in (0..<width).reversed() {
        let i = y * width + x
        if x + 1 < width { distances[i] = min(distances[i], distances[i + 1] + 1) }
        if y + 1 < height {
          distances[i] = min(distances[i], distances[i + width] + 1)
          if x > 0 { distances[i] = min(distances[i], distances[i + width - 1] + 1.414) }
          if x + 1 < width { distances[i] = min(distances[i], distances[i + width + 1] + 1.414) }
        }
      }
    }
    let limit = max(2, box.height * 0.24)
    var glyphRows = Array(repeating: 0, count: height)
    let nearby = distances.indices.compactMap { index -> Double? in
      if labels[index] == fill { glyphRows[index / width] += 1 }
      guard labels[index] == stroke, distances[index] <= limit else { return nil }
      return distances[index]
    }.sorted()
    let glyphPixels = glyphRows.reduce(0, +)
    // Keep sparse ascenders and descenders when most of a line is lowercase.
    // Discard just the outermost 1% at each edge to filter isolated compression noise.
    let trimming = max(1, glyphPixels / 100)
    func edge<T: Sequence>(_ rows: T) -> Int where T.Element == Int {
      var pixels = 0
      for (index, count) in rows.enumerated() {
        pixels += count
        if pixels >= trimming { return index }
      }
      return height
    }
    let glyphHeight = height - edge(glyphRows) - edge(glyphRows.reversed())
    return (nearby.isEmpty ? 0 : nearby[Int(Double(nearby.count - 1) * 0.85)],
            glyphHeight > 0 ? Double(glyphHeight) : nil)
  }
  let metrics = inkMetrics(fill: enclosed.fill, stroke: enclosed.stroke)
  return CaptionInk(fill: colors[enclosed.fill], stroke: colors[enclosed.stroke],
                    strokePixels: metrics.strokeWidth, glyphHeight: metrics.glyphHeight)
}

// Validate the cloud model's dialogue boxes against the supplied frame sequence,
// then measure the pixels in those boxes at the source aspect ratio.
func referenceCaptionLook(_ asset: AVURLAsset, pictures: [ReferencePicture], candidates: [Obj]) -> (style: Obj, lines: [String]) {
  guard let video = asset.tracks(withMediaType: .video).first else { return ([:], []) }
  let source = video.naturalSize.applying(video.preferredTransform)
  let sourceHeight = abs(source.height), shortEdge = min(abs(source.width), sourceHeight)
  guard shortEdge > 0 else { return ([:], []) }
  var found = [CaptionObservation]()
  var recognized = [Int: [VNRecognizedTextObservation]]()
  // Cloud coordinates can be in the wrong part of the frame. Match the
  // suggested line against the same sampled pixels before measuring ink.
  func locate(_ index: Int, _ line: String) -> CGRect? {
    if recognized[index] == nil {
      let request = VNRecognizeTextRequest()
      request.recognitionLevel = .accurate
      request.recognitionLanguages = ["zh-Hans", "en-US"]
      try? VNImageRequestHandler(data:pictures[index].bytes,options:[:]).perform([request])
      recognized[index] = request.results ?? []
    }
    let key = captionTextKey(line)
    let matches = (recognized[index] ?? []).filter { observation in
      guard let text = observation.topCandidates(1).first, text.confidence >= 0.4 else { return false }
      let actual = captionTextKey(text.string)
      return actual.count >= 2 && (key.count <= 3 ? key == actual : sameCaptionText(key,actual))
    }
    return matches.count == 1 ? matches[0].boundingBox : nil
  }
  for row in candidates.prefix(48) {
    guard let index = row["frame"] as? Int, pictures.indices.contains(index),
      ["dialogue", "narration"].contains(str(row, "role")), str(row, "direction") != "vertical",
      let box = row["box"] as? Obj, let left = box["left"] as? Double, let right = box["right"] as? Double,
      let top = box["top"] as? Double, let bottom = box["bottom"] as? Double,
      left >= 0, top >= 0, right <= 1, bottom <= 1, left < right, top < bottom else { continue }
    let line = String(str(row, "text").trimmingCharacters(in: .whitespacesAndNewlines).prefix(200))
    guard captionTextKey(line).count >= 2, let bounds = locate(index,line),
      bounds.height >= 0.009, bounds.height <= 0.18,
      bounds.width >= 0.055, bounds.width * abs(source.width) >= 1.7 * bounds.height * sourceHeight else { continue }
    found.append(CaptionObservation(line: line, bounds: bounds, sample: index, confidence: 1))
  }
  let group = dialogueGroup(found)
  guard !group.isEmpty else { return ([:], []) }
  var seen = Set<String>()
  let lines = group.map { $0.line }.filter { seen.insert($0).inserted }
  func median(_ values: [Double]) -> Double {
    let sorted = values.sorted()
    return (sorted[(sorted.count - 1) / 2] + sorted[sorted.count / 2]) / 2
  }
  let x = median(group.map { $0.bounds.midX })
  let y = 1 - median(group.map { $0.bounds.midY })
  // OCR bounds measure printed glyphs. An ordinary sans-serif cap/ascender is
  // roughly three quarters of the em; the inferred font size keeps that scale.
  let inkHeight = median(group.map { $0.bounds.height }) * sourceHeight
  var look: Obj = ["verticalAlign": y > 0.64 ? "bottom" : y < 0.36 ? "top" : "center",
                   "captionX": x, "captionY": y, "backplate": false]
  // The JPEGs sent to the model can blur thin strokes into the fill. Measure
  // at the same presentation time using source pixels when the frame is available.
  let reader = AVAssetImageGenerator(asset: asset)
  reader.appliesPreferredTrackTransform = true
  reader.maximumSize = CGSize(width: 1280, height: 1280)
  reader.requestedTimeToleranceBefore = .zero
  reader.requestedTimeToleranceAfter = .zero
  let measured = group.compactMap { sample -> (CaptionInk, Double)? in
    autoreleasepool {
      let picture = pictures[sample.sample]
      // atMs is rounded down when the observation is created.
      let time = CMTime(value: Int64(picture.atMs) * 2 + 1, timescale: 2000)
      var actual = CMTime.zero
      var frame = try? reader.copyCGImage(at: time, actualTime: &actual)
      if frame == nil || abs(actual.seconds * 1000 - Double(picture.atMs)) > 1 {
        frame = CGImageSourceCreateWithData(picture.bytes as CFData, nil).flatMap {
          CGImageSourceCreateImageAtIndex($0, 0, nil)
        }
      }
      guard let frame, let ink = captionInk(frame, sample.bounds) else { return nil }
      return (ink, sourceHeight / Double(frame.height))
    }
  }
  func stableColor(_ values: [CaptionColor]) -> CaptionColor? {
    guard !values.isEmpty else { return nil }
    let peers = values.map { color in values.filter { $0.distance(to: color) <= 28 } }
    guard let group = peers.max(by: { $0.count < $1.count }), group.count >= 2, group.count * 2 >= measured.count else { return nil }
    return CaptionColor(r: Int(median(group.map { Double($0.r) })),
                        g: Int(median(group.map { Double($0.g) })),
                        b: Int(median(group.map { Double($0.b) })))
  }
  let surroundedFills = measured.compactMap { $0.0.stroke == nil ? nil : $0.0.fill }
  if let color = stableColor(surroundedFills) ?? stableColor(measured.map { $0.0.fill }) { look["color"] = color.hex }
  var strokeWidth = 0.0
  if let color = stableColor(measured.compactMap { $0.0.stroke }) {
    let matches = measured.filter { ($0.0.stroke?.distance(to: color) ?? 255) <= 28 }
    let width = median(matches.map { $0.0.strokePixels * $0.1 })
    look["outlineEnabled"] = true
    look["outlineColor"] = color.hex
    look["outlineWidth"] = min(24, max(0.5, width))
    look["outlineWidthRatio"] = width / shortEdge
    strokeWidth = width
  } else if measured.count * 2 >= group.count && measured.allSatisfy({ $0.0.stroke == nil }) {
    look["outlineEnabled"] = false
  }
  let rawFontSize = max(inkHeight * 0.65, inkHeight - 2 * strokeWidth) / 0.74
  let glyphSizes = measured.compactMap { ink, scale in ink.glyphHeight.map { $0 * scale / 0.74 } }
  let fontSize = glyphSizes.count >= 2 ? min(rawFontSize, max(rawFontSize * 0.68, median(glyphSizes))) : rawFontSize
  look["fontSize"] = min(512, max(8, Int(fontSize.rounded())))
  look["fontSizeRatio"] = fontSize / shortEdge
  return (look, lines)
}
