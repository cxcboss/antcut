import Foundation
import AVFoundation

// Only sample inside the selected intervals. In particular, a gap between
// user-selected ranges is never measured as a long pause or a hard cut.
func distributedSamples<T>(_ list: [T], limit: Int) -> [T] {
  guard list.count > limit else { return list }
  if limit <= 1 { return Array(list.prefix(max(0, limit))) }
  return (0..<limit).map { list[$0 * (list.count - 1) / (limit - 1)] }
}

func referenceRhythm(_ file: URL, ranges: [Range<Int>], cues: [Obj], visual: Bool) -> Obj {
  let length = ranges.reduce(0) { $0 + $1.count }
  var result: Obj = ["sourceMs": length]
  let timed = cues.filter { num($0,"endMs") > num($0,"startMs") }
  if timed.count >= 3 {
    let durations = timed.map { num($0,"endMs") - num($0,"startMs") }.sorted()
    let characters = timed.map { str($0,"text").filter { $0.isLetter || $0.isNumber }.count }.sorted()
    result["medianCueMs"] = durations[durations.count/2]
    result["medianCueChars"] = characters[characters.count/2]
    result["cueCount"] = timed.count
  }
  guard visual, length > 0 else { return result }
  var scans = [Range<Int>]()
  for range in ranges {
    for t in stride(from:range.lowerBound,to:range.upperBound,by:120000) {
      scans.append(t..<min(t+120000,range.upperBound))
    }
  }
  var gaps = [Int](), changes = 0, scanned = 0
  for span in distributedSamples(scans,limit:12) {
    let args = ["-nostdin","-v","error","-threads","2","-ss",String(Double(span.lowerBound)/1000),
                "-i",file.path,"-t",String(Double(span.count)/1000),"-an","-sn","-dn",
                "-vf","trim=duration=\(Double(span.count)/1000),fps=10,scale=128:72,scdet=t=7,metadata=mode=print:key=lavfi.scd.time:file=-",
                "-f","null","-"]
    guard let bytes = try? run("ffmpeg",args,supervise:true) else { continue }
    var last: Int?
    for line in String(decoding:bytes,as:UTF8.self).split(separator:"\n") where line.hasPrefix("lavfi.scd.time=") {
      guard let seconds = Double(line.dropFirst("lavfi.scd.time=".count)), seconds.isFinite,
        seconds > 0.2, seconds*1000 < Double(span.count) else {continue}
      let t = Int(seconds*1000)
      if let last {
        if t-last < 400 { continue }
        gaps.append(t-last)
      }
      last = t
      changes += 1
    }
    scanned += span.count
  }
  result["visualScanMs"] = scanned
  if scanned > 0 {
    result["strongChanges"] = changes
    if gaps.count >= 3 {
      gaps.sort()
      result["medianChangeMs"] = gaps[gaps.count/2]
    }
  }
  return result
}
