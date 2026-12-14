// Source-only isolated worker response codec. Not registered in dispatcher.
// Host retains independent scope/evidence/owner/native receipt validation.
import Foundation
import CoreFoundation

enum RecognizedCreativeCodec {
    typealias Row = [String: Any]
    static func keys(_ v: Row, _ required: Set<String>, _ optional: Set<String> = []) -> Bool {
        required.isSubset(of: Set(v.keys)) && Set(v.keys).isSubset(of: required.union(optional))
    }
    static func integer(_ v: Any?, _ cap: Int) -> Int? {
        guard let n = v as? NSNumber, CFGetTypeID(n) != CFBooleanGetTypeID(),
            n.doubleValue.isFinite, n.doubleValue.rounded(.towardZero) == n.doubleValue,
            n.doubleValue >= 0, n.doubleValue <= Double(cap) else { return nil }
        return n.intValue
    }
    static func opaque(_ v: Any?) -> String? {
        guard let s = v as? String, !s.isEmpty, s.utf8.count <= 128,
              s.range(of: "^[A-Za-z0-9_-]+$", options: .regularExpression) != nil else { return nil }
        return s
    }
    static func nonce(_ v: Any?) -> String? {
        guard let s = v as? String, s.range(of: "^d[0-9a-f]{32}$", options: .regularExpression) != nil else { return nil }
        return s
    }
    static func uses(_ v: Any?, required: Bool) -> Bool {
        guard let rows = v as? [Row], rows.count <= 16, !required || !rows.isEmpty else { return false }
        var seen = Set<String>()
        for row in rows {
            guard keys(row, ["kind","ordinal"]), let kind = row["kind"] as? String,
                  ["frame","speech"].contains(kind), let ordinal = integer(row["ordinal"], 4095),
                  seen.insert("\(kind):\(ordinal)").inserted else { return false }
        }
        return true
    }
    static func requestBrief(_ brief: Row, _ hard: Row) -> Bool {
        func bounded(_ row: Row, _ lo: String, _ hi: String, _ max: Int, _ min: Int, approximate: Bool=false) -> Bool {
            guard keys(row,[lo,hi],approximate ? ["approximate"] : []),
                  let a=integer(row[lo],max),let b=integer(row[hi],max),a>=min,b>=a else{return false}
            if let v=row["approximate"] {guard let n=v as? NSNumber,CFGetTypeID(n)==CFBooleanGetTypeID() else{return false}}
            return true
        }
        func txt(_ v: Any?) -> Bool { guard let s=v as? String,!s.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty,s.utf16.count<=1024 else{return false};return true }
        guard keys(brief,["version","goal","slots","before"]),integer(brief["version"],1)==1,txt(brief["goal"]),
              let slots=brief["slots"] as? [Row],slots.count<=8,let edges=brief["before"] as? [Row],edges.count<=56,
              keys(hard,["noExport"],["totalDuration","shotCount","shotDuration","sourceDuration","coverage","perSourceCount","importedSourceCount","headTrim","orderPolicy","noAdditions","requiredSources","sourceOrder","relativeSources"]),
              let ex=hard["noExport"] as? NSNumber,CFGetTypeID(ex)==CFBooleanGetTypeID(),ex.boolValue else{return false}
        var ids=Set<String>()
        for slot in slots {
            guard keys(slot,["slot","predicate","duration"]),let id=opaque(slot["slot"]),ids.insert(id).inserted,
                  txt(slot["predicate"]),let d=slot["duration"] as? Row,bounded(d,"min","max",30000,250) else{return false}
        }
        var pairs=Set<String>()
        for edge in edges {
            guard keys(edge,["before","after"]),let a=opaque(edge["before"]),let b=opaque(edge["after"]),
                  a != b,ids.contains(a),ids.contains(b),pairs.insert(a+":"+b).inserted else{return false}
        }
        for k in ["totalDuration","shotDuration","sourceDuration"] where hard[k] != nil {
            guard let d=hard[k] as? Row,bounded(d,"minMs","maxMs",k=="totalDuration" ? 120000:30000,250,approximate:true) else{return false}
        }
        for k in ["shotCount","perSourceCount"] where hard[k] != nil {
            guard let d=hard[k] as? Row,bounded(d,"min","max",8,1) else{return false}
        }
        if let v=hard["headTrim"] {guard let n=integer(v,30000),n>=250 else{return false}}
        if let v=hard["importedSourceCount"] {guard let n=integer(v,8),n>=1 else{return false}}
        if let v=hard["coverage"] {guard let t=v as? String,["each","oneEach"].contains(t) else{return false}}
        if let v=hard["orderPolicy"] {guard let t=v as? String,["imported","collection"].contains(t) else{return false}}
        if let v=hard["noAdditions"] {
            guard let a=v as? [String],Set(a).count==a.count,Set(a).isSubset(of:["forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"]) else{return false}
        }
        return true
    }
    static func sourceBindings(_ hard: Row, aliases: Set<String>) -> Bool {
        if let n=hard["importedSourceCount"],integer(n,8) != aliases.count{return false}
        for k in ["requiredSources","sourceOrder","relativeSources"] where hard[k] != nil {
            guard let a=hard[k] as? [String],!a.isEmpty,Set(a).count==a.count,Set(a).isSubset(of:aliases) else{return false}
            if k != "relativeSources" && Set(a) != aliases{return false}
        }
        return (hard["coverage"] == nil)==(hard["requiredSources"] == nil) &&
               (hard["orderPolicy"] == nil)==(hard["sourceOrder"] == nil)
    }
    // Caller MUST first use the existing duplicate-key/size/depth checked
    // suPlanObject parser on raw bytes, never plain JSONSerialization.
    static func validate(_ root: Row, expectedNonce: String, review: Bool) -> Row? {
        guard integer(root["version"],1) == 1, nonce(expectedNonce) != nil else { return nil }
        if review {
            guard keys(root, ["version","review","goal","clips"]), nonce(root["review"]) == expectedNonce,
                  let goal = root["goal"] as? String, ["supported","uncertain","contradicted"].contains(goal),
                  let clips = root["clips"] as? [Row], !clips.isEmpty, clips.count <= 8 else { return nil }
            var seen = Set<String>()
            for row in clips {
                guard keys(row,["clip","verdict","evidenceUses"]), let clip=opaque(row["clip"]),
                      seen.insert(clip).inserted, let state=row["verdict"] as? String,
                      ["supported","uncertain","contradicted"].contains(state),
                      uses(row["evidenceUses"],required:state != "uncertain") else { return nil }
            }
        } else {
            guard keys(root, ["version","dispatch","segments"]), nonce(root["dispatch"]) == expectedNonce,
                  let rows = root["segments"] as? [Row], !rows.isEmpty, rows.count <= 8 else { return nil }
            var total=0
            for row in rows {
                guard keys(row, ["sourceAlias","inMs","durationMs","evidenceUses"], ["slot"]),
                      opaque(row["sourceAlias"]) != nil, row["slot"] == nil || opaque(row["slot"]) != nil,
                      let a=integer(row["inMs"],604800000),let n=integer(row["durationMs"],30000),
                      n>=250,a<=604800000-n,total<=120000-n,uses(row["evidenceUses"],required:true) else { return nil }
                total += n
            }
        }
        return root
    }
}
