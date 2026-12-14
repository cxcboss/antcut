//! Versioned shadow preflight for a *bounded subset* of existing AntCut edits.
//! Host controls guard, document, cancellation, journal and artifact evidence.
//! A planner can only propose Intent. Nothing here writes files or a database,
//! authenticates users, understands Chinese, calls a model or publishes media.
pub mod abi;
pub mod protocol;
mod canonical;
mod bin_geometry;
pub mod indexed;
pub mod indexed_abi;
pub mod timing_proof;

use serde::{Deserialize, Serialize};
use serde_json::{json, Map, Value};
use std::collections::{BTreeMap, BTreeSet};

pub const VERSION: u32 = 1;
const MAX_MS: i64 = i32::MAX as i64;
const MAX_OBJECTS: usize = 10_000;
const MAX_STEPS: usize = 120;
type Obj = Map<String, Value>;
type Res<T> = Result<T, Failure>;

fn distinct<'de, D, T>(de: D) -> Result<BTreeSet<T>, D::Error>
where
    D: serde::Deserializer<'de>,
    T: Deserialize<'de> + Ord,
{
    let vec = Vec::<T>::deserialize(de)?;
    let mut set = BTreeSet::new();
    for value in vec {
        if !set.insert(value) {
            return Err(serde::de::Error::custom("duplicate set entry"));
        }
    }
    Ok(set)
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Failure {
    Schema,
    Size,
    InvalidDocument,
    Binding,
    Stale,
    Cancelled,
    NoAuthority,
    OutsideScope,
    Protected,
    Unsupported,
    InvalidRange,
    AmbiguousTarget,
    InvalidParameter,
    Postcondition,
    UnprovenNoop,
    UncertainJournal,
    UnexpectedAfter,
    InvalidArtifact,
    UnverifiedFact,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Kind {
    Query,
    Edit,
    Export,
    EditAndExport,
    Clarify,
    Blocked,
}
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Track {
    Video,
    Audio,
    Voice,
    Subtitle,
    Sticker,
}
impl Track {
    fn text(self) -> &'static str {
        match self {
            Self::Video => "video",
            Self::Audio => "audio",
            Self::Voice => "voice",
            Self::Subtitle => "subtitle",
            Self::Sticker => "sticker",
        }
    }
}
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Capability {
    Trim,
    Remove,
    Volume,
    Fade,
    CaptionText,
    TrackEnabled,
    AssemblePrimary,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Binding {
    pub project_id: String,
    pub revision: i64,
    pub turn_id: String,
}

#[derive(Debug, Clone, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Lane {
    pub track: Track,
    pub lane: String,
}

/// User constraints, extracted by *trusted* UI/host with appropriate evidence.
/// A whole clip/field/lane may be protected; missing differs from null.
#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Preserve {
    #[serde(deserialize_with = "distinct")]
    pub clips: BTreeSet<String>,
    pub fields: BTreeMap<String, BTreeSet<String>>,
    #[serde(deserialize_with = "distinct")]
    pub project_fields: BTreeSet<String>,
    #[serde(deserialize_with = "distinct")]
    pub lanes: BTreeSet<Lane>,
    pub source_spans: Vec<SourceSpan>,
}
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SourceSpan {
    pub clip_id: String,
    pub asset_id: String,
    pub in_ms: i64,
    pub out_ms: i64,
}

/// A number/fact/caption correction needs independent host evidence. A model
/// or its transcript cannot make this evidence authoritative just by asserting
/// it. Host verifies the source bytes/speech externally when using VerifiedSource.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "origin", rename_all = "snake_case", deny_unknown_fields)]
pub enum TextProvenance {
    UserSupplied,
    VerifiedSource { source: SourceSpan, sha256: String },
    UnverifiedAsr,
}
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct CaptionEvidence {
    pub exact_text: String,
    pub provenance: TextProvenance,
}

