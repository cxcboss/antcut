//! Internal host-only strict timing shadow. Independent of C++ and existing
//! version-1 proposal/canonical receipts; no planner, authorization, I/O or DB.
use crate::{abi::AntCutIntentReplyV1, canonical, protocol::MAX_INPUT};
use serde_json::{json, Map, Value};
use std::{collections::BTreeMap, panic::{catch_unwind, AssertUnwindSafe}, ptr, slice};
const MAX_MS: i64 = i32::MAX as i64;
const UNIT: i64 = 1_000_000;
const MAX_ROWS: usize = 10_000;
type Obj = Map<String, Value>;
fn int(v: &Value, low: i64, high: i64) -> Option<i64> {
    let f=v.as_f64()?;
    if f.is_finite()&&f.fract()==0.0&&f>=low as f64&&f<=high as f64 {Some(f as i64)}else{None}
}
fn field(o:&Obj,k:&str,lo:i64,hi:i64)->Option<i64>{int(o.get(k)?,lo,hi)}
fn id(v:&Value)->Option<&str>{v.as_str().filter(|s|!s.is_empty()&&s.encode_utf16().count()<=256)}
fn exact(o:&Obj,names:&[&str])->bool{o.len()==names.len()&&names.iter().all(|n|o.contains_key(*n))}
fn start(c:&Obj)->i64{field(c,"startMs",0,MAX_MS).expect("validated")}
fn duration(c:&Obj)->i64{field(c,"durationMs",1,MAX_MS).expect("validated")}
fn lane(c:&Obj)->&str{c.get("videoLane").and_then(Value::as_str).unwrap_or("")}
fn rate(c:&Obj)->Option<i64>{
    if !c.contains_key("speed"){return Some(UNIT)}
    let x=c.get("speed")?.as_f64()?;
    if !(0.1..=10.).contains(&x){return None}
    let n=(x*UNIT as f64).round() as i64;
    (n as f64/UNIT as f64==x).then_some(n)
}
fn round(n:i64,d:i64)->i64{(n+d/2)/d}
struct Rows<'a>{clips:Vec<&'a Obj>,clip_index:BTreeMap<&'a str,usize>,assets:BTreeMap<&'a str,&'a Obj>}
fn rows(doc:&Obj)->Option<Rows<'_>>{
    id(doc.get("id")?)?;field(doc,"revision",0,MAX_MS)?;
    let ca=doc.get("clips")?.as_array()?;let aa=doc.get("assets")?.as_array()?;
    if ca.len()>MAX_ROWS||aa.len()>MAX_ROWS{return None}
    let mut r=Rows{clips:Vec::with_capacity(ca.len()),clip_index:BTreeMap::new(),assets:BTreeMap::new()};
    for x in aa {let a=x.as_object()?;let k=id(a.get("id")?)?;if r.assets.insert(k,a).is_some(){return None}}
    for x in ca {let c=x.as_object()?;let k=id(c.get("id")?)?;id(c.get("track")?)?;let s=field(c,"startMs",0,MAX_MS)?;let d=field(c,"durationMs",1,MAX_MS)?;
        if s>MAX_MS-d||c.get("videoLane").is_some_and(|v|!v.is_string())||r.clip_index.insert(k,r.clips.len()).is_some(){return None}r.clips.push(c);}
    Some(r)
}
fn enabled(c:&Obj)->bool{c.get("disabled").is_none_or(|v|v.as_bool()==Some(false))&&c.get("opacity").is_none_or(|v|v.as_f64().is_some_and(|n|n>0.&&n<=1.))}
fn span(r:&Rows,c:&Obj)->Option<(i64,i64,i64)>{
    let t=c.get("track")?.as_str()?;let a=r.assets.get(id(c.get("assetId")?)?)?;let k=a.get("kind")?.as_str()?;
    if !((t=="video"&&k=="video")||(t=="audio"&&k=="audio")){return None}
    let d=field(a,"durationMs",1,MAX_MS)?;let i=field(c,"inMs",0,MAX_MS)?;let rate=rate(c)?;
    let len=if c.contains_key("sourceDurationMs"){field(c,"sourceDurationMs",1,MAX_MS)?}else{round(duration(c)*rate,UNIT)};
    (len>0&&len<=MAX_MS&&i<=d-len&&(c.contains_key("sourceDurationMs")||len==(duration(c) as f64*(rate as f64/UNIT as f64)+0.5).floor() as i64)&&round(len*UNIT,rate).max(1)==duration(c)&&(len as f64/(rate as f64/UNIT as f64)+0.5).floor().max(1.) as i64==duration(c)).then_some((i,len,rate))
}
fn stable_sound(r:&Rows,c:&Obj)->bool{
    let linked=["pairId","separatedFrom","sourceClipId","linkedClipId","parentClipId","generatedFrom","transcribedFrom","paragraphVoiceId","voiceClipId","captionClipId","audioStem","generatedState","generatedCaption"];
    if !enabled(c)||!c.get("audioDetached").is_none_or(|v|v.as_bool()==Some(false))||c.contains_key("mixEnvelope")||c.contains_key("transition")||linked.iter().any(|k|c.contains_key(*k)){return false}
    let target=c.get("id");!r.clips.iter().any(|p|linked.iter().any(|k|p.get(*k)==target)||p.get("transition").and_then(|v|v.get("fromClipId"))==target)
}
fn fades_fit(c:&Obj,len:i64)->Option<()> {
    for p in ["fade","audioFade"] {let a=format!("{p}InMs");let b=format!("{p}OutMs");let i=if c.contains_key(&a){field(c,&a,0,MAX_MS)?}else{0};let o=if c.contains_key(&b){field(c,&b,0,MAX_MS)?}else{0};if i>len||o>len-i{return None}}
    Some(())
}
fn overlap(r:&Rows,c:&Obj,len:i64)->bool{r.clips.iter().any(|p|p.get("id")!=c.get("id")&&p.get("track")==c.get("track")&&lane(p)==lane(c)&&start(c)<start(p)+duration(p)&&start(p)<start(c)+len)}
fn expected(before:&Value,operation:&Value)->Option<Value>{
    let doc=before.as_object()?;let op=operation.as_object()?;let r=rows(doc)?;
    let (index,replacement)=match op.get("kind")?.as_str()? {
        "speed"=>{
            if !exact(op,&["kind","clipId","sourceInMs","sourceSpanMs","oldRatePpm","ratePpm"]){return None}
            let index=*r.clip_index.get(id(op.get("clipId")?)?)?;let c=r.clips[index];let (i,len,old)=span(&r,c)?;let req=field(op,"ratePpm",100_000,10_000_000)?;
            if req==old||!stable_sound(&r,c)||field(op,"sourceInMs",0,MAX_MS)?!=i||field(op,"sourceSpanMs",1,MAX_MS)?!=len||field(op,"oldRatePpm",100_000,10_000_000)?!=old{return None}
            let next=round(len*UNIT,req).max(1);if next==duration(c)||next!=(len as f64/(req as f64/UNIT as f64)+0.5).floor().max(1.) as i64||next>MAX_MS-start(c)||overlap(&r,c,duration(c))||overlap(&r,c,next){return None}fades_fit(c,duration(c))?;fades_fit(c,next)?;
            let mut out=c.clone();out.insert("speed".into(),json!(req as f64/UNIT as f64));out.insert("sourceDurationMs".into(),json!(len));out.insert("durationMs".into(),json!(next));(index,out)
        },
        "transition"=>{
            if !exact(op,&["kind","leftClipId","rightClipId","atMs","preset","durationMs"])||op.get("preset")?.as_str()? !="dissolve"{return None}
            let lid=id(op.get("leftClipId")?)?;let rid=id(op.get("rightClipId")?)?;if lid==rid{return None}
            let l=r.clips[*r.clip_index.get(lid)?];let ri=*r.clip_index.get(rid)?;let c=r.clips[ri];
            if [l,c].iter().any(|x| x.get("track").and_then(Value::as_str)!=Some("video")||lane(x)!=""||!enabled(x)||overlap(&r,x,duration(x)))||c.contains_key("transition"){return None}
            span(&r,l)?;span(&r,c)?;
            let fps=if doc.contains_key("fps"){field(doc,"fps",1,120)?}else{30};let at=field(op,"atMs",0,MAX_MS)?;let d=field(op,"durationMs",1,1500)?;
            if at!=start(c)||start(l)+duration(l)!=at||d<80.max(2000/fps+1)||d>duration(l).min(duration(c)/2){return None}
            // Independent primary adjacency, with stable timeline order.
            let mut v:Vec<_>=r.clips.iter().filter(|x|x.get("track").and_then(Value::as_str)==Some("video")&&lane(x).is_empty()&&enabled(x)).collect();v.sort_by_key(|x|start(x));
            if !v.windows(2).any(|w|w[0].get("id").and_then(Value::as_str)==Some(lid)&&w[1].get("id").and_then(Value::as_str)==Some(rid)){return None}
            let mut out=c.clone();out.insert("transition".into(),json!({"id":"dissolve","fromClipId":lid,"durationMs":d}));(ri,out)
        },_=>return None
    };
    let mut result=before.clone();result.get_mut("clips")?.as_array_mut()?[index]=Value::Object(replacement);Some(result)
}
fn prove(input:&[u8])->bool{
    let envelope:Value=match serde_json::from_slice(input){Ok(v)=>v,Err(_)=>return false};let req=match envelope.as_object(){Some(o)=>o,None=>return false};
    if !exact(req,&["before","operation","after"]){return false}
    expected(&req["before"],&req["operation"]).is_some_and(|x|canonical::equal(&x,&req["after"]))
}
/// Same opaque reply ownership as the existing v1 ABI, distinct entry point.
/// # Safety
/// Input is a readable initialized byte range for this call only, no aliasing
/// concurrent writes. Return handle is released once by antcut_intent_reply_free_v1.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_timing_prove_v1(input:*const u8,len:usize)->*mut AntCutIntentReplyV1 {
    if len>MAX_INPUT||len>isize::MAX as usize||(len!=0&&input.is_null()){return ptr::null_mut()}
    catch_unwind(AssertUnwindSafe(||{
        let data=if len==0{&[]}else{unsafe{slice::from_raw_parts(input,len)}};
        let result=if prove(data){br#"{"ok":true}"#.as_slice()}else{br#"{"ok":false}"#.as_slice()};
        Box::into_raw(Box::new(AntCutIntentReplyV1{bytes:result.to_vec().into_boxed_slice()}))
    })).unwrap_or(ptr::null_mut())
}

