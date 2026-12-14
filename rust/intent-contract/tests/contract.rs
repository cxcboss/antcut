use antcut_intent_contract::*;
use serde_json::{json, Value};
use std::collections::{BTreeMap, BTreeSet};

fn set<T: Ord>(a: impl IntoIterator<Item = T>) -> BTreeSet<T> {
    a.into_iter().collect()
}
fn ids(a: &[&str]) -> BTreeSet<String> {
    set(a.iter().map(|s| s.to_string()))
}
fn lane(track: Track, lane: &str) -> Lane {
    Lane {
        track,
        lane: lane.into(),
    }
}
fn clip<'a>(d: &'a Value, id: &str) -> &'a Value {
    d["clips"]
        .as_array()
        .unwrap()
        .iter()
        .find(|c| c["id"] == id)
        .unwrap()
}
fn clip_mut<'a>(d: &'a mut Value, id: &str) -> &'a mut Value {
    d["clips"]
        .as_array_mut()
        .unwrap()
        .iter_mut()
        .find(|c| c["id"] == id)
        .unwrap()
}
fn base() -> Value {
    let mut assets = vec![];
    let mut clips = vec![];
    for n in 1..=4 {
        assets.push(json!({"id":format!("A{n}"),"kind":"video","durationMs":4000,"width":1920,"height":1080,"fps":30,"hasAudio":true,"path":format!("synthetic-{n}.mp4"),"unknownAssetMetadata":{"raw":[1,"保留"]}}));
        clips.push(json!({"id":format!("s{n}"),"assetId":format!("A{n}"),"track":"video","inMs":0,"durationMs":2000,"startMs":(n-1)*2000,"volume":1,"futureEffect":{"unknown":[]}}));
    }
    assets.push(json!({"id":"M1","kind":"audio","durationMs":10000,"hasAudio":true,"path":"fixture-music.wav"}));
    clips.push(json!({"id":"music1","assetId":"M1","track":"audio","videoLane":"bg","startMs":0,"inMs":0,"durationMs":2000,"volume":1,"plugin":{"mixed":true}}));
    clips.push(json!({"id":"music2","assetId":"M1","track":"audio","videoLane":"bg","startMs":2000,"inMs":2000,"durationMs":2000,"volume":1}));
    clips.push(json!({"id":"voice1","assetId":"M1","track":"voice","startMs":1000,"inMs":1000,"durationMs":500,"volume":1}));
    clips.push(json!({"id":"cap1","track":"subtitle","assetId":"","startMs":1000,"inMs":0,"durationMs":800,"text":"真实售价 39 元","outlineColor":"#123456","outlineWidth":3,"futureCaption":true}));
    clips.push(json!({"id":"cap2","track":"subtitle","assetId":"","startMs":5000,"inMs":0,"durationMs":900,"text":"步骤三","color":"#ffffff"}));
    json!({"id":"project-A","revision":18,"createdAt":"old","updatedAt":"old","openedAt":"old","name":"private test project","fps":30,"formatManual":true,"width":1920,"height":1080,"assets":assets,"clips":clips,"newFutureDocumentProperty":{"x":null,"y":[1,2,3]}})
}
fn field(id: &str, key: &str, v: Value) -> Condition {
    Condition::ClipFields {
        clip_id: id.into(),
        fields: BTreeMap::from([(key.into(), v)]),
    }
}
fn conditions(id: &str, p: Value) -> Condition {
    Condition::ClipFields {
        clip_id: id.into(),
        fields: p.as_object().unwrap().clone().into_iter().collect(),
    }
}
fn bind(
    d: &Value,
    target: &[&str],
    ops: &[Capability],
    required: Vec<Condition>,
    kind: Kind,
) -> Guard {
    let allowed = ids(target);
    let mut lanes = BTreeSet::new();
    let mut assets = BTreeSet::new();
    for c in d["clips"].as_array().unwrap() {
        if !allowed.contains(c["id"].as_str().unwrap()) {
            continue;
        }
        lanes.insert(Lane {
            track: serde_json::from_value(c["track"].clone()).unwrap(),
            lane: c["videoLane"].as_str().unwrap_or("").into(),
        });
        if let Some(a) = c["assetId"].as_str().filter(|s| !s.is_empty()) {
            assets.insert(a.into());
        }
    }
    Guard {
        schema_version: VERSION,
        binding: Binding {
            project_id: d["id"].as_str().unwrap().into(),
            revision: d["revision"].as_i64().unwrap(),
            turn_id: "turn-1".into(),
        },
        snapshot_hash: fingerprint(d),
        authorized_kind: kind,
        selected_ids: ids(&["s1"])
            .intersection(
                &d["clips"]
                    .as_array()
                    .unwrap()
                    .iter()
                    .map(|c| c["id"].as_str().unwrap().to_owned())
                    .collect(),
            )
            .cloned()
            .collect(),
        playhead_ms: 0,
        allowed_clips: allowed,
        allowed_assets: assets,
        allowed_lanes: lanes,
        allowed_ops: set(ops.iter().copied()),
        preserve: Preserve::default(),
        caption_evidence: required
            .iter()
            .filter_map(|c| match c {
                Condition::ClipFields { clip_id, fields } => {
                    fields.get("text").and_then(Value::as_str).map(|t| {
                        (
                            clip_id.clone(),
                            CaptionEvidence {
                                exact_text: t.into(),
                                provenance: TextProvenance::UserSupplied,
                            },
                        )
                    })
                }
                _ => None,
            })
            .collect(),
        required_conditions: required,
        allow_proven_noop: false,
        export: if matches!(kind, Kind::Export | Kind::EditAndExport) {
            Some(ExportTicket {
                ticket_id: "host-created-temp-output".into(),
                format: Format::Mp4,
            })
        } else {
            None
        },
    }
}
fn plan(g: &Guard, cmds: Vec<Command>) -> Intent {
    Intent {
        schema_version: 1,
        binding: g.binding.clone(),
        kind: g.authorized_kind,
        objective: "完成指定修改，保护其他内容".into(),
        target_ids: if matches!(g.authorized_kind, Kind::Edit | Kind::EditAndExport) {
            g.allowed_clips.clone()
        } else {
            BTreeSet::new()
        },
        commands: cmds,
        postconditions: g.required_conditions.clone(),
        export_ticket_id: g.export.as_ref().map(|v| v.ticket_id.clone()),
        clarification: None,
    }
}
fn trim(id: &str, in_ms: i64, duration_ms: i64) -> Command {
    Command::Trim {
        clip_id: id.into(),
        in_ms,
        duration_ms,
    }
}
fn vol(id: &str, gain: f64) -> Command {
    Command::Volume {
        clip_id: id.into(),
        gain,
    }
}
fn remove(id: &str) -> Command {
    Command::Remove { clip_id: id.into() }
}
fn cap(id: &str, text: &str) -> Command {
    Command::CaptionText {
        clip_id: id.into(),
        text: text.into(),
    }
}
fn reject(g: &Guard, p: &Intent, d: &Value, why: Failure) {
    assert_eq!(validate(g, p, d).unwrap_err(), why)
}
fn unchanged(b: &Value, a: &Value, except: &[&str]) {
    for (key, value) in b.as_object().unwrap() {
        if key != "clips" && key != "revision" {
            assert_eq!(value, &a[key], "root {key} changed")
        }
    }
    for c in b["clips"].as_array().unwrap() {
        let id = c["id"].as_str().unwrap();
        if !except.contains(&id) {
            assert_eq!(c, clip(a, id), "protected {id} changed")
        }
    }
}