/// Verified exact facts/clip properties. Subjective goals remain in objective
/// text and need separate human/media judging; they cannot make a no-op valid.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", deny_unknown_fields)]
pub enum Condition {
    ClipFields {
        clip_id: String,
        fields: BTreeMap<String, Value>,
    },
    ClipAbsent {
        clip_id: String,
    },
    FilmDuration {
        min_ms: i64,
        max_ms: i64,
    },
    PrimaryOrder {
        clip_ids: Vec<String>,
    },
    PrimaryContinuous,
    PrimaryCuts {
        at_ms: Vec<i64>,
        tolerance_ms: i64,
    },
    RetainSource {
        span: SourceSpan,
    },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ExportTicket {
    pub ticket_id: String,
    // Host assigns output destination; a planner never supplies a path.
    pub format: Format,
}
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Format {
    Mp4,
}
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Guard {
    pub schema_version: u32,
    pub binding: Binding,
    pub snapshot_hash: String,
    pub authorized_kind: Kind,
    #[serde(deserialize_with = "distinct")]
    pub selected_ids: BTreeSet<String>,
    pub playhead_ms: i64,
    #[serde(deserialize_with = "distinct")]
    pub allowed_clips: BTreeSet<String>,
    #[serde(deserialize_with = "distinct")]
    pub allowed_assets: BTreeSet<String>,
    #[serde(deserialize_with = "distinct")]
    pub allowed_lanes: BTreeSet<Lane>,
    #[serde(deserialize_with = "distinct")]
    pub allowed_ops: BTreeSet<Capability>,
    pub preserve: Preserve,
    pub required_conditions: Vec<Condition>,
    pub caption_evidence: BTreeMap<String, CaptionEvidence>,
    pub allow_proven_noop: bool,
    pub export: Option<ExportTicket>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Segment {
    pub clip_id: String,
    pub asset_id: String,
    pub in_ms: i64,
    pub duration_ms: i64,
}
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case", deny_unknown_fields)]
pub enum Command {
    Trim {
        clip_id: String,
        in_ms: i64,
        duration_ms: i64,
    },
    Remove {
        clip_id: String,
    },
    Volume {
        clip_id: String,
        gain: f64,
    },
    Fade {
        clip_id: String,
        fade_in_ms: i64,
        fade_out_ms: i64,
    },
    CaptionText {
        clip_id: String,
        text: String,
    },
    TrackEnabled {
        lane: Lane,
        enabled: bool,
    },
    AssemblePrimary {
        segments: Vec<Segment>,
    },
}
impl Command {
    fn capability(&self) -> Capability {
        match self {
            Self::Trim { .. } => Capability::Trim,
            Self::Remove { .. } => Capability::Remove,
            Self::Volume { .. } => Capability::Volume,
            Self::Fade { .. } => Capability::Fade,
            Self::CaptionText { .. } => Capability::CaptionText,
            Self::TrackEnabled { .. } => Capability::TrackEnabled,
            Self::AssemblePrimary { .. } => Capability::AssemblePrimary,
        }
    }
}
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Intent {
    pub schema_version: u32,
    pub binding: Binding,
    pub kind: Kind,
    pub objective: String,
    // The exact touch-set, checked against the actual simulator delta *and* guard.
    #[serde(deserialize_with = "distinct")]
    pub target_ids: BTreeSet<String>,
    pub commands: Vec<Command>,
    pub postconditions: Vec<Condition>,
    pub export_ticket_id: Option<String>,
    pub clarification: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Disposition {
    ReadOnly,
    NeedsClarification,
    Blocked,
    AlreadySatisfied,
    Proposed,
}
#[derive(Debug, Clone, Serialize)]
pub struct Step {
    pub step_id: String,
    pub native_command: Value,
    pub before_revision: i64,
    pub after_revision: i64,
    pub before_hash: String,
    pub after_hash: String,
    pub changed_ids: BTreeSet<String>,
    // Retained internally for deterministic shadow comparison.
    // Digest binds the exact proposed document including unknown JSON fields.
}
#[derive(Debug, Clone, Serialize)]
pub struct Validated {
    pub binding: Binding,
    pub plan_hash: String,
    pub disposition: Disposition,
    pub initial_hash: String,
    pub steps: Vec<Step>,
    pub final_revision: i64,
    pub final_hash: String,
    pub export_ticket_id: Option<String>,
    pub planned_document: Value,
    pub clarification: Option<String>,
}

fn object(v: &Value) -> Res<&Obj> {
    v.as_object().ok_or(Failure::InvalidDocument)
}
fn text<'a>(o: &'a Obj, k: &str) -> Res<&'a str> {
    o.get(k)
        .and_then(Value::as_str)
        .ok_or(Failure::InvalidDocument)
}
fn int(o: &Obj, k: &str) -> Res<i64> {
    o.get(k)
        .and_then(Value::as_i64)
        .ok_or(Failure::InvalidDocument)
}
fn optional_int(o: &Obj, k: &str, default: i64) -> Res<i64> {
    match o.get(k) {
        Some(v) => v.as_i64().ok_or(Failure::InvalidDocument),
        None => Ok(default),
    }
}
fn optional_num(o: &Obj, k: &str, default: f64) -> Res<f64> {
    match o.get(k) {
        Some(v) => v
            .as_f64()
            .filter(|x| x.is_finite())
            .ok_or(Failure::InvalidDocument),
        None => Ok(default),
    }
}
fn optional_bool(o: &Obj, k: &str, default: bool) -> Res<bool> {
    match o.get(k) {
        Some(v) => v.as_bool().ok_or(Failure::InvalidDocument),
        None => Ok(default),
    }
}
fn id_ok(x: &str) -> bool {
    !x.is_empty() && x.len() <= 256 && !x.chars().any(char::is_control)
}
fn ms(x: i64) -> Res<i64> {
    if (0..=MAX_MS).contains(&x) {
        Ok(x)
    } else {
        Err(Failure::InvalidRange)
    }
}
fn span(start: i64, duration: i64) -> Res<i64> {
    if duration <= 0 {
        return Err(Failure::InvalidRange);
    };
    ms(start)?;
    ms(duration)?;
    ms(start.checked_add(duration).ok_or(Failure::InvalidRange)?)
}
fn lane(o: &Obj) -> Res<Lane> {
    let track = match text(o, "track")? {
        "video" => Track::Video,
        "audio" => Track::Audio,
        "voice" => Track::Voice,
        "subtitle" => Track::Subtitle,
        "sticker" => Track::Sticker,
        _ => return Err(Failure::Unsupported),
    };
    let lane = match o.get("videoLane") {
        None | Some(Value::Null) => String::new(),
        Some(v) => v.as_str().ok_or(Failure::InvalidDocument)?.to_string(),
    };
    if !lane.is_empty() && !id_ok(&lane) {
        return Err(Failure::InvalidDocument);
    }
    Ok(Lane { track, lane })
}
fn clip_index(d: &Value, id: &str) -> Res<usize> {
    clips(d)?
        .iter()
        .position(|v| v.get("id").and_then(Value::as_str) == Some(id))
        .ok_or(Failure::AmbiguousTarget)
}
fn find_clip<'a>(d: &'a Value, id: &str) -> Res<&'a Obj> {
    object(&clips(d)?[clip_index(d, id)?])
}
fn clips(d: &Value) -> Res<&Vec<Value>> {
    d.get("clips")
        .and_then(Value::as_array)
        .ok_or(Failure::InvalidDocument)
}
fn assets(d: &Value) -> Res<&Vec<Value>> {
    d.get("assets")
        .and_then(Value::as_array)
        .ok_or(Failure::InvalidDocument)
}
fn find_asset<'a>(d: &'a Value, id: &str) -> Res<&'a Obj> {
    assets(d)?
        .iter()
        .find_map(|v| {
            v.as_object()
                .filter(|o| o.get("id").and_then(Value::as_str) == Some(id))
        })
        .ok_or(Failure::AmbiguousTarget)
}
fn enabled(o: &Obj) -> Res<bool> {
    Ok(!optional_bool(o, "disabled", false)? && optional_num(o, "opacity", 1.0)? > 0.0)
}
fn speed(o: &Obj) -> Res<f64> {
    match o.get("speed") {
        None | Some(Value::Null) => Ok(1.0),
        Some(_) => optional_num(o, "speed", 1.0),
    }
}
fn audio_detached(o: &Obj) -> Res<bool> {
    match o.get("audioDetached") {
        None | Some(Value::Null) => Ok(false),
        Some(_) => optional_bool(o, "audioDetached", false),
    }
}
fn source_len(o: &Obj) -> Res<i64> {
    if let Some(v) = o.get("sourceDurationMs") {
        return v
            .as_i64()
            .filter(|s| *s > 0 && *s <= MAX_MS)
            .ok_or(Failure::InvalidDocument);
    }
    let speed = speed(o)?;
    let len = int(o, "durationMs")?;
    let n = (len as f64 * speed).round();
    if speed <= 0.0 || !n.is_finite() || n < 1.0 || n > MAX_MS as f64 {
        return Err(Failure::InvalidDocument);
    };
    Ok(n as i64)
}
fn project_revision(d: &Value) -> Res<i64> {
    let r = int(object(d)?, "revision")?;
    if r < 0 {
        return Err(Failure::InvalidDocument);
    };
    Ok(r)
}
fn numeric_canonical(v: &mut Value) {
    match v {
        Value::Object(o) => o.values_mut().for_each(numeric_canonical),
        Value::Array(a) => a.iter_mut().for_each(numeric_canonical),
        Value::Number(n) if n.is_f64() => {
            // Qt's JSON represents 1 and 1.0 as the same number. Normalize
            // only safely exact integers; do not collapse distinct long IDs
            // or timestamp values by converting all integers to double.
            let f = n.as_f64().unwrap();
            if f.fract() == 0.0 && f.abs() <= 9_007_199_254_740_992.0 {
                *v = json!(f as i64);
            }
        }
        _ => {}
    }
}
fn semantic_doc(d: &Value) -> Value {
    let mut v = d.clone();
    if let Some(o) = v.as_object_mut() {
        for k in ["openedAt", "updatedAt"] {
            o.remove(k);
        }
    }
    numeric_canonical(&mut v);
    v
}
// Completion-only comparison for narrowly known native formatting defaults.
// NEVER used for protection, receipts, CAS or actual native after-state proof.
fn meaningful_doc(d: &Value) -> Value {
    let mut result = semantic_doc(d);
    if let Some(root) = result.as_object_mut() {
        for k in ["markers", "workRange", "exportSegments"] {
            if root.get(k).is_some_and(Value::is_null) {
                root.remove(k);
            }
        }
    }
    if let Some(clips) = result["clips"].as_array_mut() {
        for v in clips {
            if let Some(c) = v.as_object_mut() {
                if c.get("disabled").and_then(Value::as_bool) == Some(false) {
                    c.remove("disabled");
                }
                if c.get("volume").and_then(Value::as_f64) == Some(1.0) {
                    c.remove("volume");
                }
                if c.get("audioDetached").is_some_and(Value::is_null) {
                    c.remove("audioDetached");
                }
                if c.get("videoLane").is_some_and(Value::is_null) {
                    c.remove("videoLane");
                }
                // Legacy completion-only equivalence; never normalize this
                // field in the actual fingerprint, plan, receipt or CAS.
                if c.get("autoReadingMs").is_some_and(Value::is_null) {
                    c.remove("autoReadingMs");
                }
                if c.get("speed")
                    .is_some_and(|x| x.is_null() || x.as_f64() == Some(1.0))
                {
                    c.remove("speed");
                }
                if !c.contains_key("speed") && c.get("sourceDurationMs") == c.get("durationMs") {
                    c.remove("sourceDurationMs");
                }
            }
        }
    }
    result
}
pub fn fingerprint(d: &Value) -> String { canonical::fingerprint(d) }
fn equal(a: &Value, b: &Value) -> bool { canonical::equal(a,b) }
fn field_equal(a: Option<&Value>, b: Option<&Value>) -> bool {
    match (a, b) {
        (Some(a), Some(b)) => equal(a, b),
        (None, None) => true,
        _ => false,
    }
}
fn validate_document(d: &Value) -> Res<()> {
    let root = object(d)?;
    if !id_ok(text(root, "id")?) {
        return Err(Failure::InvalidDocument);
    }
    project_revision(d)?;
    if clips(d)?.len() > MAX_OBJECTS || assets(d)?.len() > MAX_OBJECTS {
        return Err(Failure::Size);
    }
    let mut aseen = BTreeMap::new();
    for a in assets(d)? {
        let a = object(a)?;
        let id = text(a, "id")?;
        if !id_ok(id) || aseen.insert(id, a).is_some() {
            return Err(Failure::InvalidDocument);
        }
        if matches!(text(a, "kind")?, "video" | "audio") {
            if int(a, "durationMs")? <= 0 {
                return Err(Failure::InvalidDocument);
            };
            ms(int(a, "durationMs")?)?;
        }
    }
    let mut cseen = BTreeSet::new();
    let mut ranges: BTreeMap<Lane, Vec<(i64, i64)>> = BTreeMap::new();
    for c in clips(d)? {
        let o = object(c)?;
        let id = text(o, "id")?;
        let ln = lane(o)?;
        if !id_ok(id) || !cseen.insert(id) {
            return Err(Failure::InvalidDocument);
        }
        let at = int(o, "startMs")?;
        let len = int(o, "durationMs")?;
        let till = span(at, len)?;
        ms(int(o, "inMs")?)?;
        let _ = enabled(o)?;
        if matches!(ln.track, Track::Video | Track::Audio | Track::Voice) {
            let aid = text(o, "assetId")?;
            let a = aseen.get(aid).ok_or(Failure::InvalidDocument)?;
            let k = text(a, "kind")?;
            let valid = match ln.track {
                Track::Video => matches!(k, "video" | "image"),
                Track::Audio | Track::Voice => matches!(k, "video" | "audio"),
                _ => false,
            };
            if !valid {
                return Err(Failure::InvalidDocument);
            }
            if k != "image" && span(int(o, "inMs")?, source_len(o)?)? > int(a, "durationMs")? {
                return Err(Failure::InvalidRange);
            }
            if k == "image" && int(o, "inMs")? != 0 {
                return Err(Failure::InvalidRange);
            }
        }
        if ln.track == Track::Video {
            ranges.entry(ln).or_default().push((at, till))
        }
    }
    // Native placement can otherwise silently shift another clip. Explicitly
    // stop on legacy overlapping video tracks for this prototype.
    for r in ranges.values_mut() {
        r.sort_unstable();
        if r.windows(2).any(|w| w[1].0 < w[0].1) {
            return Err(Failure::Unsupported);
        }
    }
    Ok(())
}
fn guard_clip(g: &Guard, d: &Value, id: &str) -> Res<()> {
    let o = find_clip(d, id)?;
    if !g.allowed_clips.contains(id) || !g.allowed_lanes.contains(&lane(o)?) {
        return Err(Failure::OutsideScope);
    }
    if let Some(a) = o.get("assetId").and_then(Value::as_str) {
        if !a.is_empty() && !g.allowed_assets.contains(a) {
            return Err(Failure::OutsideScope);
        }
    }
    Ok(())
}
fn retain(d: &Value, s: &SourceSpan) -> Res<bool> {
    let Ok(c) = find_clip(d, &s.clip_id) else {
        return Ok(false);
    };
    if s.in_ms < 0 || s.out_ms <= s.in_ms || s.out_ms > MAX_MS {
        return Err(Failure::InvalidRange);
    }
    Ok(
        c.get("assetId").and_then(Value::as_str) == Some(&s.asset_id)
            && enabled(c)?
            && int(c, "inMs")? <= s.in_ms
            && span(int(c, "inMs")?, source_len(c)?)? >= s.out_ms,
    )
}
fn verify_source_proof(d: &Value, e: &CaptionEvidence) -> Res<()> {
    match &e.provenance {
        TextProvenance::UserSupplied => Ok(()),
        TextProvenance::UnverifiedAsr => Err(Failure::UnverifiedFact),
        TextProvenance::VerifiedSource { source, sha256 } => {
            if sha256.len() != 64
                || !sha256.bytes().all(|b| b.is_ascii_hexdigit())
                || !retain(d, source)?
            {
                return Err(Failure::UnverifiedFact);
            }
            let c = find_clip(d, &source.clip_id)?;
            let a = find_asset(d, &source.asset_id)?;
            if !optional_bool(a, "hasAudio", false)?
                || audio_detached(c)?
                || optional_num(c, "volume", 1.0)? <= 0.0
            {
                return Err(Failure::UnverifiedFact);
            }
            Ok(())
        }
    }
}
fn clip_map(d: &Value) -> Res<BTreeMap<&str, &Obj>> {
    clips(d)?
        .iter()
        .map(|v| {
            let o = object(v)?;
            Ok((text(o, "id")?, o))
        })
        .collect()
}
fn check_preserve(g: &Guard, b: &Value, a: &Value) -> Res<()> {
    for key in &g.preserve.project_fields {
        if matches!(key.as_str(), "revision" | "updatedAt" | "openedAt") {
            return Err(Failure::Unsupported);
        }
        if !field_equal(b.get(key), a.get(key)) {
            return Err(Failure::Protected);
        }
    }
    let before = clip_map(b)?;
    let after = clip_map(a)?;
    for id in &g.preserve.clips {
        let old = before.get(id.as_str()).ok_or(Failure::Protected)?;
        let next = after.get(id.as_str()).ok_or(Failure::Protected)?;
        if old != next
            && !equal(
                &Value::Object((*old).clone()),
                &Value::Object((*next).clone()),
            )
        {
            return Err(Failure::Protected);
        }
    }
    for (id, fields) in &g.preserve.fields {
        let old = before.get(id.as_str()).ok_or(Failure::Protected)?;
        let next = after.get(id.as_str()).ok_or(Failure::Protected)?;
        for field in fields {
            if !field_equal(old.get(field), next.get(field)) {
                return Err(Failure::Protected);
            }
        }
    }
    for ln in &g.preserve.lanes {
        let get = |d: &Value| -> Res<Vec<Value>> {
            Ok(clips(d)?
                .iter()
                .filter(|v| object(v).and_then(lane).as_ref() == Ok(ln))
                .cloned()
                .collect())
        };
        if !equal(&Value::Array(get(b)?), &Value::Array(get(a)?)) {
            return Err(Failure::Protected);
        }
    }
    // Source-backed corrections remain valid if a later stage retains the
    // exact anchored source span and audible source; forbid contradictory
    // later steps that cut/mute the evidence. Unused uncertain facts do not
    // prevent unrelated edits; the caption operation itself must reject them.
    for (id, e) in &g.caption_evidence {
        if !matches!(e.provenance, TextProvenance::UnverifiedAsr) {
            verify_source_proof(b, e)?;
            verify_source_proof(a, e)?;
            if find_clip(a, id).is_err() {
                return Err(Failure::Protected);
            }
        }
    }
    for s in &g.preserve.source_spans {
        if !retain(b, s)? || !retain(a, s)? {
            return Err(Failure::Protected);
        }
    }
    Ok(())
}
fn duration(d: &Value) -> Res<i64> {
    let (mut primary, mut overlay, mut all) = (0, 0, 0);
    for v in clips(d)? {
        let c = object(v)?;
        let end = span(int(c, "startMs")?, int(c, "durationMs")?)?;
        all = all.max(end);
        let l = lane(c)?;
        if l.track == Track::Video && enabled(c)? {
            if l.lane.is_empty() {
                primary = primary.max(end)
            } else {
                overlay = overlay.max(end)
            }
        }
    }
    Ok(if primary > 0 {
        primary
    } else if overlay > 0 {
        overlay
    } else {
        all
    })
}
fn primary_order(d: &Value) -> Res<Vec<String>> {
    let mut r = vec![];
    for v in clips(d)? {
        let o = object(v)?;
        if lane(o)?
            == (Lane {
                track: Track::Video,
                lane: String::new(),
            })
            && enabled(o)?
        {
            r.push((int(o, "startMs")?, text(o, "id")?.to_string()))
        }
    }
    r.sort();
    Ok(r.into_iter().map(|(_, id)| id).collect())
}
fn condition(d: &Value, c: &Condition) -> Res<bool> {
    Ok(match c {
        Condition::ClipFields { clip_id, fields } => {
            if fields.is_empty() {
                return Err(Failure::Postcondition);
            }
            find_clip(d, clip_id)
                .map(|o| {
                    fields
                        .iter()
                        .all(|(k, v)| o.get(k).is_some_and(|a| equal(a, v)))
                })
                .unwrap_or(false)
        }
        Condition::ClipAbsent { clip_id } => {
            if !id_ok(clip_id) {
                return Err(Failure::Postcondition);
            };
            clip_index(d, clip_id).is_err()
        }
        Condition::FilmDuration { min_ms, max_ms } => {
            if ms(*min_ms)? > ms(*max_ms)? {
                return Err(Failure::InvalidRange);
            };
            (*min_ms..=*max_ms).contains(&duration(d)?)
        }
        Condition::PrimaryOrder { clip_ids } => &primary_order(d)? == clip_ids,
        Condition::PrimaryContinuous => {
            let mut at = 0;
            let order = primary_order(d)?;
            if order.is_empty() {
                false
            } else {
                let mut ok = true;
                for id in order {
                    let c = find_clip(d, &id)?;
                    if int(c, "startMs")? != at {
                        ok = false;
                        break;
                    };
                    at = span(at, int(c, "durationMs")?)?;
                }
                ok
            }
        }
        Condition::PrimaryCuts {
            at_ms,
            tolerance_ms,
        } => {
            if !(0..=100).contains(tolerance_ms)
                || at_ms.is_empty()
                || at_ms.len() > MAX_OBJECTS
                || at_ms.iter().any(|x| !(0..=MAX_MS).contains(x))
                || at_ms.windows(2).any(|w| w[0] >= w[1])
            {
                return Err(Failure::Postcondition);
            }
            let order = primary_order(d)?;
            if order.len() != at_ms.len() {
                false
            } else {
                let mut ok = true;
                for (id, target) in order.iter().zip(at_ms) {
                    if int(find_clip(d, id)?, "startMs")?.abs_diff(*target) > (*tolerance_ms as u64)
                    {
                        ok = false;
                        break;
                    }
                }
                ok
            }
        }
        Condition::RetainSource { span } => retain(d, span)?,
    })
}
fn conditions(d: &Value, v: &[Condition]) -> Res<()> {
    for c in v {
        if !condition(d, c)? {
            return Err(Failure::Postcondition);
        }
    }
    Ok(())
}
fn ensure_no_linked(d: &Value, id: &str, c: &Obj) -> Res<()> {
    if [
        "pairId",
        "generatedState",
        "generatedCaption",
        "transcriptionOriginal",
        "transcribedFrom",
        "separatedFrom",
        "audioStem",
        "transition",
    ]
    .iter()
    .any(|k| c.contains_key(*k))
        || audio_detached(c)?
    {
        return Err(Failure::Unsupported);
    }
    for v in clips(d)? {
        let o = object(v)?;
        if ["transcribedFrom", "separatedFrom"]
            .iter()
            .any(|k| o.get(*k).and_then(Value::as_str) == Some(id))
            || o.get("transition")
                .and_then(|t| t.get("fromClipId"))
                .and_then(Value::as_str)
                == Some(id)
        {
            return Err(Failure::Unsupported);
        }
    }
    Ok(())
}
fn ensure_simple_timing(d: &Value, id: &str, c: &Obj) -> Res<()> {
    ensure_no_linked(d, id, c)?;
    if speed(c)? != 1.0 || source_len(c)? != int(c, "durationMs")? {
        return Err(Failure::Unsupported);
    }
    Ok(())
}
fn clamp_fades(c: &mut Obj, len: i64) -> Res<()> {
    for prefix in ["fade", "audioFade"] {
        let i = format!("{prefix}InMs");
        let o = format!("{prefix}OutMs");
        if c.contains_key(&i) || c.contains_key(&o) {
            let fi = ms(optional_int(c, &i, 0)?)?.min(len);
            let fo = ms(optional_int(c, &o, 0)?)?.min(len - fi);
            c.insert(i, json!(fi));
            c.insert(o, json!(fo));
        }
    }
    Ok(())
}
fn update_fps(d: &mut Value) -> Res<()> {
    let root = object(d)?;
    // Native Edit::addAsset reads an absent formatManual using non-const
    // QJson lookup on the first video import, so legacy/on-disk documents
    // may carry an explicit null. Edit::updateFrameRate treats absent/null
    // format flags as implicit defaults. Match that narrowly here (without
    // normalizing the document or weakening typed validation of other keys).
    let format_flag = |key: &str, default: bool| -> Res<bool> {
        match root.get(key) {
            None | Some(Value::Null) => Ok(default),
            Some(_) => optional_bool(root, key, default),
        }
    };
    if !format_flag("fpsAutomatic", !format_flag("formatManual", false)?)? {
        return Ok(());
    }
    let timeline = clips(d)?
        .iter()
        .filter_map(|v| v.as_object())
        .filter(|o| o.get("track").and_then(Value::as_str) == Some("video"))
        .filter_map(|o| o.get("assetId").and_then(Value::as_str))
        .collect::<BTreeSet<_>>();
    let (mut first, mut selected) = (0, 0);
    for v in assets(d)? {
        let a = object(v)?;
        if text(a, "kind")? != "video" {
            continue;
        }
        let rate = optional_num(a, "fps", 0.0)?;
        if rate < 1.0 {
            continue;
        };
        let f = rate.min(120.0).round() as i64;
        if first == 0 {
            first = f
        }
        if timeline.contains(text(a, "id")?) {
            selected = selected.max(f)
        }
    }
    if selected > 0 || first > 0 {
        d["fps"] = json!(if selected > 0 { selected } else { first });
    }
    Ok(())
}
fn changed_ids(b: &Value, a: &Value) -> Res<BTreeSet<String>> {
    let mut map = BTreeMap::new();
    for v in clips(b)? {
        map.insert(text(object(v)?, "id")?.to_string(), v);
    }
    let mut changed = BTreeSet::new();
    for v in clips(a)? {
        let id = text(object(v)?, "id")?;
        if map.remove(id).is_none_or(|old| !equal(old, v)) {
            changed.insert(id.to_owned());
        }
    }
    changed.extend(map.into_keys());
    Ok(changed)
}
fn simulate(g: &Guard, d: &mut Value, c: &Command) -> Res<Value> {
    if !g.allowed_ops.contains(&c.capability()) {
        return Err(Failure::NoAuthority);
    }
    if let Command::AssemblePrimary { segments } = c {
        if segments.is_empty() || segments.len() > MAX_STEPS {
            return Err(Failure::Size);
        }
        for k in ["markers", "exportSegments"] {
            if d.get(k)
                .is_some_and(|x| !x.is_null() && x.as_array().is_none_or(|v| !v.is_empty()))
            {
                return Err(Failure::Unsupported);
            }
        }
        if d.get("workRange")
            .is_some_and(|x| !x.is_null() && x.as_object().is_none_or(|o| !o.is_empty()))
        {
            return Err(Failure::Unsupported);
        }
        let mut by_asset = BTreeSet::new();
        for v in clips(d)? {
            let o = object(v)?;
            let id = text(o, "id")?;
            guard_clip(g, d, id)?;
            if lane(o)?
                != (Lane {
                    track: Track::Video,
                    lane: String::new(),
                })
                || !enabled(o)?
                || !by_asset.insert(text(o, "assetId")?)
            {
                return Err(Failure::Unsupported);
            }
            ensure_simple_timing(d, id, o)?;
        }
        let (mut at, mut used) = (0, BTreeSet::new());
        let mut result = vec![];
        let mut native = vec![];
        for s in segments {
            guard_clip(g, d, &s.clip_id)?;
            if !used.insert(&s.clip_id) {
                return Err(Failure::Unsupported);
            }
            let mut o = find_clip(d, &s.clip_id)?.clone();
            if text(&o, "assetId")? != s.asset_id {
                return Err(Failure::OutsideScope);
            }
            let old_in = int(&o, "inMs")?;
            let old_end = span(old_in, int(&o, "durationMs")?)?;
            if s.in_ms < old_in || span(s.in_ms, s.duration_ms)? > old_end {
                return Err(Failure::InvalidRange);
            }
            o.insert("startMs".into(), json!(at));
            o.insert("inMs".into(), json!(s.in_ms));
            o.insert("durationMs".into(), json!(s.duration_ms));
            o.remove("speed");
            o.remove("sourceDurationMs");
            clamp_fades(&mut o, s.duration_ms)?;
            at = span(at, s.duration_ms)?;
            result.push(Value::Object(o));
            native.push(json!({"assetId":s.asset_id,"inMs":s.in_ms,"durationMs":s.duration_ms}));
        }
        d["clips"] = Value::Array(result);
        // Native read-only preflight preserves absent, null and empty project fields.
        update_fps(d)?;
        return Ok(json!({"type":"assembleVideo","segments":native}));
    }
    if let Command::TrackEnabled { lane: ln, enabled } = c {
        if !g.allowed_lanes.contains(ln) {
            return Err(Failure::OutsideScope);
        }
        let mut indices = vec![];
        for (i, v) in clips(d)?.iter().enumerate() {
            let o = object(v)?;
            if lane(o)? == *ln {
                guard_clip(g, d, text(o, "id")?)?;
                indices.push(i)
            }
        }
        if indices.is_empty() {
            return Err(Failure::AmbiguousTarget);
        }
        for i in indices {
            if d["clips"][i].get("videoLane").is_none() {
                d["clips"][i]["videoLane"] = Value::Null;
            }
            d["clips"][i]["disabled"] = json!(!enabled)
        }
        update_fps(d)?;
        return Ok(
            json!({"type":"setTrackEnabled","track":ln.track.text(),"videoLane":ln.lane,"enabled":enabled}),
        );
    }
    let id = match c {
        Command::Trim { clip_id, .. }
        | Command::Remove { clip_id }
        | Command::Volume { clip_id, .. }
        | Command::Fade { clip_id, .. }
        | Command::CaptionText { clip_id, .. } => clip_id,
        _ => unreachable!(),
    };
    guard_clip(g, d, id)?;
    let idx = clip_index(d, id)?;
    let mut old = find_clip(d, id)?.clone();
    let ln = lane(&old)?;
    let n = match c {
        Command::Trim {
            in_ms, duration_ms, ..
        } => {
            if !matches!(ln.track, Track::Video | Track::Audio | Track::Voice) {
                return Err(Failure::Unsupported);
            }
            ensure_simple_timing(d, id, &old)?;
            let first = int(&old, "inMs")?;
            let old_duration = int(&old, "durationMs")?;
            if *in_ms == first && *duration_ms == old_duration {
                return Ok(
                    json!({"type":"trim","clipId":id,"inMs":in_ms,"durationMs":duration_ms}),
                );
            }
            let end = span(first, old_duration)?;
            if *in_ms < first || span(*in_ms, *duration_ms)? > end {
                return Err(Failure::InvalidRange);
            }
            // Native QJson non-const operator[] materializes a missing speed
            // as null when duration changes. Native then persists the derived
            // source duration. Match the existing disk format exactly.
            if *duration_ms != int(&old, "durationMs")? && !old.contains_key("speed") {
                old.insert("speed".into(), Value::Null);
            }
            if old.contains_key("speed") {
                old.insert("sourceDurationMs".into(), json!(duration_ms));
            }
            clamp_fades(&mut old, *duration_ms)?;
            old.insert("inMs".into(), json!(in_ms));
            old.insert("durationMs".into(), json!(duration_ms));
            d["clips"][idx] = Value::Object(old);
            json!({"type":"trim","clipId":id,"inMs":in_ms,"durationMs":duration_ms})
        }
        Command::Remove { .. } => {
            ensure_no_linked(d, id, &old)?;
            d["clips"].as_array_mut().unwrap().remove(idx);
            json!({"type":"remove","clipId":id,"ripple":false})
        }
        Command::Volume { gain, .. } => {
            if !gain.is_finite() || !(0.0..=4.0).contains(gain) {
                return Err(Failure::InvalidParameter);
            }
            if !matches!(ln.track, Track::Video | Track::Audio | Track::Voice)
                || audio_detached(&old)?
            {
                return Err(Failure::Unsupported);
            }
            let a = find_asset(d, text(&old, "assetId")?)?;
            if text(a, "kind")? == "image" || !optional_bool(a, "hasAudio", false)? {
                return Err(Failure::Unsupported);
            }
            if old.get("volume").is_some_and(|v| equal(v, &json!(gain))) {
                return Ok(json!({"type":"volume","clipId":id,"volume":gain}));
            }
            old.insert("volume".into(), json!(gain));
            d["clips"][idx] = Value::Object(old);
            json!({"type":"volume","clipId":id,"volume":gain})
        }
        Command::Fade {
            fade_in_ms,
            fade_out_ms,
            ..
        } => {
            if ln.track != Track::Video {
                return Err(Failure::Unsupported);
            }
            ensure_no_linked(d, id, &old)?;
            let fi = ms(*fade_in_ms)?;
            let fo = ms(*fade_out_ms)?;
            let len = int(&old, "durationMs")?;
            if fi.checked_add(fo).ok_or(Failure::InvalidRange)? > len {
                return Err(Failure::InvalidRange);
            }
            let prior_fade = |key: &str| -> Res<i64> {
                match old.get(key) {
                    None | Some(Value::Null) => Ok(0),
                    Some(v) => ms(v.as_i64().ok_or(Failure::InvalidDocument)?),
                }
            };
            let prior_fi = prior_fade("fadeInMs")?;
            let prior_fo = prior_fade("fadeOutMs")?;
            if prior_fi
                .checked_add(prior_fo)
                .ok_or(Failure::InvalidRange)?
                > len
            {
                return Err(Failure::InvalidDocument);
            }
            // Explicit visual fade preserves previous effective original
            // sound fade. Match native representation for absent fields.
            if !old.contains_key("audioFadeInMs") {
                old.insert("audioFadeInMs".into(), json!(prior_fi));
            }
            if !old.contains_key("audioFadeOutMs") {
                old.insert("audioFadeOutMs".into(), json!(prior_fo));
            }
            old.insert("fadeInMs".into(), json!(fi));
            old.insert("fadeOutMs".into(), json!(fo));
            d["clips"][idx] = Value::Object(old);
            json!({"type":"setFade","clipId":id,"fadeInMs":fi,"fadeOutMs":fo})
        }
        Command::CaptionText { text, .. } => {
            let evidence = g.caption_evidence.get(id).ok_or(Failure::UnverifiedFact)?;
            if &evidence.exact_text != text {
                return Err(Failure::UnverifiedFact);
            }
            verify_source_proof(d, evidence)?;
            if ln.track != Track::Subtitle {
                return Err(Failure::Unsupported);
            }
            // An existing manually/automatically created caption may carry
            // its reading-duration marker. The host's literal edit promises
            // exact current timing. Pin native duration only when the marker
            // would otherwise permit the editor to recalculate it.
            let duration = int(&old, "durationMs")?;
            let auto_reading = match old.get("autoReadingMs") {
                None | Some(Value::Null) => None,
                Some(v) => Some(ms(v.as_i64().ok_or(Failure::InvalidDocument)?)?),
            };
            let must_pin = auto_reading == Some(duration);
            if text.is_empty() || text.trim() != text || text.len() > 16_384 || text.contains('\0')
            {
                return Err(Failure::InvalidParameter);
            }
            if old.get("text").and_then(Value::as_str) == Some(text) {
                return Ok(json!({"type":"subtitle","clipId":id,"text":text}));
            }
            // Only a genuine automatic marker requires an explicit pin.
            // Native lookup is non-mutating: absent, legacy explicit null and
            // stale markers remain exact parts of the original timed caption.
            if must_pin {
                old.remove("autoReadingMs");
            }
            old.insert("text".into(), json!(text));
            d["clips"][idx] = Value::Object(old);
            if must_pin {
                json!({"type":"subtitle","clipId":id,"text":text,"durationMs":duration})
            } else {
                json!({"type":"subtitle","clipId":id,"text":text})
            }
        }
        _ => unreachable!(),
    };
    update_fps(d)?;
    Ok(n)
}

