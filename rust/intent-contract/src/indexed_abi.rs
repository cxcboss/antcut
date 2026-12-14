//! Host-only, opt-in experimental C ABI. No current Studio entrypoint uses it.
//! The native host must own each immutable snapshot/session in a bounded
//! worker and independently enforce real source proof/native simulation/CAS.
//! Never accept an opaque handle, Guard or Journal from a provider.
use super::{*,indexed::*,abi::AntCutIntentReplyV1};
use serde_json::{Value,json};
use std::{panic::{catch_unwind,AssertUnwindSafe},ptr,slice,sync::{Arc,atomic::{AtomicBool,Ordering}}};

pub struct AntCutIndexSnapshotV1(Result<Arc<FrozenProject>,Failure>);
pub struct AntCutIndexSessionV1(Result<PlanSession,Failure>);
pub struct AntCutIndexCancelV1(AtomicBool);
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct HostPlan{guard:Guard,intent:Intent}
#[derive(Deserialize)]
#[serde(tag="kind",rename_all="snake_case",deny_unknown_fields)]
enum SessionAction{
    Next{actual:Value,journal:Journal,cancelled:bool},
    VerifyStep{before:Value,after:Value,journal:Journal,index:usize},
    Partial{actual:Value,journal:Journal,reason:String},
    ConfirmExport{actual:Value,journal:Journal,artifact:HostArtifact},
}
const MAX_SCOPE:usize=128*1024;
const MAX_GUARD:usize=4*1024*1024;
unsafe fn bytes<'a>(p:*const u8,n:usize,limit:usize)->Result<&'a [u8],Failure>{
    if n>limit||n>isize::MAX as usize{return Err(Failure::Size)}
    if n==0{return Ok(&[])}
    if p.is_null(){return Err(Failure::Schema)}
    Ok(unsafe{slice::from_raw_parts(p,n)})
}
fn decode<T:serde::de::DeserializeOwned>(bytes:&[u8])->Res<T>{
    serde_json::from_slice(bytes).map_err(|_|Failure::Schema)
}
fn reply(result:Res<Value>)->*mut AntCutIntentReplyV1{
    let result=match result{Ok(v)=>json!({"ok":true,"result":v}),Err(e)=>json!({"ok":false,"failure":e})};
    let mut bytes=serde_json::to_vec(&result).expect("Value serializable");
    if bytes.len()>protocol::MAX_OUTPUT{bytes=br#"{"ok":false,"failure":"size"}"#.to_vec();}
    Box::into_raw(Box::new(AntCutIntentReplyV1{bytes:bytes.into_boxed_slice()}))
}
fn boundary<T,F:FnOnce()->*mut T>(f:F)->*mut T{
    catch_unwind(AssertUnwindSafe(f)).unwrap_or(ptr::null_mut())
}
#[unsafe(no_mangle)]
pub extern "C" fn antcut_index_cancel_new_v1()->*mut AntCutIndexCancelV1{
    boundary(||Box::into_raw(Box::new(AntCutIndexCancelV1(AtomicBool::new(false)))))
}
/// # Safety
/// A live cancel handle, not freed or modified except by this signal function.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_cancel_signal_v1(cancel:*const AntCutIndexCancelV1){
    if let Some(c)=unsafe{cancel.as_ref()}{c.0.store(true,Ordering::Relaxed)}
}
/// # Safety
/// Release exactly once after ALL associated worker calls have joined.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_cancel_free_v1(cancel:*mut AntCutIndexCancelV1){
    if !cancel.is_null(){unsafe{drop(Box::from_raw(cancel))}}
}
/// # Safety
/// Input valid readable for n; cancel is a live handle held for this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_snapshot_new_v1(p:*const u8,n:usize,cancel:*const AntCutIndexCancelV1)->*mut AntCutIndexSnapshotV1{
    boundary(||{
        let result=(||{
            let c=unsafe{cancel.as_ref()}.ok_or(Failure::Schema)?;
            if c.0.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
            let doc=decode(unsafe{bytes(p,n,MAX_SNAPSHOT_BYTES)}?)?;
            FrozenProject::new(doc,&c.0).map(Arc::new)
        })();
        Box::into_raw(Box::new(AntCutIndexSnapshotV1(result)))
    })
}
/// # Safety
/// A live snapshot handle and readable scope bytes. No concurrent free.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_project_v1(s:*const AntCutIndexSnapshotV1,p:*const u8,n:usize)->*mut AntCutIntentReplyV1{
    boundary(||reply((||{
        let s=unsafe{s.as_ref()}.ok_or(Failure::Schema)?.0.as_ref().map_err(Clone::clone)?;
        let scope:ProjectionScope=decode(unsafe{bytes(p,n,MAX_SCOPE)}?)?;
        s.project(&scope)
    })()))
}
/// # Safety
/// A live snapshot handle and valid input; hold cancel until worker joins.
/// The plan retains an Arc to the immutable snapshot, so releasing snapshot
/// after prepare completes is fine.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_prepare_v1(s:*const AntCutIndexSnapshotV1,p:*const u8,n:usize,cancel:*const AntCutIndexCancelV1)->*mut AntCutIndexSessionV1{
    boundary(||{
        let result=(||{
            let c=unsafe{cancel.as_ref()}.ok_or(Failure::Schema)?;
            let s=unsafe{s.as_ref()}.ok_or(Failure::Schema)?.0.as_ref().map_err(Clone::clone)?;
            if c.0.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
            let params:HostPlan=decode(unsafe{bytes(p,n,MAX_GUARD)}?)?;
            PlanSession::prepare(s.clone(),&params.guard,&params.intent,&c.0)
        })();
        Box::into_raw(Box::new(AntCutIndexSessionV1(result)))
    })
}
/// # Safety
/// Live session, no concurrent free. No full planned snapshot is serialized
/// here; actual native proof uses individual steps and final v1 hash.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_describe_v1(s:*const AntCutIndexSessionV1)->*mut AntCutIntentReplyV1{
    boundary(||reply((||{
        let s=unsafe{s.as_ref()}.ok_or(Failure::Schema)?.0.as_ref().map_err(Clone::clone)?;
        let v=s.validation();
        Ok(json!({"binding":v.binding,"plan_hash":v.plan_hash,"disposition":v.disposition,"initial_hash":v.initial_hash,
            "steps":v.steps,"final_revision":v.final_revision,"final_hash":v.final_hash,"export_ticket_id":v.export_ticket_id,
            "clarification":v.clarification}))
    })()))
}
/// # Safety
/// Both handles live until return; input readable for n bytes. No concurrent
/// free. A signalled cancel is sticky; the native host still must atomically
/// recheck its own job identity/cancel state immediately before commit.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_action_v1(s:*const AntCutIndexSessionV1,p:*const u8,n:usize,cancel:*const AntCutIndexCancelV1)->*mut AntCutIntentReplyV1{
    boundary(||reply((||{
        let c=unsafe{cancel.as_ref()}.ok_or(Failure::Schema)?;
        let s=unsafe{s.as_ref()}.ok_or(Failure::Schema)?.0.as_ref().map_err(Clone::clone)?;
        let action:SessionAction=decode(unsafe{bytes(p,n,protocol::MAX_INPUT)}?)?;
        match action{
            SessionAction::Next{actual,journal,cancelled}=>{
                let result=s.next(&actual,&journal,cancelled||c.0.load(Ordering::Relaxed))?;
                if matches!(result,Next::Apply{..}|Next::Export)&&c.0.load(Ordering::Relaxed){
                    Ok(json!(s.next(&actual,&journal,true)?))
                }else{Ok(json!(result))}
            },
            SessionAction::VerifyStep{before,after,journal,index}=>Ok(json!(s.verify(&before,&after,&journal,index,&c.0)?)),
            SessionAction::Partial{actual,journal,reason}=>Ok(json!(s.partial(&actual,&journal,&reason)?)),
            SessionAction::ConfirmExport{actual,journal,artifact}=>{
                if c.0.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
                let result=confirm_export(s.validation(),&actual,&journal,&artifact)?;
                if c.0.load(Ordering::Relaxed){return Err(Failure::Cancelled)}
                Ok(json!(result))
            }
        }
    })()))
}
/// # Safety
/// Release exactly once, never concurrently with a call using it.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_snapshot_free_v1(s:*mut AntCutIndexSnapshotV1){
    if !s.is_null(){unsafe{drop(Box::from_raw(s))}}
}
/// # Safety
/// Release exactly once, never concurrently with a call using it.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_index_session_free_v1(s:*mut AntCutIndexSessionV1){
    if !s.is_null(){unsafe{drop(Box::from_raw(s))}}
}
