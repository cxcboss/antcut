//! Independent host-side large-project prototype. No model, DB, source I/O,
//! production dispatcher, or write permission. A snapshot is immutable and a
//! session can only be constructed by a successful existing v1 validation.
use super::*;
use std::sync::{Arc, atomic::{AtomicBool, Ordering}};
use std::io::{self, Write};

pub const MAX_SNAPSHOT_BYTES: usize = 16 * 1024 * 1024;
pub const MAX_PROJECTION_ROWS: usize = 128;
pub const MAX_PROJECTION_BYTES: usize = 128 * 1024;
// Avoid allocating a full JSON buffer to enforce an independent memory budget.
struct SizeSink(usize);
impl Write for SizeSink {
    fn write(&mut self,b:&[u8])->io::Result<usize>{
        self.0=self.0.checked_add(b.len()).filter(|n|*n<=MAX_SNAPSHOT_BYTES)
            .ok_or_else(||io::Error::other("snapshot exceeds budget"))?;
        Ok(b.len())
    }
    fn flush(&mut self)->io::Result<()> { Ok(()) }
}
#[derive(Clone,Debug)]
struct LaneRows{ rows:Vec<usize>, ambiguous:bool }
#[derive(Clone,Debug)]
pub struct FrozenProject {
    document: Arc<Value>,
    hash: String,
    clip_idx: BTreeMap<String,usize>,
    asset_idx: BTreeMap<String,usize>,
    lanes: BTreeMap<Lane,LaneRows>,
    rank_by_clip:Vec<usize>,
}
impl FrozenProject {
    pub fn new(document:Value, cancel:&AtomicBool)->Res<Self>{
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        // Raw model/caller never provides this document in production.
        // Existing v1 invariants (including duplicate IDs/range/asset kind).
        validate_document(&document)?;
        serde_json::to_writer(SizeSink(0), &document).map_err(|_|Failure::Size)?;
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        let mut clip_idx=BTreeMap::new();let mut asset_idx=BTreeMap::new();
        let mut lanes:BTreeMap<Lane,Vec<usize>>=BTreeMap::new();
        for (i,v) in clips(&document)?.iter().enumerate(){
            if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
            let o=object(v)?;
            if clip_idx.insert(text(o,"id")?.to_owned(),i).is_some(){return Err(Failure::InvalidDocument)}
            lanes.entry(lane(o)?).or_default().push(i);
        }
        for (i,v) in assets(&document)?.iter().enumerate(){
            if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
            if asset_idx.insert(text(object(v)?,"id")?.to_owned(),i).is_some(){return Err(Failure::InvalidDocument)}
        }
        let mut rank_by_clip=vec![0usize;clip_idx.len()];
        let mut indexed_lanes=BTreeMap::new();
        for (l, mut rows) in lanes{
            rows.sort_by_key(|&i| document["clips"][i]["startMs"].as_i64().unwrap());
            let mut ambiguous=rows.windows(2).any(|w|document["clips"][w[0]]["startMs"]==document["clips"][w[1]]["startMs"]);
            for (rank,&i) in rows.iter().enumerate(){
                if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
                rank_by_clip[i]=rank;
                if l.track==Track::Video{
                    let o=object(&document["clips"][i])?;
                    let aid=text(o,"assetId")?;
                    let a=object(&document["assets"][*asset_idx.get(aid).ok_or(Failure::InvalidDocument)?])?;
                    ambiguous|=text(a,"kind")?!="video"||optional_bool(o,"disabled",false)?;
                }
            }
            indexed_lanes.insert(l,LaneRows{rows,ambiguous});
        }
        let hash=fingerprint(&document);
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        Ok(Self{document:Arc::new(document),hash,clip_idx,asset_idx,lanes:indexed_lanes,rank_by_clip})
    }
    pub fn document(&self)->&Value{&self.document}
    pub fn hash(&self)->&str{&self.hash}
    pub fn clip(&self,id:&str)->Res<&Obj>{
        let i=*self.clip_idx.get(id).ok_or(Failure::AmbiguousTarget)?;
        object(&self.document["clips"][i])
    }
    pub fn asset(&self,id:&str)->Res<&Obj>{
        let i=*self.asset_idx.get(id).ok_or(Failure::AmbiguousTarget)?;
        object(&self.document["assets"][i])
    }
    pub fn counts(&self)->(usize,usize){(self.clip_idx.len(),self.asset_idx.len())}
    // A host must specify an actual lane; unlike a global ordinal, lane
    // order is stable. Tied starts are ambiguous, including disabled rows.
    // Visual stills/disabled video rows require clarification as existing v1.
    pub fn ordinal(&self,l:&Lane,n:usize,reverse:bool)->Res<&str>{
        let lane=self.lanes.get(l).ok_or(Failure::AmbiguousTarget)?;
        let rows=&lane.rows;
        if n==0||n>rows.len()||lane.ambiguous{return Err(Failure::AmbiguousTarget)}
        let i=rows[if reverse{rows.len()-n}else{n-1}];
        text(object(&self.document["clips"][i])?,"id")
    }
    // Target resolution belongs to the host. A model response cannot select
    // additional scope; absent/ambiguous targets clarify, never infer.
    pub fn project(&self,scope:&ProjectionScope)->Res<Value>{
        let mut rows=BTreeMap::<usize,&'static str>::new();
        let all_explicit=scope.targets.union(&scope.protected).cloned().collect::<BTreeSet<_>>();
        if all_explicit.len()>MAX_PROJECTION_ROWS||scope.targets.intersection(&scope.protected).next().is_some(){
            return Err(Failure::OutsideScope)
        }
        for (ids,role) in [(&scope.protected,"protected"),(&scope.targets,"target")] {
            for id in ids{
                let index=*self.clip_idx.get(id).ok_or(Failure::AmbiguousTarget)?;
                rows.insert(index,role);
            }
        }
        if scope.neighbor_radius>2{return Err(Failure::Size)}
        // Always mark omitted content explicitly. Do not include unknown
        // scope, arbitrary paths, histories, private plugin metadata or all captions.
        for id in &scope.targets{
            let index=self.clip_idx[id];
            let row=self.clip(id)?;
            let lane=lane(row)?;
            let ordered=&self.lanes[&lane].rows;
            let p=self.rank_by_clip[index];
            let from=p.saturating_sub(scope.neighbor_radius);
            let to=(p+scope.neighbor_radius+1).min(ordered.len());
            for &i in &ordered[from..to]{
                if rows.len()<MAX_PROJECTION_ROWS {rows.entry(i).or_insert("context");}
            }
        }
        let mut projected=Vec::new();
        let mut relevant=BTreeSet::new();
        let mut visible_lanes=BTreeSet::new();
        for (i,role) in rows{
            let v=object(&self.document["clips"][i])?;
            visible_lanes.insert(lane(v)?);
            let mut p=select_fields(v,&["id","assetId","track","videoLane","startMs","inMs","durationMs","volume","disabled","speed","sourceDurationMs","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","audioDetached","autoReadingMs"]);
            p.insert("role".into(),json!(role));
            if role=="target"&&v.get("track").and_then(Value::as_str)==Some("subtitle")&&scope.include_target_caption{
                if let Some(Value::String(t))=v.get("text"){
                    // Never truncate a fact and present it as complete.
                    if t.len()<=16_384{p.insert("text".into(),json!(t));}
                    else {p.insert("textOmitted".into(),json!(true));}
                }
            }
            if let Some(id)=v.get("assetId").and_then(Value::as_str).filter(|s|!s.is_empty()){
                if self.asset_idx.contains_key(id){relevant.insert(id.to_string());}
                else if matches!(lane(v)?.track,Track::Video|Track::Audio|Track::Voice){return Err(Failure::InvalidDocument)}
            }
            projected.push(Value::Object(p));
        }
        let asset_rows:Vec<_>=relevant.iter().map(|id|Ok(Value::Object(select_fields(self.asset(id)?,&["id","kind","durationMs","hasAudio","fps","width","height"])))).collect::<Res<_>>()?;
        let counts:Vec<_>=visible_lanes.iter().map(|l|{let x=&self.lanes[l];json!({"track":l.track.text(),"lane":l.lane,"count":x.rows.len(),"ordinalAmbiguous":x.ambiguous})}).collect();
        let mut tracks=BTreeMap::<Track,(usize,usize)>::new();
        for (l,r) in &self.lanes{let n=tracks.entry(l.track).or_default();n.0+=r.rows.len();n.1+=1;}
        let track_counts:Vec<_>=tracks.iter().map(|(t,(n,l))|json!({"track":t.text(),"clipCount":n,"laneCount":l})).collect();
        let result=json!({
            "schemaVersion":1,"mode":"scoped_projection_only","projectId":self.document["id"],
            "revision":self.document["revision"],"snapshotHash":self.hash,
            "clipCount":self.clip_idx.len(),"assetCount":self.asset_idx.len(),"tracks":track_counts,"lanes":counts,"omittedLanes":self.lanes.len()-counts.len(),
            "clipRowsIncluded":projected.len(),"assetRowsIncluded":asset_rows.len(),
            "omittedClips":self.clip_idx.len()-projected.len(),"omittedAssets":self.asset_idx.len()-asset_rows.len(),
            "scopeState":if scope.targets.is_empty() {"needs_scope"} else {"host_resolved_targets"},
            "clips":projected,"assets":asset_rows,
            "width":self.document["width"].as_f64(),"height":self.document["height"].as_f64(),"fps":self.document["fps"].as_f64(),
        });
        if serde_json::to_vec(&result).map_err(|_|Failure::Schema)?.len()>MAX_PROJECTION_BYTES{return Err(Failure::Size)}
        Ok(result)
    }
}
fn select_fields(src:&Obj,keys:&[&str])->Obj{
    keys.iter().filter_map(|k|{
        let v=src.get(*k)?;
        // Do not let a malformed metadata object smuggle-publish private fields.
        let allowed=match *k{
            "id"|"assetId"|"track"|"kind"|"videoLane"=>v.as_str().is_some_and(|s|s.len()<=256)||v.is_null(),
            "disabled"|"audioDetached"|"hasAudio"=>v.is_boolean()||v.is_null(),
            _=>v.as_f64().is_some_and(f64::is_finite)||v.is_null(),
        };
        allowed.then(||((*k).to_string(),v.clone()))
    }).collect()
}
#[derive(Default,Debug,Clone,Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ProjectionScope{
    #[serde(deserialize_with="distinct")]
    pub targets:BTreeSet<String>,
    #[serde(deserialize_with="distinct")]
    pub protected:BTreeSet<String>,
    pub neighbor_radius:usize,
    pub include_target_caption:bool,
}