fn bound(g: &Guard, d: &Value) -> Res<()> {
    if g.schema_version != VERSION {
        return Err(Failure::Schema);
    }
    validate_document(d)?;
    if !id_ok(&g.binding.project_id)
        || !id_ok(&g.binding.turn_id)
        || text(object(d)?, "id")? != g.binding.project_id
    {
        return Err(Failure::Binding);
    }
    if project_revision(d)? != g.binding.revision || fingerprint(d) != g.snapshot_hash {
        return Err(Failure::Stale);
    }
    ms(g.playhead_ms)?;
    if !matches!(
        g.authorized_kind,
        Kind::Query | Kind::Edit | Kind::Export | Kind::EditAndExport
    ) {
        return Err(Failure::NoAuthority);
    }
    let can_edit = matches!(g.authorized_kind, Kind::Edit | Kind::EditAndExport);
    let can_export = matches!(g.authorized_kind, Kind::Export | Kind::EditAndExport);
    if !can_edit && (!g.allowed_ops.is_empty() || g.allow_proven_noop) {
        return Err(Failure::NoAuthority);
    }
    if can_export != g.export.is_some() || g.export.as_ref().is_some_and(|t| !id_ok(&t.ticket_id)) {
        return Err(Failure::NoAuthority);
    }
    for id in g.allowed_clips.iter().chain(g.selected_ids.iter()) {
        find_clip(d, id)?;
    }
    for id in &g.allowed_assets {
        find_asset(d, id)?;
    }
    if g.required_conditions.len() > MAX_STEPS {
        return Err(Failure::Size);
    }
    check_preserve(g, d, d)?;
    Ok(())
}
fn command_targets(d: &Value, c: &Command) -> Res<BTreeSet<String>> {
    match c {
        Command::Trim { clip_id, .. }
        | Command::Remove { clip_id, .. }
        | Command::Volume { clip_id, .. }
        | Command::Fade { clip_id, .. }
        | Command::CaptionText { clip_id, .. } => Ok(BTreeSet::from([clip_id.clone()])),
        Command::TrackEnabled { lane: ln, .. } => {
            let mut all = BTreeSet::new();
            for v in clips(d)? {
                let o = object(v)?;
                if lane(o)? == *ln {
                    all.insert(text(o, "id")?.to_string());
                }
            }
            Ok(all)
        }
        // Assembly removes/rearranges original primary clips, not only listed
        // segments. Require permission to touch all of them.
        Command::AssemblePrimary { .. } => clips(d)?
            .iter()
            .map(|v| Ok(text(object(v)?, "id")?.to_string()))
            .collect(),
    }
}
fn empty_validation(g: &Guard, i: &Intent, d: &Value, disposition: Disposition) -> Validated {
    Validated {
        binding: g.binding.clone(),
        plan_hash: fingerprint(&json!({"guard":g,"intent":i})),
        disposition,
        initial_hash: g.snapshot_hash.clone(),
        steps: vec![],
        final_revision: g.binding.revision,
        final_hash: g.snapshot_hash.clone(),
        export_ticket_id: None,
        planned_document: d.clone(),
        clarification: i.clarification.clone(),
    }
}