#[cfg(test)]
mod tests {
    use super::*;
    fn doc()->Value{json!({"id":"project","revision":1,"fps":25,"assets":[{"id":"asset","kind":"video","durationMs":8000}],"clips":[{"id":"a","assetId":"asset","track":"video","startMs":0,"inMs":1000,"durationMs":2000,"volume":0.35,"fadeInMs":100,"audit":{"unknown":null}},{"id":"b","assetId":"asset","track":"video","startMs":5000,"inMs":0,"durationMs":2000,"volume":0.8},{"id":"caption","track":"subtitle","startMs":123,"durationMs":500,"text":"unrelated"}],"openedAt":"preserved","unknown":null})}
    fn speed(ppm:i64)->Value{json!({"kind":"speed","clipId":"a","sourceInMs":1000,"sourceSpanMs":2000,"oldRatePpm":1_000_000,"ratePpm":ppm})}
    fn transition()->Value{json!({"kind":"transition","leftClipId":"a","rightClipId":"b","atMs":2000,"preset":"dissolve","durationMs":400})}
    #[test] fn speed_exact_and_rounding(){for ppm in [500_000,2_000_000,1_333_333,2_500_000]{let a=doc();let o=speed(ppm);let b=expected(&a,&o).unwrap();assert_eq!(b["clips"][0]["durationMs"],round(2000*UNIT,ppm));assert_eq!(b["clips"][0]["sourceDurationMs"],2000);assert_eq!(b["clips"][0]["volume"],a["clips"][0]["volume"]);assert_eq!(b["clips"][1],a["clips"][1]);assert!(prove(&serde_json::to_vec(&json!({"before":a,"operation":o,"after":b})).unwrap()));}}
    #[test] fn speed_rejects_unsafe(){let mut a=doc();a["clips"][1]["startMs"]=json!(3000);assert!(expected(&a,&speed(500_000)).is_none());let mut a=doc();a["clips"][0]["sourceDurationMs"]=Value::Null;assert!(expected(&a,&speed(500_000)).is_none());let mut a=doc();a["clips"][0]["audioDetached"]=json!(true);assert!(expected(&a,&speed(2000000)).is_none());let mut a=doc();a["clips"][0]["fadeInMs"]=json!(1500);assert!(expected(&a,&speed(2000000)).is_none());let mut a=doc();a["clips"][2]["separatedFrom"]=json!("a");assert!(expected(&a,&speed(2000000)).is_none());assert!(expected(&doc(),&speed(UNIT)).is_none());}
    #[test] fn cut_both_ids_exact_and_duration(){let mut a=doc();a["clips"][1]["startMs"]=json!(2000);let o=transition();let b=expected(&a,&o).unwrap();assert_eq!(b["clips"][1]["transition"],json!({"id":"dissolve","fromClipId":"a","durationMs":400}));assert_eq!(b["clips"][0],a["clips"][0]);for (k,v) in [("durationMs",json!(79)),("durationMs",json!(1001)),("atMs",json!(2001)),("leftClipId",json!("caption")),("preset",json!("none"))]{let mut x=o.clone();x[k]=v;assert!(expected(&a,&x).is_none())}let mut b=b;b["clips"][0]["volume"]=json!(0.1);assert!(!prove(&serde_json::to_vec(&json!({"before":a,"operation":o,"after":b})).unwrap()));}
    #[test] fn full_doc_protected(){let a=doc();let o=speed(2_000_000);let b=expected(&a,&o).unwrap();for k in ["openedAt","unknown","revision"]{let mut x=b.clone();x[k]=json!("unexpected");assert!(!prove(&serde_json::to_vec(&json!({"before":a,"operation":o,"after":x})).unwrap()));}let mut o=o;o["clipId"]=json!("missing");assert!(expected(&a,&o).is_none());}
}