#[test]
fn bounded_complex_language_fixture_replays() {
    // These plans are manually authored offline, not NLP outputs. Host guards
    // use the known user's intended target/constraints as independent fixtures.
    let cases: Value =
        serde_json::from_str(include_str!("../fixtures/complex-replays.json")).unwrap();
    let d = base();
    let mut positives = 0;
    let mut clarifications = 0;
    for c in cases.as_array().unwrap() {
        let target = c["targets"]
            .as_array()
            .unwrap()
            .iter()
            .map(|s| s.as_str().unwrap())
            .collect::<Vec<_>>();
        let ops: Vec<Capability> = serde_json::from_value(c["ops"].clone()).unwrap();
        let required: Vec<Condition> = serde_json::from_value(c["required"].clone()).unwrap();
        let mut g = bind(&d, &target, &ops, required, Kind::Edit);
        for existing in d["clips"].as_array().unwrap() {
            let id = existing["id"].as_str().unwrap();
            if !target.contains(&id) {
                g.preserve.clips.insert(id.into());
            }
        }
        let cmds: Vec<Command> = serde_json::from_value(c["commands"].clone()).unwrap();
        let mut p = plan(&g, cmds);
        p.objective = c["prompt"].as_str().unwrap().into();
        if c["result"] == "clarify" {
            p.kind = Kind::Clarify;
            p.clarification = Some("请确认需要剪辑的区间或对象".into());
            p.postconditions.clear();
            p.target_ids.clear();
        }
        let out = validate(&g, &p, &d).unwrap_or_else(|e| panic!("{} {e:?}", p.objective));
        if c["result"] == "edit" {
            assert_eq!(out.disposition, Disposition::Proposed);
            assert!(!out.steps.is_empty());
            unchanged(&d, &out.planned_document, &target);
            positives += 1;
        } else {
            assert_eq!(out.disposition, Disposition::NeedsClarification);
            assert_eq!(out.planned_document, d);
            clarifications += 1;
        }
    }
    assert_eq!((positives, clarifications), (9, 5));
}
#[test]
fn strict_schema_rejects_untyped_fields() {
    let v = json!({"op":"remove","clip_id":"s1","ripple":true});
    assert!(serde_json::from_value::<Command>(v).is_err());
    for op in [
        "removeAssets",
        "pasteClip",
        "newProject",
        "upload",
        "addLibraryAudio",
        "split",
        "setSpeed",
        "export",
        "unknown",
    ] {
        assert!(serde_json::from_value::<Command>(json!({"op":op,"clip_id":"s1"})).is_err());
    }
    assert!(
        serde_json::from_str::<Command>(r#"{"op":"remove","clip_id":"s1","clip_id":"s2"}"#)
            .is_err()
    );
    assert!(serde_json::from_value::<Command>(
        json!({"op":"trim","clip_id":"s2","in_ms":1.4,"duration_ms":1000})
    )
    .is_err());
}
#[test]
fn query_output_and_clarification_are_separate_authority() {
    let d = base();
    let g = bind(&d, &["s1"], &[], vec![], Kind::Query);
    let mut p = plan(&g, vec![]);
    p.objective = "如果删掉第三段会怎样？".into();
    assert_eq!(
        validate(&g, &p, &d).unwrap().disposition,
        Disposition::ReadOnly
    );
    p.commands.push(remove("s1"));
    reject(&g, &p, &d, Failure::NoAuthority);
    p.commands.clear();
    p.kind = Kind::Edit;
    reject(&g, &p, &d, Failure::NoAuthority);
    p.kind = Kind::Query;
    p.export_ticket_id = Some("fake".into());
    reject(&g, &p, &d, Failure::NoAuthority);
    p.kind = Kind::Clarify;
    p.export_ticket_id = None;
    p.clarification = Some("请确认目标".into());
    assert_eq!(
        validate(&g, &p, &d).unwrap().disposition,
        Disposition::NeedsClarification
    );
    p.commands.push(remove("s1"));
    reject(&g, &p, &d, Failure::NoAuthority);
    let mut p = plan(&g, vec![]);
    p.kind = Kind::Blocked;
    p.clarification = Some("不允许修改".into());
    assert_eq!(
        validate(&g, &p, &d).unwrap().disposition,
        Disposition::Blocked
    );
}
#[test]
fn cross_project_stale_wrong_selection_and_alias() {
    let d = base();
    let g = bind(
        &d,
        &["s3"],
        &[Capability::Volume],
        vec![field("s3", "volume", json!(0))],
        Kind::Edit,
    );
    let p = plan(&g, vec![vol("s3", 0.0)]);
    assert_eq!(validate(&g, &p, &d).unwrap().steps.len(), 1);
    let mut wrong = p.clone();
    wrong.binding.project_id = "project-B".into();
    reject(&g, &wrong, &d, Failure::Binding);
    let mut new = d.clone();
    new["revision"] = json!(19);
    reject(&g, &p, &new, Failure::Stale);
    let mut new = d.clone();
    clip_mut(&mut new, "s2")["volume"] = json!(0.5);
    reject(&g, &p, &new, Failure::Stale);
    let mut p2 = p.clone();
    p2.commands = vec![vol("s1", 0.0)];
    reject(&g, &p2, &d, Failure::OutsideScope);
    let mut p2 = p.clone();
    p2.target_ids = ids(&["s999"]);
    reject(&g, &p2, &d, Failure::OutsideScope);
    let mut p2 = p.clone();
    p2.binding.turn_id = "previous turn".into();
    reject(&g, &p2, &d, Failure::Binding);
    let mut other = d.clone();
    other["id"] = json!("project-B");
    reject(&g, &p, &other, Failure::Binding);
}
#[test]
fn constrained_multistep_and_truthful_partial() {
    let d = base();
    let g = bind(
        &d,
        &["s2", "s3"],
        &[Capability::Volume, Capability::Trim],
        vec![
            field("s2", "volume", json!(0)),
            conditions("s3", json!({"inMs":200,"durationMs":1200})),
        ],
        Kind::Edit,
    );
    let p = plan(&g, vec![vol("s2", 0.0), trim("s3", 200, 1200)]);
    let v = validate(&g, &p, &d).unwrap();
    let mut j = Journal::default();
    assert_eq!(next(&v, &d, &j, false).unwrap(), Next::Apply { index: 0 });
    assert_eq!(
        next(&v, &d, &j, true).unwrap(),
        Next::Cancelled { committed: 0 }
    );
    let mut first = d.clone();
    clip_mut(&mut first, "s2")["volume"] = json!(0);
    first["revision"] = json!(19);
    let receipt = verify_step(&v, &d, &first, &j, 0).unwrap();
    j.verified.push(receipt);
    assert_eq!(
        next(&v, &first, &j, false).unwrap(),
        Next::Apply { index: 1 }
    );
    assert_eq!(
        next(&v, &first, &j, true).unwrap(),
        Next::Partial {
            committed: 1,
            reason: "cancelled".into()
        }
    );
    assert_eq!(
        failure_after_prefix(&v, &first, &j, "timeout").unwrap(),
        Next::Partial {
            committed: 1,
            reason: "timeout".into()
        }
    );
    let mut human = first.clone();
    clip_mut(&mut human, "cap1")["text"] = json!("手工修正");
    human["revision"] = json!(20);
    assert_eq!(next(&v, &human, &j, false), Err(Failure::Stale));
    assert_eq!(
        failure_after_prefix(&v, &human, &j, "timeout").unwrap(),
        Next::Partial {
            committed: 1,
            reason: "verified historical prefix; current project changed; replan required".into()
        }
    );
    // Stale actual document from unrelated manual edit cannot be a success receipt.
    assert_eq!(
        verify_step(&v, &first, &human, &j, 1),
        Err(Failure::UnexpectedAfter)
    );
    let last = v.planned_document.clone();
    let rec = verify_step(&v, &first, &last, &j, 1).unwrap();
    j.verified.push(rec);
    assert_eq!(
        next(&v, &last, &j, false).unwrap(),
        Next::Verified { edits: 2 }
    );
    assert_eq!(
        next(&v, &last, &j, true).unwrap(),
        Next::Verified { edits: 2 }
    );
    assert!(failure_after_prefix(&v, &last, &j, "timeout").is_err());
    // Retry after reboot requires same exact receipt, not just job id or current state.
    let j2: Journal = serde_json::from_value(serde_json::to_value(&j).unwrap()).unwrap();
    assert_eq!(
        next(&v, &last, &j2, false).unwrap(),
        Next::Verified { edits: 2 }
    );
    let mut forged = j2.clone();
    forged.verified[0].project_id = "project-B".into();
    assert_eq!(
        next(&v, &last, &forged, false),
        Err(Failure::UncertainJournal)
    );
    let mut old = j2;
    old.legacy_applied.insert("turn-1/1".into());
    assert_eq!(next(&v, &last, &old, false), Err(Failure::UncertainJournal));
    assert_eq!(
        next(&v, &last, &Journal::default(), false),
        Err(Failure::Stale)
    );
}
#[test]
fn native_import_null_format_flags_preserve_exact_mute_receipt() {
    // Edit::addAsset's first-video metadata initialization can materialize
    // formatManual:null. Model an imported row split at its native boundary;
    // the second visual clip is the only authorised mute target.
    for (manual, automatic) in [
        (Some(Value::Null), None),
        (Some(Value::Null), Some(Value::Null)),
        (Some(Value::Null), Some(json!(true))),
        (None, Some(Value::Null)),
        (Some(json!(true)), Some(Value::Null)),
        (Some(Value::Null), Some(json!(false))),
    ] {
        let mut d = base();
        let root = d.as_object_mut().unwrap();
        match manual {
            Some(v) => { root.insert("formatManual".into(), v); }
            None => { root.remove("formatManual"); }
        }
        match automatic {
            Some(v) => { root.insert("fpsAutomatic".into(), v); }
            None => { root.remove("fpsAutomatic"); }
        }
        let old = clip(&d, "s2").clone();
        let mut tail = old.clone();
        tail["id"] = json!("s2-tail");
        tail["inMs"] = json!(1000);
        tail["durationMs"] = json!(1000);
        tail["startMs"] = json!(3000);
        clip_mut(&mut d, "s2")["durationMs"] = json!(1000);
        d["clips"].as_array_mut().unwrap().insert(2, tail);
        let untouched = d.clone();
        let mut g = bind(&d, &["s2"], &[Capability::Volume],
            vec![field("s2", "volume", json!(0))], Kind::Edit);
        g.preserve.project_fields = ids(&["formatManual", "fpsAutomatic", "fps"]);
        for c in d["clips"].as_array().unwrap() {
            if c["id"] != "s2" {
                g.preserve.clips.insert(c["id"].as_str().unwrap().into());
            }
        }
        let p = plan(&g, vec![vol("s2", 0.0)]);
        let v = validate(&g, &p, &d).unwrap();
        assert_eq!(d, untouched, "preflight changed native snapshot");
        assert_eq!(v.steps.len(), 1);
        assert_eq!(v.steps[0].native_command, json!({"type":"volume","clipId":"s2","volume":0.0}));
        let mut expected = d.clone();
        expected["revision"] = json!(19);
        clip_mut(&mut expected, "s2")["volume"] = json!(0.0);
        // Volume changes only gain; preserve optional audioDetached exactly
        // along with the formatting flags and split child.
        assert!(verify_step(&v, &d, &expected, &Journal::default(), 0).is_ok());
        unchanged(&d, &expected, &["s2"]);
        assert_eq!(fingerprint(&expected), v.final_hash);
        if d["formatManual"].is_null() && d.get("formatManual").is_some() {
            let mut removed = expected.clone();
            removed.as_object_mut().unwrap().remove("formatManual");
            assert_ne!(fingerprint(&removed), v.final_hash);
            assert_eq!(verify_step(&v, &d, &removed, &Journal::default(), 0),
                Err(Failure::UnexpectedAfter));
        }
    }
}

#[test]
fn native_import_null_format_flags_do_not_relax_other_type_guards() {
    for (field_name, bad) in [
        ("formatManual", json!("automatic")),
        ("formatManual", json!(17)),
        ("fpsAutomatic", json!([])),
        ("fpsAutomatic", json!("false")),
    ] {
        let mut d = base();
        d[field_name] = bad;
        let g = bind(&d, &["s2"], &[Capability::Volume], vec![], Kind::Edit);
        reject(&g, &plan(&g, vec![vol("s2", 0.0)]), &d, Failure::InvalidDocument);
    }
    let mut d = base();
    d["formatManual"] = Value::Null;
    clip_mut(&mut d, "s2")["disabled"] = Value::Null;
    let g = bind(&d, &["s2"], &[Capability::Volume], vec![], Kind::Edit);
    reject(&g, &plan(&g, vec![vol("s2", 0.0)]), &d, Failure::InvalidDocument);
    let mut d = base();
    d["formatManual"] = Value::Null;
    d["assets"][1]["hasAudio"] = json!(false);
    let g = bind(&d, &["s2"], &[Capability::Volume], vec![], Kind::Edit);
    reject(&g, &plan(&g, vec![vol("s2", 0.0)]), &d, Failure::Unsupported);
}

#[test]
fn fail_closed_on_bad_after_and_binding_even_same_revision() {
    let d = base();
    let g = bind(
        &d,
        &["s2"],
        &[Capability::Volume],
        vec![field("s2", "volume", json!(0.5))],
        Kind::Edit,
    );
    let p = plan(&g, vec![vol("s2", 0.5)]);
    let v = validate(&g, &p, &d).unwrap();
    let j = Journal::default();
    let mut a = v.planned_document.clone();
    clip_mut(&mut a, "s4")["inMs"] = json!(2);
    assert_eq!(
        verify_step(&v, &d, &a, &j, 0),
        Err(Failure::UnexpectedAfter)
    );
    let mut a = v.planned_document.clone();
    a["assets"][1]["path"] = json!("changed.mov");
    assert_eq!(
        verify_step(&v, &d, &a, &j, 0),
        Err(Failure::UnexpectedAfter)
    );
    let mut a = v.planned_document.clone();
    a["id"] = json!("other");
    assert_eq!(verify_step(&v, &d, &a, &j, 0), Err(Failure::Binding));
    let mut a = v.planned_document.clone();
    a["updatedAt"] = json!("real native timestamp");
    a["openedAt"] = json!("reopen later");
    clip_mut(&mut a, "s2")["volume"] = json!(0.5);
    assert!(verify_step(&v, &d, &a, &j, 0).is_ok());
}
#[test]
fn preserve_source_facts_caption_and_audio() {
    let d = base();
    let mut g = bind(
        &d,
        &["s3"],
        &[Capability::Trim, Capability::Volume],
        vec![field("s3", "durationMs", json!(1000))],
        Kind::Edit,
    );
    g.preserve.source_spans.push(SourceSpan {
        clip_id: "s3".into(),
        asset_id: "A3".into(),
        in_ms: 800,
        out_ms: 1600,
    });
    let p = plan(&g, vec![trim("s3", 0, 1000)]);
    reject(&g, &p, &d, Failure::Protected);
    let p = plan(&g, vec![trim("s3", 700, 1000)]);
    assert!(validate(&g, &p, &d).is_ok());
    // Preserve spoken audio gain as well as source range when user says "原话".
    g.preserve.fields.insert("s3".into(), ids(&["volume"]));
    let p = plan(&g, vec![vol("s3", 0.0), trim("s3", 700, 1000)]);
    reject(&g, &p, &d, Failure::Protected);
    let mut g = bind(
        &d,
        &["cap1"],
        &[Capability::CaptionText],
        vec![field("cap1", "text", json!("真实售价 23 元"))],
        Kind::Edit,
    );
    g.preserve.fields.insert(
        "cap1".into(),
        ids(&[
            "startMs",
            "inMs",
            "durationMs",
            "outlineColor",
            "outlineWidth",
            "futureCaption",
        ]),
    );
    g.preserve.lanes.insert(lane(Track::Audio, "bg"));
    g.preserve.clips.insert("cap2".into());
    let p = plan(&g, vec![cap("cap1", "真实售价 23 元")]);
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(clip(&v.planned_document, "cap1")["text"], "真实售价 23 元");
    unchanged(&d, &v.planned_document, &["cap1"]);
    let mut p2 = p.clone();
    p2.commands = vec![cap("cap1", "真实售价 99 元")];
    reject(&g, &p2, &d, Failure::UnverifiedFact);
}
#[test]
fn lane_scope_all_affected_and_multitrack_safety() {
    let d = base();
    let g = bind(
        &d,
        &["music1", "music2"],
        &[Capability::TrackEnabled],
        vec![
            field("music1", "disabled", json!(true)),
            field("music2", "disabled", json!(true)),
        ],
        Kind::Edit,
    );
    let c = Command::TrackEnabled {
        lane: lane(Track::Audio, "bg"),
        enabled: false,
    };
    let p = plan(&g, vec![c.clone()]);
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(v.steps[0].changed_ids, ids(&["music1", "music2"]));
    unchanged(&d, &v.planned_document, &["music1", "music2"]);
    let g2 = bind(
        &d,
        &["music1"],
        &[Capability::TrackEnabled],
        vec![field("music1", "disabled", json!(true))],
        Kind::Edit,
    );
    reject(&g2, &plan(&g2, vec![c]), &d, Failure::OutsideScope);
    let mut p2 = p.clone();
    p2.commands = vec![Command::TrackEnabled {
        lane: lane(Track::Voice, ""),
        enabled: false,
    }];
    reject(&g, &p2, &d, Failure::OutsideScope);
}
#[test]
fn only_proven_already_satisfied_and_no_false_completed() {
    let mut d = base();
    clip_mut(&mut d, "s2")["volume"] = json!(0);
    let mut g = bind(
        &d,
        &["s2"],
        &[Capability::Volume],
        vec![field("s2", "volume", json!(0))],
        Kind::Edit,
    );
    let p = plan(&g, vec![vol("s2", 0.0)]);
    reject(&g, &p, &d, Failure::UnprovenNoop);
    g.allow_proven_noop = true;
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(v.disposition, Disposition::AlreadySatisfied);
    assert!(v.steps.is_empty());
    assert_eq!(
        next(&v, &d, &Journal::default(), false).unwrap(),
        Next::AlreadySatisfied
    );
    let mut fake = g.clone();
    fake.required_conditions.clear();
    let mut p = plan(&fake, vec![vol("s2", 0.0)]);
    p.postconditions.push(field("s2", "volume", json!(0)));
    reject(&fake, &p, &d, Failure::UnprovenNoop);
    let p = plan(&g, vec![vol("s2", 0.5), vol("s2", 0.0)]);
    reject(&g, &p, &d, Failure::UnprovenNoop);
    let mut g = bind(
        &d,
        &["s2"],
        &[Capability::Volume],
        vec![field("s2", "volume", json!(0.5))],
        Kind::Edit,
    );
    g.allow_proven_noop = true;
    let mut p = plan(&g, vec![]);
    p.target_ids.clear();
    reject(&g, &p, &d, Failure::Postcondition);
    let g = bind(&d, &["s2"], &[Capability::Volume], vec![], Kind::Edit);
    reject(
        &g,
        &plan(&g, vec![vol("s2", 0.5)]),
        &d,
        Failure::Postcondition,
    );
}
#[test]
fn separate_export_authority_and_known_artifact_retry() {
    let d = base();
    let g = bind(
        &d,
        &[],
        &[],
        vec![Condition::FilmDuration {
            min_ms: 8000,
            max_ms: 8000,
        }],
        Kind::Export,
    );
    let p = plan(&g, vec![]);
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(v.planned_document, d);
    let mut j = Journal::default();
    assert_eq!(next(&v, &d, &j, false).unwrap(), Next::Export);
    let mut artifact = HostArtifact {
        project_id: "project-A".into(),
        plan_hash: v.plan_hash.clone(),
        revision: v.final_revision,
        document_hash: v.final_hash.clone(),
        ticket_id: "host-created-temp-output".into(),
        format: Format::Mp4,
        bytes: 1000,
        duration_ms: 8000,
        sha256: "c".repeat(64),
        decoded_ok: false,
    };
    assert_eq!(
        confirm_export(&v, &d, &j, &artifact),
        Err(Failure::InvalidArtifact)
    );
    artifact.decoded_ok = true;
    artifact.ticket_id = "planner-output".into();
    assert_eq!(
        confirm_export(&v, &d, &j, &artifact),
        Err(Failure::InvalidArtifact)
    );
    artifact.ticket_id = "host-created-temp-output".into();
    artifact.duration_ms = i64::MAX;
    assert_eq!(
        confirm_export(&v, &d, &j, &artifact),
        Err(Failure::InvalidArtifact)
    );
    artifact.duration_ms = 8000;
    assert_eq!(
        confirm_export(&v, &d, &j, &artifact).unwrap(),
        Next::Verified { edits: 0 }
    );
    j.artifact = Some(artifact);
    assert_eq!(
        next(&v, &d, &j, false).unwrap(),
        Next::Verified { edits: 0 }
    );
    let mut g = bind(
        &d,
        &["s1"],
        &[Capability::Volume],
        vec![field("s1", "volume", json!(0))],
        Kind::Edit,
    );
    let mut p = plan(&g, vec![vol("s1", 0.0)]);
    p.export_ticket_id = Some("anything.mp4".into());
    reject(&g, &p, &d, Failure::NoAuthority);
    g.authorized_kind = Kind::EditAndExport;
    g.export = Some(ExportTicket {
        ticket_id: "artifact1".into(),
        format: Format::Mp4,
    });
    let p = plan(&g, vec![vol("s1", 0.0)]);
    let v = validate(&g, &p, &d).unwrap();
    let mut j = Journal::default();
    let a = v.planned_document.clone();
    j.verified.push(verify_step(&v, &d, &a, &j, 0).unwrap());
    assert_eq!(next(&v, &a, &j, false).unwrap(), Next::Export);
    assert_eq!(
        next(&v, &a, &j, true).unwrap(),
        Next::Partial {
            committed: 1,
            reason: "cancelled".into()
        }
    );
}
#[test]
fn assembled_primary_order_and_output_protects_three_steps() {
    let mut d = base();
    d["clips"].as_array_mut().unwrap().truncate(4);
    let mut g = bind(
        &d,
        &["s1", "s2", "s3", "s4"],
        &[Capability::AssemblePrimary],
        vec![
            Condition::FilmDuration {
                min_ms: 6000,
                max_ms: 6000,
            },
            Condition::PrimaryOrder {
                clip_ids: vec!["s1".into(), "s3".into(), "s4".into()],
            },
            Condition::PrimaryContinuous,
        ],
        Kind::Edit,
    );
    // Correct three-step sequence skips intentionally bad take s2.
    g.preserve.source_spans.push(SourceSpan {
        clip_id: "s3".into(),
        asset_id: "A3".into(),
        in_ms: 0,
        out_ms: 2000,
    });
    let segs = [("s1", "A1"), ("s3", "A3"), ("s4", "A4")]
        .into_iter()
        .map(|(c, a)| Segment {
            clip_id: c.into(),
            asset_id: a.into(),
            in_ms: 0,
            duration_ms: 2000,
        })
        .collect();
    let p = plan(&g, vec![Command::AssemblePrimary { segments: segs }]);
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(clip(&v.planned_document, "s3")["startMs"], 2000);
    assert_eq!(v.planned_document["clips"].as_array().unwrap().len(), 3);
    let mut p2 = p.clone();
    if let Command::AssemblePrimary { segments } = &mut p2.commands[0] {
        segments.swap(0, 2);
    }
    reject(&g, &p2, &d, Failure::Postcondition);
    let mut g2 = g.clone();
    g2.preserve.clips.insert("s2".into());
    reject(&g2, &p, &d, Failure::Protected);
    let mut p2 = p.clone();
    if let Command::AssemblePrimary { segments } = &mut p2.commands[0] {
        segments[0].asset_id = "A2".into();
    }
    reject(&g, &p2, &d, Failure::OutsideScope);
    d["markers"] = json!([{"id":"m","atMs":1000}]);
    g.snapshot_hash = fingerprint(&d);
    reject(&g, &p, &d, Failure::Unsupported);
}
#[test]
fn property_many_bounded_plans_and_malformed_numeric() {
    let mut seed = 0x45a1_b677_c8a1_41c5u64;
    fn roll(seed: &mut u64) -> u64 {
        *seed ^= *seed << 13;
        *seed ^= *seed >> 7;
        *seed ^= *seed << 17;
        *seed
    }
    for n in 0..512 {
        let d = base();
        let id = format!("s{}", roll(&mut seed) % 4 + 1);
        let offset = (roll(&mut seed) % 1900) as i64 + 1;
        let len = (roll(&mut seed) % (2001 - offset) as u64) as i64 + 1;
        let len = len.min(2000 - offset);
        let g = bind(
            &d,
            &[&id],
            &[Capability::Trim],
            vec![conditions(&id, json!({"inMs":offset,"durationMs":len}))],
            Kind::Edit,
        );
        let p = plan(&g, vec![trim(&id, offset, len)]);
        let got = validate(&g, &p, &d).unwrap();
        assert_eq!(clip(&got.planned_document, &id)["inMs"], offset);
        assert_eq!(clip(&got.planned_document, &id)["durationMs"], len);
        unchanged(&d, &got.planned_document, &[&id]);
        let mut p2 = p.clone();
        p2.commands = vec![trim(&id, offset, 2001 - offset)];
        reject(&g, &p2, &d, Failure::InvalidRange);
        let mut p2 = p.clone();
        p2.commands = vec![trim(&id, i64::MAX, len)];
        reject(&g, &p2, &d, Failure::InvalidRange);
        if n % 32 == 0 {
            let mut malformed = d.clone();
            malformed["clips"]
                .as_array_mut()
                .unwrap()
                .push(clip(&d, &id).clone());
            let mut g2 = g.clone();
            g2.snapshot_hash = fingerprint(&malformed);
            reject(&g2, &p, &malformed, Failure::InvalidDocument)
        }
    }
}
#[test]
fn legacy_unsupported_features_never_silently_degrade() {
    let mut d = base();
    let g0 = bind(
        &d,
        &["s1"],
        &[Capability::Trim],
        vec![field("s1", "durationMs", json!(1500))],
        Kind::Edit,
    );
    let mut p = plan(&g0, vec![trim("s1", 0, 1500)]);
    for (key, value) in [
        ("speed", json!(0.5)),
        ("pairId", json!("voice-object")),
        ("audioDetached", json!(true)),
        ("generatedState", json!({})),
    ] {
        let mut d2 = d.clone();
        clip_mut(&mut d2, "s1")[key] = value;
        let mut g = g0.clone();
        g.snapshot_hash = fingerprint(&d2);
        reject(&g, &p, &d2, Failure::Unsupported)
    }
    p.commands = vec![trim("s1", 0, 3000)];
    reject(&g0, &p, &d, Failure::InvalidRange);
    clip_mut(&mut d, "cap1")["autoReadingMs"] = json!(800);
    let g = bind(
        &d,
        &["cap1"],
        &[Capability::CaptionText],
        vec![field("cap1", "text", json!("短句"))],
        Kind::Edit,
    );
    // Explicit literal text with exact current caption timing is now
    // supported even on an automatically timed native caption.
    let v = validate(&g, &plan(&g, vec![cap("cap1", "短句")]), &d).unwrap();
    assert_eq!(clip(&v.planned_document, "cap1")["durationMs"], 800);
    assert_eq!(clip(&v.planned_document, "cap1")["startMs"], 1000);
    assert!(clip(&v.planned_document, "cap1")
        .get("autoReadingMs")
        .is_none());
    assert_eq!(v.steps[0].native_command["durationMs"], 800);

    clip_mut(&mut d, "cap1")["autoReadingMs"] = json!(1200);
    let g = bind(
        &d,
        &["cap1"],
        &[Capability::CaptionText],
        vec![field("cap1", "text", json!("短句"))],
        Kind::Edit,
    );
    let v = validate(&g, &plan(&g, vec![cap("cap1", "短句")]), &d).unwrap();
    assert_eq!(clip(&v.planned_document, "cap1")["durationMs"], 800);
    assert_eq!(clip(&v.planned_document, "cap1")["autoReadingMs"], 1200);
    assert!(v.steps[0].native_command.get("durationMs").is_none());
}

#[test]
fn literal_caption_preserves_manual_marker_shape_and_pins_only_genuine_auto() {
    // The literal text is supplied by the owner. Missing and explicit null
    // are distinct in exact planned/native fingerprints and receipts, even
    // though neither marker grants automatic duration authority.
    for marker in [None, Some(Value::Null), Some(json!(0)), Some(json!(1200)), Some(json!(800))] {
        let mut d = base();
        let row = clip_mut(&mut d, "cap1").as_object_mut().unwrap();
        row.insert("userFacts".into(), json!({"price":23,"note":null,"nested":{"keep":[1,"完整"]}}));
        if let Some(value) = marker.clone() {
            row.insert("autoReadingMs".into(), value);
        } else {
            row.remove("autoReadingMs");
        }
        let text = "实际售价 23 元";
        let pin = marker == Some(json!(800));
        let g = bind(&d, &["cap1"], &[Capability::CaptionText],
            vec![field("cap1","text",json!(text))], Kind::Edit);
        let v = validate(&g, &plan(&g, vec![cap("cap1",text)]), &d).unwrap();
        let mut expected = d.clone();
        let next = clip_mut(&mut expected,"cap1").as_object_mut().unwrap();
        next.insert("text".into(),json!(text));
        if pin {
            next.remove("autoReadingMs");
            assert_eq!(v.steps[0].native_command["durationMs"],800);
        } else {
            assert!(v.steps[0].native_command.get("durationMs").is_none());
        }
        assert_eq!(clip(&v.planned_document,"cap1"),clip(&expected,"cap1"));
        for untouched in ["cap2","s1","music1","voice1"] {
            assert_eq!(clip(&v.planned_document,untouched),clip(&d,untouched));
        }
        assert_eq!(v.planned_document["assets"],d["assets"]);
        // Exact proofs must not collapse absent into null (or vice versa).
        let mut forged = v.planned_document.clone();
        let forged_row=clip_mut(&mut forged,"cap1").as_object_mut().unwrap();
        if forged_row.contains_key("autoReadingMs") {
            forged_row.remove("autoReadingMs");
        } else {
            forged_row.insert("autoReadingMs".into(),Value::Null);
        }
        assert_ne!(fingerprint(&forged),fingerprint(&v.planned_document));
    }
}

#[test]
fn numeric_caption_needs_independent_evidence_and_not_an_asr_guess() {
    let d = base();
    let mut g = bind(
        &d,
        &["cap1"],
        &[Capability::CaptionText],
        vec![field("cap1", "text", json!("真实售价 23 元"))],
        Kind::Edit,
    );
    let p = plan(&g, vec![cap("cap1", "真实售价 23 元")]);
    assert!(validate(&g, &p, &d).is_ok());
    g.caption_evidence.clear();
    reject(&g, &p, &d, Failure::UnverifiedFact);
    g.caption_evidence.insert(
        "cap1".into(),
        CaptionEvidence {
            exact_text: "真实售价 23 元".into(),
            provenance: TextProvenance::UnverifiedAsr,
        },
    );
    reject(&g, &p, &d, Failure::UnverifiedFact);
    let source = SourceSpan {
        clip_id: "s2".into(),
        asset_id: "A2".into(),
        in_ms: 100,
        out_ms: 700,
    };
    g.caption_evidence.get_mut("cap1").unwrap().provenance = TextProvenance::VerifiedSource {
        source,
        sha256: "a".repeat(64),
    };
    assert!(validate(&g, &p, &d).is_ok()); // Source is *host-attested*, not ASR truth inferred by Rust.
    let mut changed = d.clone();
    clip_mut(&mut changed, "s2")["volume"] = json!(0);
    let mut g2 = g.clone();
    g2.snapshot_hash = fingerprint(&changed);
    reject(&g2, &p, &changed, Failure::UnverifiedFact);
}

#[test]
fn native_derived_defaults_are_exact_and_never_a_fake_edit() {
    let d = base();
    let g = bind(
        &d,
        &["s1"],
        &[Capability::Trim],
        vec![field("s1", "durationMs", json!(900))],
        Kind::Edit,
    );
    let v = validate(&g, &plan(&g, vec![trim("s1", 0, 900)]), &d).unwrap();
    let c = clip(&v.planned_document, "s1");
    assert!(c.get("speed").unwrap().is_null());
    assert_eq!(c["sourceDurationMs"], 900);
    // A second move is still valid with the native legacy null representation.
    let d = v.planned_document;
    let g = bind(
        &d,
        &["s1"],
        &[Capability::Trim],
        vec![field("s1", "durationMs", json!(800))],
        Kind::Edit,
    );
    let v = validate(&g, &plan(&g, vec![trim("s1", 0, 800)]), &d).unwrap();
    assert_eq!(clip(&v.planned_document, "s1")["sourceDurationMs"], 800);
    let mut d = base();
    clip_mut(&mut d, "s2")["transition"] =
        json!({"id":"dissolve","fromClipId":"s1","durationMs":200});
    let g = bind(
        &d,
        &["s1"],
        &[Capability::Remove],
        vec![Condition::ClipAbsent {
            clip_id: "s1".into(),
        }],
        Kind::Edit,
    );
    reject(&g, &plan(&g, vec![remove("s1")]), &d, Failure::Unsupported);
}
#[test]
fn beat_timing_postconditions_are_host_evidence_not_model_advice() {
    let mut d = base();
    d["clips"].as_array_mut().unwrap().truncate(4);
    let mut g = bind(
        &d,
        &["s1", "s2", "s3", "s4"],
        &[Capability::AssemblePrimary],
        vec![
            Condition::PrimaryContinuous,
            Condition::PrimaryCuts {
                at_ms: vec![0, 480, 960, 1440],
                tolerance_ms: 0,
            },
            Condition::FilmDuration {
                min_ms: 1920,
                max_ms: 1920,
            },
        ],
        Kind::Edit,
    );
    let make = |length| Command::AssemblePrimary {
        segments: (1..=4)
            .map(|x| Segment {
                clip_id: format!("s{x}"),
                asset_id: format!("A{x}"),
                in_ms: 0,
                duration_ms: length,
            })
            .collect(),
    };
    assert!(validate(&g, &plan(&g, vec![make(480)]), &d).is_ok());
    // Near-identical runtime but drifting over an independently registered cut.
    g.required_conditions[2] = Condition::FilmDuration {
        min_ms: 1800,
        max_ms: 2200,
    };
    reject(&g, &plan(&g, vec![make(484)]), &d, Failure::Postcondition);
}
#[test]
fn mixed_long_timeline_metadata_and_human_caption_are_preserved() {
    let mut d = base();
    d["assets"][0]["width"] = json!(3840);
    d["assets"][0]["height"] = json!(2160);
    d["assets"][0]["codec"] = json!("hevc");
    d["assets"][1]["rotation"] = json!(90);
    d["assets"][1]["fps"] = json!(29.97);
    d["assets"]
        .as_array_mut()
        .unwrap()
        .push(json!({"id":"still","kind":"image","path":"synthetic.png","width":420,"height":720}));
    let mut c = vec![];
    for n in 0..180 {
        let aid = if n % 3 == 0 {
            "still".into()
        } else {
            format!("A{}", n % 4 + 1)
        };
        c.push(json!({"id":format!("mixed{n}"),"track":"video","assetId":aid,"startMs":n*2000,"inMs":0,"durationMs":2000,"volume":1,"sourceNotes":{"unrecognizedKey":"keep"}}));
    }
    c.push(json!({"id":"cap1","track":"subtitle","assetId":"","startMs":120000,"inMs":0,"durationMs":1000,"text":"三十九元","color":"#ffffff"}));
    c.push(json!({"id":"sticker","track":"sticker","assetId":"","startMs":17000,"inMs":0,"durationMs":1500,"futureStickerStyle":{"rotation":47}}));
    d["clips"] = Value::Array(c);
    let mut g = bind(
        &d,
        &["cap1"],
        &[Capability::CaptionText],
        vec![
            field("cap1", "text", json!("二十三元")),
            Condition::FilmDuration {
                min_ms: 360000,
                max_ms: 360000,
            },
        ],
        Kind::Edit,
    );
    for v in d["clips"].as_array().unwrap() {
        if v["id"] != "cap1" {
            g.preserve.clips.insert(v["id"].as_str().unwrap().into());
        }
    }
    let p = plan(&g, vec![cap("cap1", "二十三元")]);
    let v = validate(&g, &p, &d).unwrap();
    unchanged(&d, &v.planned_document, &["cap1"]);
    // Metadata fixture only. This does not claim 4K/HEVC decode or speed.
}

#[test]
fn adversarial_scope_wire_and_revision_limits() {
    let d = base();
    let g = bind(
        &d,
        &["s1"],
        &[Capability::Volume],
        vec![field("s1", "volume", json!(0))],
        Kind::Edit,
    );
    let p = plan(&g, vec![vol("s1", 0.0)]);
    let mut wire = serde_json::to_value(&p).unwrap();
    wire["target_ids"] = json!(["s1", "s1"]);
    assert!(serde_json::from_value::<Intent>(wire).is_err());
    let mut wire = serde_json::to_value(&g).unwrap();
    wire["allowed_clips"] = json!(["s1", "s1"]);
    assert!(serde_json::from_value::<Guard>(wire).is_err());
    // Exact receipt rejects even an identical resulting edit from a differently
    // worded new planner spec under the same accidentally reused turn ID.
    let a = validate(&g, &p, &d).unwrap();
    let mut j = Journal::default();
    j.verified
        .push(verify_step(&a, &d, &a.planned_document, &j, 0).unwrap());
    let mut p2 = p.clone();
    p2.objective = "different untrusted plan".into();
    let b = validate(&g, &p2, &d).unwrap();
    assert_eq!(
        next(&b, &b.planned_document, &j, false),
        Err(Failure::UncertainJournal)
    );
    // Guard-selected unrelated lane and asset are invalid even if IDs exist.
    let mut g2 = g.clone();
    g2.allowed_lanes.clear();
    reject(&g2, &p, &d, Failure::OutsideScope);
    let mut g2 = g.clone();
    g2.allowed_assets.clear();
    reject(&g2, &p, &d, Failure::OutsideScope);
    // Integer arithmetic never overflows at a revision boundary.
    let mut d2 = d.clone();
    d2["revision"] = json!(i64::MAX);
    let g2 = bind(
        &d2,
        &["s1"],
        &[Capability::Volume],
        vec![field("s1", "volume", json!(0))],
        Kind::Edit,
    );
    reject(
        &g2,
        &plan(&g2, vec![vol("s1", 0.0)]),
        &d2,
        Failure::InvalidRange,
    );
    let g2 = bind(
        &d,
        &["s1"],
        &[Capability::Trim],
        vec![field("s1", "durationMs", json!(1000))],
        Kind::Edit,
    );
    reject(
        &g2,
        &plan(&g2, vec![trim("s1", 1, i64::MAX)]),
        &d,
        Failure::InvalidRange,
    );
    // Historical assertion expected a rejection because native assembly
    // materialized missing markers as null. Corrected native/Rust assembly
    // preserves the exact absent field. Keep its protected-value negative
    // as a forged old-shaped receipt below, not a product no-write oracle.
    let mut simple = d.clone();
    simple["clips"].as_array_mut().unwrap().truncate(4);
    let mut g3 = bind(
        &simple,
        &["s1", "s2", "s3", "s4"],
        &[Capability::AssemblePrimary],
        vec![Condition::FilmDuration {
            min_ms: 4000,
            max_ms: 4000,
        }],
        Kind::Edit,
    );
    g3.preserve.project_fields.insert("markers".into());
    let segs = (1..=4)
        .map(|i| Segment {
            clip_id: format!("s{i}"),
            asset_id: format!("A{i}"),
            in_ms: 0,
            duration_ms: 1000,
        })
        .collect();
    let request = plan(&g3, vec![Command::AssemblePrimary { segments: segs }]);
    let validated = validate(&g3, &request, &simple).unwrap();
    assert_eq!(validated.planned_document.get("markers"), None);
    let mut old_shape = validated.planned_document.clone();
    old_shape["markers"] = Value::Null;
    assert_eq!(verify_step(&validated, &simple, &old_shape, &Journal::default(), 0), Err(Failure::UnexpectedAfter));
}

#[test]
fn visual_fades_have_bounded_range_and_preserve_original_sound() {
    let mut d = base();
    // Native video fade separates previous effective audio fade from new
    // visual fade while preserving an already explicit audio fade.
    clip_mut(&mut d, "s2")["fadeInMs"] = json!(150);
    clip_mut(&mut d, "s2")["fadeOutMs"] = json!(70);
    clip_mut(&mut d, "s2")["audioFadeOutMs"] = json!(200);
    let required = vec![conditions(
        "s2",
        json!({
            "fadeInMs":1000,"fadeOutMs":500,
            "audioFadeInMs":150,"audioFadeOutMs":200,
            "volume":1,"inMs":0,"durationMs":2000
        }),
    )];
    let mut g = bind(&d, &["s2"], &[Capability::Fade], required, Kind::Edit);
    g.preserve.fields.insert(
        "s2".into(),
        ids(&[
            "audioFadeOutMs",
            "volume",
            "startMs",
            "durationMs",
            "inMs",
            "assetId",
            "futureEffect",
        ]),
    );
    let f = |clip_id: &str, fi, fo| Command::Fade {
        clip_id: clip_id.into(),
        fade_in_ms: fi,
        fade_out_ms: fo,
    };
    let p = plan(&g, vec![f("s2", 1000, 500)]);
    let v = validate(&g, &p, &d).unwrap();
    assert_eq!(v.steps.len(), 1);
    assert_eq!(
        v.steps[0].native_command,
        json!({"type":"setFade","clipId":"s2","fadeInMs":1000,"fadeOutMs":500})
    );
    assert_eq!(clip(&v.planned_document, "s2")["audioFadeInMs"], 150);
    assert_eq!(clip(&v.planned_document, "s2")["audioFadeOutMs"], 200);
    unchanged(&d, &v.planned_document, &["s2"]);
    for (fi, fo) in [(-1, 0), (1500, 1000), (i64::MAX, 500), (0, i64::MAX)] {
        reject(
            &g,
            &plan(&g, vec![f("s2", fi, fo)]),
            &d,
            Failure::InvalidRange,
        );
    }
    reject(
        &g,
        &plan(&g, vec![f("s1", 1000, 500)]),
        &d,
        Failure::OutsideScope,
    );
    let mut bad = g.clone();
    bad.allowed_ops.clear();
    reject(&bad, &p, &d, Failure::NoAuthority);
}


#[test]
fn volume_preserves_optional_audio_detached_exactly() {
    for marker in [None, Some(Value::Null), Some(json!(false)), Some(json!(true))] {
        let mut d = base();
        let row = clip_mut(&mut d, "s2").as_object_mut().unwrap();
        if let Some(v) = marker.clone() { row.insert("audioDetached".into(), v); }
        let g = bind(&d, &["s2"], &[Capability::Volume],
            vec![field("s2", "volume", json!(0.5))], Kind::Edit);
        let p = plan(&g, vec![vol("s2", 0.5)]);
        if marker == Some(json!(true)) {
            assert!(validate(&g, &p, &d).is_err());
            continue;
        }
        let v = validate(&g, &p, &d).unwrap();
        let mut expected = d.clone();
        expected["revision"] = json!(19);
        clip_mut(&mut expected,"s2")["volume"] = json!(0.5);
        assert_eq!(v.planned_document, expected);
        assert!(verify_step(&v, &d, &expected, &Journal::default(), 0).is_ok());
        let mut forged = expected.clone();
        let row = clip_mut(&mut forged, "s2").as_object_mut().unwrap();
        if row.contains_key("audioDetached") { row.remove("audioDetached"); }
        else { row.insert("audioDetached".into(), Value::Null); }
        assert_eq!(verify_step(&v, &d, &forged, &Journal::default(), 0), Err(Failure::UnexpectedAfter));
        let mut no = bind(&d, &["s2"], &[Capability::Volume],
            vec![field("s2", "volume", json!(1))], Kind::Edit);
        no.allow_proven_noop = true;
        let unchanged = validate(&no, &plan(&no, vec![vol("s2",1.0)]), &d).unwrap();
        assert_eq!(unchanged.planned_document, d);
        assert!(unchanged.steps.is_empty());
    }
}

#[test]
fn assembly_preserves_absent_null_empty_project_fields_and_rejects_old_receipts() {
    for mode in [0, 1, 2] {
        let mut d = base();
        d["clips"].as_array_mut().unwrap().truncate(4);
        if mode > 0 {
            for (key, empty) in [("markers", json!([])), ("exportSegments", json!([])), ("workRange", json!({}))] {
                d[key] = if mode == 1 { Value::Null } else { empty };
            }
        }
        let mut guard = bind(&d, &["s1","s2","s3","s4"], &[Capability::AssemblePrimary],
            vec![Condition::FilmDuration {min_ms:4000,max_ms:4000}], Kind::Edit);
        for key in ["markers","exportSegments","workRange"] { guard.preserve.project_fields.insert(key.into()); }
        let segments = (1..=4).map(|i| Segment {
            clip_id: format!("s{i}"), asset_id:format!("A{i}"), in_ms:0, duration_ms:1000
        }).collect();
        let request = plan(&guard, vec![Command::AssemblePrimary {segments}]);
        let validated = validate(&guard,&request,&d).unwrap();
        for key in ["markers","exportSegments","workRange"] {
            assert_eq!(d.get(key), validated.planned_document.get(key));
        }
        assert!(verify_step(&validated,&d,&validated.planned_document,&Journal::default(),0).is_ok());
        let mut forged = validated.planned_document.clone();
        if mode == 0 { forged["workRange"]=Value::Null; }
        else { forged.as_object_mut().unwrap().remove("workRange"); }
        assert_eq!(verify_step(&validated,&d,&forged,&Journal::default(),0),Err(Failure::UnexpectedAfter));
        for (key,value) in [("markers",json!([{"id":"m","atMs":1}])),("exportSegments",json!([{"startMs":0,"endMs":4}])),("workRange",json!({"inMs":0,"outMs":4}))] {
            let mut changed=d.clone();changed[key]=value;let mut bound=guard.clone();bound.snapshot_hash=fingerprint(&changed);
            reject(&bound,&request,&changed,Failure::Unsupported);
        }
    }
}