/// Pure, transactional preflight. Untrusted planner Intent is never copied into
/// the host guard. A single unsupported stage rejects the whole proposed plan.
/// Native bridge should run its own Edit simulator against *this exact* command
/// list (never legacy plan repair/gap fill) and compare resulting documents.
pub fn validate(g: &Guard, i: &Intent, d: &Value) -> Res<Validated> {
    validate_cancelled(g,i,d,||false)
}
fn validate_cancelled<F:Fn()->bool>(g: &Guard, i: &Intent, d: &Value, cancelled:F) -> Res<Validated> {
    if cancelled(){return Err(Failure::Cancelled)}
    bound(g, d)?;
    if cancelled(){return Err(Failure::Cancelled)}
    if i.schema_version != VERSION {
        return Err(Failure::Schema);
    }
    if i.binding != g.binding {
        return Err(Failure::Binding);
    }
    if i.objective.trim().is_empty()
        || i.objective.len() > 32768
        || i.commands.len() > MAX_STEPS
        || i.postconditions.len() > MAX_STEPS
    {
        return Err(Failure::Size);
    }
    if !i.target_ids.is_subset(&g.allowed_clips) {
        return Err(Failure::OutsideScope);
    }
    if matches!(i.kind, Kind::Clarify | Kind::Blocked) {
        if !i.commands.is_empty()
            || i.export_ticket_id.is_some()
            || !i.postconditions.is_empty()
            || i.clarification
                .as_ref()
                .is_none_or(|s| s.trim().is_empty() || s.len() > 1024)
        {
            return Err(Failure::NoAuthority);
        }
        return Ok(empty_validation(
            g,
            i,
            d,
            if i.kind == Kind::Blocked {
                Disposition::Blocked
            } else {
                Disposition::NeedsClarification
            },
        ));
    }
    if i.kind != g.authorized_kind || i.clarification.is_some() {
        return Err(Failure::NoAuthority);
    }
    let can_edit = matches!(i.kind, Kind::Edit | Kind::EditAndExport);
    let needs_export = matches!(i.kind, Kind::Export | Kind::EditAndExport);
    if !can_edit && (!i.commands.is_empty() || g.allow_proven_noop) {
        return Err(Failure::NoAuthority);
    }
    if needs_export {
        if i.export_ticket_id.as_ref() != g.export.as_ref().map(|t| &t.ticket_id) {
            return Err(Failure::NoAuthority);
        }
    } else if i.export_ticket_id.is_some() {
        return Err(Failure::NoAuthority);
    }
    if i.kind == Kind::Query {
        conditions(d, &i.postconditions)?;
        conditions(d, &g.required_conditions)?;
        return Ok(empty_validation(g, i, d, Disposition::ReadOnly));
    }
    let mut out = empty_validation(g, i, d, Disposition::Proposed);
    let mut current = d.clone();
    let mut touched = BTreeSet::new();
    let mut before_hash = fingerprint(d);
    let mut before_rev = g.binding.revision;
    for (index, command) in i.commands.iter().enumerate() {
        let address = command_targets(&current, command)?;
        if !address.is_subset(&i.target_ids) || !address.is_subset(&g.allowed_clips) {
            return Err(Failure::OutsideScope);
        }
        touched.extend(address.iter().cloned());
        let before = current.clone();
        let native = simulate(g, &mut current, command)?;
        validate_document(&current)?;
        let changed = changed_ids(&before, &current)?;
        if !changed.is_subset(&address) {
            return Err(Failure::OutsideScope);
        }
        check_preserve(g, d, &current)?;
        if before.get("assets") != current.get("assets") {
            return Err(Failure::OutsideScope);
        }
        if canonical::semantic_equal(&before, &current) {
            continue;
        }
        // Document FPS is an implicit native derivative (auto mode only).
        // This requires a *separate* field authority whenever it changes.
        // For v1 it is deliberately unsupported: ask host to replan.
        if !field_equal(before.get("fps"), current.get("fps")) {
            return Err(Failure::Unsupported);
        }
        let rev = before_rev.checked_add(1).ok_or(Failure::InvalidRange)?;
        current["revision"] = json!(rev);
        let after_hash = fingerprint(&current);
        out.steps.push(Step {
            step_id: format!("{}/{}", g.binding.turn_id, index + 1),
            native_command: native,
            before_revision: before_rev,
            after_revision: rev,
            before_hash: before_hash.clone(),
            after_hash: after_hash.clone(),
            changed_ids: changed,
        });
        before_hash = after_hash;
        before_rev = rev;
        if cancelled(){return Err(Failure::Cancelled)}
    }
    if cancelled(){return Err(Failure::Cancelled)}
    if can_edit && touched != i.target_ids {
        return Err(Failure::OutsideScope);
    }
    // Guard objective and planner's checkable postconditions must agree with
    // simulated state. Intermediate writes that are reversed are not success.
    conditions(&current, &g.required_conditions)?;
    conditions(&current, &i.postconditions)?;
    if can_edit {
        let mut net = current.clone();
        net["revision"] = json!(g.binding.revision);
        if equal(&meaningful_doc(d), &meaningful_doc(&net)) {
            if !out.steps.is_empty() || !g.allow_proven_noop || g.required_conditions.is_empty() {
                return Err(Failure::UnprovenNoop);
            }
            out.disposition = Disposition::AlreadySatisfied;
        } else if g.required_conditions.is_empty() {
            return Err(Failure::Postcondition);
        }
    }
    // Edit+export can legitimately have an already-satisfied edit. The export
    // still has to happen, so this is a *proposed export*, not a terminal no-op.
    if needs_export {
        out.export_ticket_id = i.export_ticket_id.clone();
        out.disposition = Disposition::Proposed;
    }
    out.final_revision = before_rev;
    out.final_hash = fingerprint(&current);
    out.planned_document = current;
    if cancelled(){return Err(Failure::Cancelled)}
    Ok(out)
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Receipt {
    pub project_id: String,
    pub plan_hash: String,
    pub turn_id: String,
    pub step_id: String,
    pub before_revision: i64,
    pub after_revision: i64,
    pub before_hash: String,
    pub after_hash: String,
}
#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Journal {
    // Read from host's transactional receipt table, never supplied by planner.
    pub verified: Vec<Receipt>,
    // Historical applied marker without a verifiable delta receipt. Never
    // infer success or rerun on such a marker, even if current state matches.
    pub legacy_applied: BTreeSet<String>,
    pub artifact: Option<HostArtifact>,
}
fn receipt(v: &Validated, s: &Step) -> Receipt {
    Receipt {
        project_id: v.binding.project_id.clone(),
        plan_hash: v.plan_hash.clone(),
        turn_id: v.binding.turn_id.clone(),
        step_id: s.step_id.clone(),
        before_revision: s.before_revision,
        after_revision: s.after_revision,
        before_hash: s.before_hash.clone(),
        after_hash: s.after_hash.clone(),
    }
}
fn actual_binding(v: &Validated, actual: &Value) -> Res<()> {
    validate_document(actual)?;
    if text(object(actual)?, "id")? != v.binding.project_id {
        return Err(Failure::Binding);
    }
    Ok(())
}
fn matches_state(d: &Value, revision: i64, hash: &str) -> Res<()> {
    if project_revision(d)? != revision || fingerprint(d) != hash {
        return Err(Failure::Stale);
    };
    Ok(())
}
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case")]
pub enum Next {
    Apply { index: usize },
    Export,
    Verified { edits: usize },
    ReadOnly,
    AlreadySatisfied,
    NeedsClarification,
    Blocked,
    Cancelled { committed: usize },
    Partial { committed: usize, reason: String },
}

