import AVFoundation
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
  let candidates = palette.values.filter { support($0) >= max(12, Double(insideArea) * 0.012) }
    .sorted { support($0) == support($1) ? $0.rgb.hex < $1.rgb.hex : support($0) > support($1) }
  let backdrop = palette.filter { $0.value.outside > 0 }
    .sorted { $0.value.outside > $1.value.outside }.prefix(5).map { $0.key }
  func edgeContact(_ color: CaptionColor) -> Double {
    guard !backdrop.isEmpty else { return 0 }
    let neighbors = [(3, 0), (-3, 0), (0, 3), (0, -3)]
    var matching = 0
    var edge = 0
    for i in pixels.indices where pixels[i].distance(to: color) <= 25 {
      let x = i % width, y = i / width
      matching += 1
      if neighbors.contains(where: { dx, dy in
        guard (0..<width).contains(x + dx), (0..<height).contains(y + dy) else { return false }
        let nearby = pixels[(y + dy) * width + x + dx]
        let key = (nearby.r >> 4) * 256 + (nearby.g >> 4) * 16 + (nearby.b >> 4)
        return backdrop.contains(key)
      }) { edge += 1 }
    }
    return Double(edge) / Double(max(1, matching))
  }
  // Fill usually has more solid interior pixels. A thick stroke can dominate the
  // histogram, so also check which candidate is enclosed by the other color.
  guard let first = candidates.first else { return nil }
  func strokeAgainst(_ fill: CaptionColor) -> (CaptionColor, Double)? {
    let far = Double(width + height)
    var distances = pixels.map { $0.distance(to: fill) <= 24 ? 0.0 : far }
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
    let maxWidth = max(2, box.height * 0.22)
    var best: (CaptionColor, [Double])?
    for sample in candidates.prefix(16) where sample.rgb.distance(to: fill) > 54 {
      let color = sample.rgb
      var close = [Double](), total = 0
      for i in pixels.indices where pixels[i].distance(to: color) <= 23 {
        total += 1
        if distances[i] > 0, distances[i] <= maxWidth { close.append(distances[i]) }
      }
      if close.count < 14 || Double(close.count) < Double(total) * 0.6 { continue }
      if close.count > (best?.1.count ?? 0) { best = (color, close) }
    }
    guard let (stroke, distances) = best else { return nil }
    let sorted = distances.sorted()
    return (stroke, sorted[Int(Double(sorted.count - 1) * 0.85)])
  }
  var fill = first.rgb
  var stroke = strokeAgainst(fill)
  if let border = stroke,
    let reversed = strokeAgainst(border.0), reversed.0.distance(to: fill) < 34,
    edgeContact(fill) > edgeContact(border.0) + 0.08 {
    // A thick border can top the histogram. The outside color should touch
    // the surrounding frame more often than the enclosed fill.
    fill = border.0
    stroke = reversed
  }
  return CaptionInk(fill: fill, stroke: stroke?.0, strokePixels: stroke?.1 ?? 0)
}

func referenceCaptionLook(_ asset: AVURLAsset) -> (style: Obj, lines: [String]) {
  let length = CMTimeGetSeconds(asset.duration)
  guard length.isFinite, length >= 0.5, let video = asset.tracks(withMediaType: .video).first else { return ([:], []) }
  let source = video.naturalSize.applying(video.preferredTransform)
  let sourceHeight = abs(source.height), shortEdge = min(abs(source.width), sourceHeight)
  guard shortEdge > 0 else { return ([:], []) }
  let frames = AVAssetImageGenerator(asset: asset)
  frames.appliesPreferredTrackTransform = true
  frames.maximumSize = CGSize(width: 1280, height: 1280)
  frames.requestedTimeToleranceBefore = CMTime(value: 1, timescale: 10)
  frames.requestedTimeToleranceAfter = CMTime(value: 1, timescale: 10)
  let count = min(20, max(5, Int(min(length, 40) / 1.3)))
  struct Observation {
    var line: String
    var bounds: CGRect
    var sample: Int
  }
  var found = [Observation]()
  var samples = [Int: CGImage]()
  for i in 0..<count {
    let at = CMTime(seconds: length * (Double(i) + 0.5) / Double(count), preferredTimescale: 600)
    guard let frame = try? frames.copyCGImage(at: at, actualTime: nil) else { continue }
    let request = VNRecognizeTextRequest()
    request.recognitionLevel = .fast
    request.recognitionLanguages = ["en-US", "zh-Hans"]
    guard (try? VNImageRequestHandler(cgImage: frame).perform([request])) != nil else { continue }
    for line in request.results ?? [] {
      guard let candidate = line.topCandidates(1).first, candidate.confidence >= 0.4,
        candidate.string.filter({ $0.isLetter || $0.isNumber }).count >= 2,
        line.boundingBox.height >= 0.009, line.boundingBox.height <= 0.24
      else { continue }
      found.append(Observation(line: candidate.string, bounds: line.boundingBox, sample: i))
      samples[i] = frame
    }
  }
  var group = [Observation]()
  var rank = 0.0
  for item in found {
    var perFrame = [Int: Observation]()
    for observation in found where abs(observation.bounds.midY - item.bounds.midY) <= 0.035 &&
      abs(observation.bounds.height - item.bounds.height) <= 0.03 &&
      min(abs(observation.bounds.midX - item.bounds.midX), abs(observation.bounds.minX - item.bounds.minX),
          abs(observation.bounds.maxX - item.bounds.maxX)) <= 0.055 {
      if observation.bounds.width > (perFrame[observation.sample]?.bounds.width ?? 0) {
        perFrame[observation.sample] = observation
      }
    }
    let lines = Array(perFrame.values)
    let variants = Set(lines.map { $0.line }).count
    guard lines.count >= 2, variants >= 2 else { continue }
    let score = Double(lines.count) + Double(variants) + lines.map { $0.bounds.width }.reduce(0, +) / Double(lines.count)
    if score > rank { group = lines.sorted { $0.sample < $1.sample }; rank = score }
  }
  var seen = Set<String>()
  let lines = (group.isEmpty ? found : group).map { $0.line }.filter { seen.insert($0).inserted }
  guard !group.isEmpty else { return ([:], lines) }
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
  let measured = group.compactMap { sample -> (CaptionInk, Double)? in
    guard let frame = samples[sample.sample], let ink = captionInk(frame, sample.bounds) else { return nil }
    return (ink, sourceHeight / Double(frame.height))
  }
  func stableColor(_ values: [CaptionColor]) -> CaptionColor? {
    guard !values.isEmpty else { return nil }
    let peers = values.map { color in values.filter { $0.distance(to: color) <= 28 } }
    guard let group = peers.max(by: { $0.count < $1.count }), group.count * 2 >= max(2, measured.count) else { return nil }
    return CaptionColor(r: Int(median(group.map { Double($0.r) })),
                        g: Int(median(group.map { Double($0.g) })),
                        b: Int(median(group.map { Double($0.b) })))
  }
  if let color = stableColor(measured.map { $0.0.fill }) { look["color"] = color.hex }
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
  let fontSize = max(inkHeight * 0.65, inkHeight - 2 * strokeWidth) / 0.74
  look["fontSize"] = min(512, max(8, Int(fontSize.rounded())))
  look["fontSizeRatio"] = fontSize / shortEdge
  return (look, lines)
}
