//! Independent host-only empty current-bin fit contract. Not a planner command.
use crate::{canonical, fingerprint, Failure, Res};
use serde::Deserialize;
use serde_json::{json, Value};
use std::collections::{BTreeMap,BTreeSet};

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Geometry { width:i64,height:i64, #[serde(default,deserialize_with="explicit_fps")] fps:Option<i64>, fit:bool }
fn explicit_fps<'de,D:serde::Deserializer<'de>>(d:D)->Result<Option<i64>,D::Error>{i64::deserialize(d).map(Some)}
#[derive(Deserialize)]
#[serde(rename_all="camelCase",deny_unknown_fields)]
struct Segment {asset_id:String,in_ms:i64,duration_ms:i64}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Request {before:Value, segments:Vec<Segment>, geometry:Geometry, ids:Vec<String>, actual:Value}
fn integer(v:&Value)->Option<i64>{v.as_i64().or_else(||{let x=v.as_f64()?;(x.fract()==0.0&&x.abs()<=9_007_199_254_740_992.0).then_some(x as i64)})}
fn int_at(v:&Value,k:&str)->Option<i64>{integer(v.get(k)?)}
fn flag(v:&Value,k:&str,default:bool)->Res<bool>{
    match v.get(k){None|Some(Value::Null)=>Ok(default),Some(x)=>x.as_bool().ok_or(Failure::InvalidDocument)}
}
fn empty_optional(v:&Value,k:&str,array:bool)->bool{
    v.get(k).is_none_or(|x|x.is_null()||if array{x.as_array().is_some_and(Vec::is_empty)}else{x.as_object().is_some_and(|o|o.is_empty())})
}
fn run(r:Request)->Res<Value>{
    let b=&r.before;let g=&r.geometry;
    if !b.is_object()||b["id"].as_str().is_none_or(str::is_empty)||int_at(b,"revision").is_none_or(|x|x<0)||
       !b["clips"].as_array().is_some_and(Vec::is_empty)||!empty_optional(b,"markers",true)||!empty_optional(b,"exportSegments",true)||!empty_optional(b,"workRange",false){
        return Err(Failure::InvalidDocument);}
    if !g.fit||g.width<2||g.width>8192||g.height<2||g.height>8192||g.width%2!=0||g.height%2!=0||g.fps.is_some_and(|x|!(1..=120).contains(&x)){return Err(Failure::InvalidParameter)}
    if b["fps"].as_i64().is_none_or(|x|!(1..=120).contains(&x)){return Err(Failure::InvalidDocument)}
    if r.segments.is_empty()||r.segments.len()>120||r.ids.len()!=r.segments.len(){return Err(Failure::Size)}
    let assets=b["assets"].as_array().ok_or(Failure::InvalidDocument)?;
    if assets.len()>10_000{return Err(Failure::Size)}
    let mut by_id=BTreeMap::new();
    for a in assets {
        let id=a["id"].as_str().filter(|x|!x.is_empty()).ok_or(Failure::InvalidDocument)?;
        if by_id.insert(id,a).is_some(){return Err(Failure::AmbiguousTarget)}
    }
    let mut out=Vec::with_capacity(r.ids.len());let mut seen=BTreeSet::new();
    let mut at=0i64;let mut selected=BTreeSet::new();
    for (s,id) in r.segments.iter().zip(&r.ids) {
        if id.is_empty()||by_id.contains_key(id.as_str())||!seen.insert(id){return Err(Failure::AmbiguousTarget)}
        if s.asset_id.trim()!=s.asset_id||s.duration_ms<=0||s.in_ms<0||s.in_ms>i32::MAX as i64||s.duration_ms>i32::MAX as i64{return Err(Failure::InvalidRange)}
        let a=by_id.get(s.asset_id.as_str()).ok_or(Failure::OutsideScope)?;
        if !flag(a,"imported",true)?||flag(a,"generated",false)?||["audioLibrary","generatedSound","motion","stemModel"].iter().any(|k|a.get(k).is_some()){return Err(Failure::OutsideScope)}
        if a["path"].as_str().is_none_or(str::is_empty)||int_at(a,"width").is_none_or(|x|x<=0)||int_at(a,"height").is_none_or(|x|x<=0){return Err(Failure::InvalidDocument)}
        match a["kind"].as_str(){
            Some("video")=>if int_at(a,"durationMs").is_none_or(|x|s.in_ms+s.duration_ms>x){return Err(Failure::InvalidRange)},
            Some("image")=>if s.in_ms!=0{return Err(Failure::InvalidRange)},
            _=>return Err(Failure::OutsideScope),
        }
        out.push(json!({"id":id,"assetId":s.asset_id,"track":"video","startMs":at,"inMs":s.in_ms,"durationMs":s.duration_ms,"volume":1,"scaleX":1,"scaleY":1,"positionX":0,"positionY":0}));
        at=at.checked_add(s.duration_ms).filter(|x|*x<=i32::MAX as i64).ok_or(Failure::InvalidRange)?;
        selected.insert(s.asset_id.as_str());
    }
    let auto=flag(b,"fpsAutomatic",!flag(b,"formatManual",false)?)?&&g.fps.is_none();
    let mut fps=b["fps"].as_i64().unwrap();
    if auto {
        let mut first=0;let mut maximum=0;
        for a in assets {if a["kind"]!="video"{continue}if let Some(rate)=a["fps"].as_f64().filter(|x|*x>=1.0){let f=rate.min(120.).round() as i64;if first==0{first=f}if a["id"].as_str().is_some_and(|x|selected.contains(x)){maximum=maximum.max(f)}}}
        if maximum>0||first>0{fps=if maximum>0{maximum}else{first}}
    }
    // If an explicit FPS is specified, the intermediate auto calculation is overwritten.
    let mut expected=b.clone();
    expected["width"]=json!(g.width);expected["height"]=json!(g.height);expected["fps"]=json!(g.fps.unwrap_or(fps));expected["formatManual"]=json!(true);expected["fpsAutomatic"]=json!(auto);expected["clips"]=json!(out);
    if !canonical::equal(&expected,&r.actual){return Err(Failure::UnexpectedAfter)}
    Ok(json!({"beforeHash":fingerprint(b),"afterHash":fingerprint(&expected)}))
}
pub(crate) fn request_bytes(input:&[u8])->Vec<u8>{
    let result=serde_json::from_slice::<Request>(input).map_err(|_|Failure::Schema).and_then(run);
    serde_json::to_vec(&match result{Ok(v)=>json!({"ok":true,"result":v}),Err(e)=>json!({"ok":false,"failure":e})}).expect("JSON")
}
#[cfg(test)]
mod tests {
    use super::*;
    fn fixture()->Value {
        let before=json!({"id":"P","revision":0,"width":320,"height":180,"fps":25,"formatManual":true,"fpsAutomatic":false,"clips":[],"assets":[
            {"id":"A","kind":"video","width":320,"height":180,"path":"/synthetic/video","fps":25,"durationMs":2000,"imported":true},
            {"id":"B","kind":"image","width":160,"height":90,"path":"/synthetic/image","imported":true}
        ],"name":"保留"});
        let mut actual=before.clone();actual["width"]=json!(180);actual["height"]=json!(320);actual["fps"]=json!(20);
        actual["clips"]=json!([
            {"id":"C1","assetId":"A","track":"video","startMs":0,"inMs":200,"durationMs":1500,"volume":1,"scaleX":1,"scaleY":1,"positionX":0,"positionY":0},
            {"id":"C2","assetId":"B","track":"video","startMs":1500,"inMs":0,"durationMs":1600,"volume":1,"scaleX":1,"scaleY":1,"positionX":0,"positionY":0}
        ]);
        json!({"before":before,"actual":actual,"geometry":{"width":180,"height":320,"fps":20,"fit":true},"ids":["C1","C2"],"segments":[{"assetId":"A","inMs":200,"durationMs":1500},{"assetId":"B","inMs":0,"durationMs":1600}]})
    }
    fn prove(v:&Value)->Value{serde_json::from_slice(&request_bytes(&serde_json::to_vec(v).unwrap())).unwrap()}
    #[test] fn exact_geometry_and_mutation_controls(){
        let base=fixture();let p=prove(&base);
        let old=crate::protocol::request_bytes(&serde_json::to_vec(&base).unwrap(),false);
        assert_eq!(serde_json::from_slice::<Value>(&old).unwrap()["ok"],false);
        assert_eq!(p["ok"],true);assert_eq!(p["result"]["afterHash"],fingerprint(&base["actual"]));
        for (path,v) in [
            ("/actual/clips/0/volume",json!(0)),("/actual/clips/1/scaleX",json!(2)),("/actual/clips/0/startMs",json!(1)),
            ("/actual/assets/0/path",json!("/other")),("/actual/fps",json!(25)),("/actual/name",json!("wrong")),
            ("/geometry/width",json!(181)),("/geometry/fit",json!(false)),("/segments/0/durationMs",json!(3000)),
            ("/ids/1",json!("C1")),("/before/assets/1/imported",json!(false))] {
            let mut bad=base.clone();*bad.pointer_mut(path).unwrap()=v;assert_eq!(prove(&bad)["ok"],false,"{path}");
        }
        let mut unknown=base.clone();unknown["geometry"]["fps"]=Value::Null;assert_eq!(prove(&unknown)["ok"],false);
        let mut unknown=base.clone();unknown["geometry"]["ratio"]=json!("9:16");assert_eq!(prove(&unknown)["ok"],false);
        let mut auto=base.clone();auto["geometry"].as_object_mut().unwrap().remove("fps");
        auto["before"]["fpsAutomatic"]=json!(true);auto["actual"]["fpsAutomatic"]=json!(true);auto["actual"]["fps"]=json!(25);
        assert_eq!(prove(&auto)["ok"],true);
    }
}