/// No automatic retries after unknown legacy application. Prefix can only
/// continue on an exact journal/project/revision/hash match. Once an unrelated
/// manual edit exists, the caller must obtain a fresh scoped intent.
pub fn next(v: &Validated, actual: &Value, journal: &Journal, cancelled: bool) -> Res<Next> {
    actual_binding(v, actual)?;
    if !journal.legacy_applied.is_empty() {
        return Err(Failure::UncertainJournal);
    }
    if journal.verified.len() > v.steps.len() {
        return Err(Failure::UncertainJournal);
    }
    for (r, s) in journal.verified.iter().zip(&v.steps) {
        if r != &receipt(v, s) {
            return Err(Failure::UncertainJournal);
        }
    }
    let n = journal.verified.len();
    let (rev, hash) = if n == 0 {
        (v.binding.revision, &v.initial_hash)
    } else {
        let s = &v.steps[n - 1];
        (s.after_revision, &s.after_hash)
    };
    matches_state(actual, rev, hash)?;
    if let Some(e) = &journal.artifact {
        if n != v.steps.len() || v.export_ticket_id.is_none() {
            return Err(Failure::UncertainJournal);
        }
        artifact_valid(v, actual, e)?;
        return Ok(Next::Verified { edits: n });
    }
    if v.disposition == Disposition::Proposed && n == v.steps.len() && v.export_ticket_id.is_none()
    {
        return Ok(Next::Verified { edits: n });
    }
    if cancelled {
        return Ok(if n == 0 {
            Next::Cancelled { committed: 0 }
        } else {
            Next::Partial {
                committed: n,
                reason: "cancelled".into(),
            }
        });
    }
    match v.disposition {
        Disposition::ReadOnly => return Ok(Next::ReadOnly),
        Disposition::NeedsClarification => return Ok(Next::NeedsClarification),
        Disposition::Blocked => return Ok(Next::Blocked),
        Disposition::AlreadySatisfied => return Ok(Next::AlreadySatisfied),
        Disposition::Proposed => {}
    }
    Ok(if n < v.steps.len() {
        Next::Apply { index: n }
    } else if v.export_ticket_id.is_some() {
        Next::Export
    } else {
        Next::Verified { edits: n }
    })
}