/// Not Serializable/Deserializable. Only a trusted host-owned validation
/// constructs it; model cannot hydrate a receipt, plan or permission cache.
/// Source proof/native simulation and DB CAS/atomic history/receipt are STILL
/// required by the host at every mutation. Cache ownership is per turn.
pub struct PlanSession{
    validated:Validated,
    // The immutable binding is retained; hash is the existing v1 SHA format.
    snapshot:Arc<FrozenProject>,
}
impl PlanSession{
    pub fn prepare(snapshot:Arc<FrozenProject>,guard:&Guard,intent:&Intent,cancel:&AtomicBool)->Res<Self>{
        if snapshot.hash()!=guard.snapshot_hash||guard.binding.project_id!=snapshot.document()["id"].as_str().unwrap_or("")||
            Some(guard.binding.revision)!=snapshot.document()["revision"].as_i64(){return Err(Failure::Stale)}
        let validated=validate_cancelled(guard,intent,snapshot.document(),||cancel.load(Ordering::Relaxed))?;
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        Ok(Self{validated,snapshot})
    }
    pub fn validation(&self)->&Validated{&self.validated}
    pub fn initial_hash(&self)->&str{ self.snapshot.hash() }
    pub fn next(&self,actual:&Value,journal:&Journal,cancelled:bool)->Res<Next>{
        next(&self.validated,actual,journal,cancelled)
    }
    pub fn verify(&self,before:&Value,after:&Value,journal:&Journal,index:usize,cancel:&AtomicBool)->Res<Receipt>{
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        let result=verify_step(&self.validated,before,after,journal,index)?;
        if cancel.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
        Ok(result)
    }
    pub fn partial(&self,actual:&Value,journal:&Journal,reason:&str)->Res<Next>{
        failure_after_prefix(&self.validated,actual,journal,reason)
    }
}
