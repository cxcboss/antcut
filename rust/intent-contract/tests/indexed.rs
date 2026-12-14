// Independent prototype-only regression and privacy/identity gates.
use antcut_intent_contract::{*,indexed::*};
use serde_json::{json,Value};
use std::{sync::{Arc,atomic::AtomicBool},collections::{BTreeSet,BTreeMap}};
fn stop()->AtomicBool{AtomicBool::new(false)}
fn doc(n:usize)->Value{
    let mut clips=Vec::new();let mut assets=Vec::new();
    for i in 0..n{
        let id=format!("c{i}");let aid=format!("a{i}");
        assets.push(json!({"id":aid,"kind":"video","durationMs":5000,"fps":30,"hasAudio":true,"path":"/SYNTHETIC/PRIVATE/path","title":"private title","other":{"x":"秘密"}}));
        if i%3==0{
            clips.push(json!({"id":id,"assetId":"","track":"subtitle","startMs":i*1000,"inMs":0,"durationMs":900,
                "text":format!("私人字幕_{i} 原文23元"),"optional":null,"volume":{"secret":"NOT_SCALAR_METADATA"}}));
        }else{
            clips.push(json!({"id":id,"assetId":aid,"track":"video","startMs":i*1000,"inMs":0,"durationMs":900,"volume":1,"future":{"path":"PRIVATE_META"}}));
        }
    }
    json!({"id":"fixture","revision":5,"width":640,"height":480,"fps":30,"formatManual":true,"clips":clips,"assets":assets,
      "openedAt":"initial","updatedAt":"initial","history":"NEVER_PROJECT_HISTORY","future":{"openedAt":"nested retained","nil":null}})
}
fn scope(targets:&[&str],protect:&[&str],text:bool)->ProjectionScope{
    ProjectionScope{targets:targets.iter().map(|x|x.to_string()).collect(),protected:protect.iter().map(|x|x.to_string()).collect(),neighbor_radius:2,include_target_caption:text}
}
#[test]
fn full_immutable_hash_and_index_10000_not_private_payload(){
    let mut d=doc(10_000);let expected=fingerprint(&d);
    // Private-looking legacy values are not model metadata.
    d["clips"][3]["videoLane"]=json!("PRIVATE_UNRELATED_LANE");let hash=fingerprint(&d);
    assert_ne!(hash,expected);
    let snapshot=FrozenProject::new(d.clone(),&stop()).unwrap();
    assert_eq!(snapshot.counts(),(10000,10000));assert_eq!(snapshot.hash(),hash);assert_eq!(snapshot.document(),&d);
    let l=Lane{track:Track::Video,lane:"".into()};
    assert_eq!(snapshot.ordinal(&l,1,false).unwrap(),"c1");
    assert_eq!(snapshot.ordinal(&l,1,true).unwrap(),"c9998");
    assert!(snapshot.ordinal(&l,10000,false).is_err());
    assert_eq!(snapshot.clip("c9999").unwrap()["id"],"c9999");
    assert_eq!(snapshot.asset("a9999").unwrap()["id"],"a9999");
    let proj=snapshot.project(&scope(&["c9999"],&["c2"],true)).unwrap();
    let serialized=serde_json::to_string(&proj).unwrap();
    assert!(serialized.contains("私人字幕_9999 原文23元"));assert!(!serialized.contains("PRIVATE"));
    assert!(!serialized.contains("SYNTHETIC"));assert!(!serialized.contains("NOT_SCALAR_METADATA"));
    assert!(!serialized.contains("私人字幕_9996"));assert!(proj["omittedClips"].as_u64().unwrap()>9990);
    let unknown=snapshot.project(&scope(&[],&[],false)).unwrap();assert_eq!(unknown["scopeState"],"needs_scope");
    assert_eq!(unknown["clips"],json!([]));assert_eq!(unknown["assets"],json!([]));assert_eq!(unknown["lanes"],json!([]));
    assert_eq!(snapshot.project(&scope(&["missing"],&[],false)),Err(Failure::AmbiguousTarget));
    assert_eq!(snapshot.project(&scope(&["c1"],&["c1"],false)),Err(Failure::OutsideScope));
    let no_text=snapshot.project(&scope(&["c9999"],&[],false)).unwrap();assert!(!serde_json::to_string(&no_text).unwrap().contains("私人字幕_9999"));
    let mut changed=d;changed["clips"][0]["text"]=json!("changed unrelated");
    assert_ne!(snapshot.hash(),fingerprint(&changed));assert_eq!(snapshot.document()["clips"][0]["text"],"私人字幕_0 原文23元");
}
#[test]
fn order_and_ambiguity_and_exact_caps(){
    let mut d=doc(100);d["clips"].as_array_mut().unwrap().reverse();
    let s=FrozenProject::new(d.clone(),&stop()).unwrap();
    let l=Lane{track:Track::Video,lane:"".into()};assert_eq!(s.ordinal(&l,1,false).unwrap(),"c1");
    // Same-position subtitle is not safely orderable by natural-language index.
    d["clips"][99]["startMs"]=json!(3000);
    let ambiguous=FrozenProject::new(d.clone(),&stop()).unwrap();
    assert_eq!(ambiguous.ordinal(&Lane{track:Track::Subtitle,lane:"".into()},1,false),Err(Failure::AmbiguousTarget));
    d["clips"][99]["id"]=d["clips"][98]["id"].clone();
    assert!(matches!(FrozenProject::new(d,&stop()),Err(Failure::InvalidDocument)));
    let mut d=doc(10);d["assets"][0]["id"]=d["assets"][1]["id"].clone();
    assert!(matches!(FrozenProject::new(d,&stop()),Err(Failure::InvalidDocument)));
    assert!(matches!(FrozenProject::new(doc(10001),&stop()),Err(Failure::Size)));
    let mut oversized=doc(10);oversized["other"]=json!("x".repeat(MAX_SNAPSHOT_BYTES));
    assert!(matches!(FrozenProject::new(oversized,&stop()),Err(Failure::Size)));
    assert!(matches!(FrozenProject::new(doc(10),&AtomicBool::new(true)),Err(Failure::Cancelled)));
}
#[test]
fn session_keeps_existing_journal_and_stale_evidence(){
    let d=doc(512);let frozen=Arc::new(FrozenProject::new(d.clone(),&stop()).unwrap());
    let binding=Binding{project_id:"fixture".into(),revision:5,turn_id:"test".into()};
    let req=Condition::ClipFields{clip_id:"c1".into(),fields:BTreeMap::from([("volume".into(),json!(0.5))])};
    let guard=Guard{schema_version:1,binding:binding.clone(),snapshot_hash:frozen.hash().into(),authorized_kind:Kind::Edit,selected_ids:BTreeSet::new(),playhead_ms:0,
        allowed_clips:BTreeSet::from(["c1".into()]),allowed_assets:BTreeSet::from(["a1".into()]),allowed_lanes:BTreeSet::from([Lane{track:Track::Video,lane:"".into()}]),
        allowed_ops:BTreeSet::from([Capability::Volume]),preserve:Preserve{clips:BTreeSet::from(["c2".into()]),..Default::default()},
        required_conditions:vec![req.clone()],caption_evidence:BTreeMap::new(),allow_proven_noop:false,export:None};
    let intent=Intent{schema_version:1,binding,kind:Kind::Edit,objective:"volume exact".into(),target_ids:guard.allowed_clips.clone(),
        commands:vec![Command::Volume{clip_id:"c1".into(),gain:0.5}],postconditions:vec![req],export_ticket_id:None,clarification:None};
    let old=validate(&guard,&intent,&d).unwrap();let s=PlanSession::prepare(frozen.clone(),&guard,&intent,&stop()).unwrap();
    assert_eq!(serde_json::to_value(&old).unwrap(),serde_json::to_value(s.validation()).unwrap());
    let mut actual=d.clone();actual["clips"][2]["volume"]=json!(0.5);
    assert_eq!(s.next(&actual,&Journal::default(),false),Err(Failure::Stale));
    let before=d.clone();let after=old.planned_document.clone();let receipt=s.verify(&before,&after,&Journal::default(),0,&stop()).unwrap();
    let j=Journal{verified:vec![receipt],..Default::default()};assert_eq!(s.next(&after,&j,false),Ok(Next::Verified{edits:1}));
    assert_eq!(s.next(&before,&Journal::default(),true),Ok(Next::Cancelled{committed:0}));
    assert!(matches!(s.verify(&before,&after,&Journal::default(),0,&AtomicBool::new(true)),Err(Failure::Cancelled)));
    let mut bad=guard.clone();bad.snapshot_hash="0".repeat(64);assert!(matches!(PlanSession::prepare(frozen.clone(),&bad,&intent,&stop()),Err(Failure::Stale)));
    assert!(matches!(PlanSession::prepare(frozen,&guard,&intent,&AtomicBool::new(true)),Err(Failure::Cancelled)));
}