/// Compare the host's independently simulated or actually committed next-step
/// document. This does NOT persist a receipt. The real host must atomically
/// CAS + persist document/history/applied/receipt in one transaction.
pub fn verify_step(
    v: &Validated,
    before: &Value,
    after: &Value,
    journal: &Journal,
    index: usize,
) -> Res<Receipt> {
    if next(v, before, journal, false)? != (Next::Apply { index }) {
        return Err(Failure::UncertainJournal);
    }
    actual_binding(v, after)?;
    let s = v.steps.get(index).ok_or(Failure::UncertainJournal)?;
    if project_revision(after)? != s.after_revision || fingerprint(after) != s.after_hash {
        return Err(Failure::UnexpectedAfter);
    }
    Ok(receipt(v, s))
}
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct HostArtifact {
    pub project_id: String,
    pub plan_hash: String,
    pub revision: i64,
    pub document_hash: String,
    pub ticket_id: String,
    pub format: Format,
    pub bytes: u64,
    pub duration_ms: i64,
    pub sha256: String,
    // Supplied only by the host's independent decoder/file check, not planner.
    pub decoded_ok: bool,
}
fn artifact_valid(v: &Validated, actual: &Value, e: &HostArtifact) -> Res<()> {
    if v.export_ticket_id.as_deref() != Some(e.ticket_id.as_str())
        || e.project_id != v.binding.project_id
        || e.plan_hash != v.plan_hash
        || e.revision != v.final_revision
        || e.document_hash != v.final_hash
        || e.format != Format::Mp4
        || !e.decoded_ok
        || e.bytes == 0
        || e.duration_ms <= 0
        || e.sha256.len() != 64
        || !e.sha256.bytes().all(|b| b.is_ascii_hexdigit())
    {
        return Err(Failure::InvalidArtifact);
    }
    // Codec/frame rounding tolerance is bounded; full AV/content inspection
    // belongs to the independent media oracle. No path can come from a planner.
    let expected = duration(actual)?;
    if expected <= 0 || e.duration_ms.abs_diff(expected) > 100 {
        return Err(Failure::InvalidArtifact);
    }
    Ok(())
}
pub fn confirm_export(
    v: &Validated,
    actual: &Value,
    journal: &Journal,
    e: &HostArtifact,
) -> Res<Next> {
    if next(v, actual, journal, false)? != Next::Export {
        return Err(Failure::NoAuthority);
    }
    artifact_valid(v, actual, e)?;
    Ok(Next::Verified {
        edits: journal.verified.len(),
    })
}

/// A true partial result is distinguishable from neither-verified-nor-known.
/// The failure describes the uncompleted portion, never claims full success.
pub fn failure_after_prefix(
    v: &Validated,
    actual: &Value,
    j: &Journal,
    failure: &str,
) -> Res<Next> {
    if j.verified.is_empty() {
        return Err(Failure::UnexpectedAfter);
    }
    match next(v, actual, j, false) {
        Ok(Next::Apply { .. } | Next::Export) => Ok(Next::Partial {
            committed: j.verified.len(),
            reason: failure.chars().take(160).collect(),
        }),
        Err(Failure::Stale) => Ok(Next::Partial {
            committed: j.verified.len(),
            reason: "verified historical prefix; current project changed; replan required".into(),
        }),
        Ok(_) => Err(Failure::UnexpectedAfter),
        Err(e) => Err(e),
    }
}

#[cfg(test)]
mod internal {
    use super::*;
    #[test]
    fn numeric_wire_equivalence_and_missing_fields() {
        assert!(equal(&json!(1.0), &json!(1)));
        assert!(!field_equal(None, Some(&Value::Null)));
        assert!(!equal(
            &json!(9007199254740993_i64),
            &json!(9007199254740992_i64)
        ));
    }
}
