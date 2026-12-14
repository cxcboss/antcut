//! Small *host-only* test transport. stdin contains trusted host guard/base
//! snapshot plus untrusted planner intent in separate objects. Calling this
//! executable with planner-generated guard/receipt would defeat the boundary.
use crate::*;
use serde::Deserialize;
use serde_json::{json, Value};
pub const MAX_INPUT: usize = 32 * 1024 * 1024;
pub const MAX_OUTPUT: usize = 64 * 1024 * 1024;
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Request {
    guard: Guard,
    intent: Intent,
    document: Value,
    action: Action,
}
#[derive(Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", deny_unknown_fields)]
enum Action {
    Validate,
    Next {
        actual: Value,
        journal: Journal,
        cancelled: bool,
    },
    VerifyStep {
        before: Value,
        after: Value,
        journal: Journal,
        index: usize,
    },
    ConfirmExport {
        actual: Value,
        journal: Journal,
        artifact: HostArtifact,
    },
    Partial {
        actual: Value,
        journal: Journal,
        reason: String,
    },
}
fn run(input: &[u8]) -> Result<Value, Failure> {
    let req: Request = serde_json::from_slice(input).map_err(|_| Failure::Schema)?;
    let plan = validate(&req.guard, &req.intent, &req.document)?;
    match req.action {
        Action::Validate => Ok(json!(plan)),
        Action::Next {
            actual,
            journal,
            cancelled,
        } => Ok(json!(next(&plan, &actual, &journal, cancelled)?)),
        Action::VerifyStep {
            before,
            after,
            journal,
            index,
        } => Ok(json!(verify_step(&plan, &before, &after, &journal, index)?)),
        Action::ConfirmExport {
            actual,
            journal,
            artifact,
        } => Ok(json!(confirm_export(&plan, &actual, &journal, &artifact)?)),
        Action::Partial {
            actual,
            journal,
            reason,
        } => Ok(json!(failure_after_prefix(
            &plan, &actual, &journal, &reason
        )?)),
    }
}
pub fn request_bytes(input: &[u8], only_fingerprint: bool) -> Vec<u8> {
    let result = if input.len() > MAX_INPUT {
        Err(Failure::Size)
    } else if only_fingerprint {
        serde_json::from_slice::<Value>(input)
            .map(|v| json!(fingerprint(&v)))
            .map_err(|_| Failure::Schema)
    } else {
        run(input)
    };
    let output = match result {
        Ok(v) => serde_json::to_vec(&json!({"ok":true,"result":v})).expect("Value serializable"),
        Err(e) => serde_json::to_vec(&json!({"ok":false,"failure":e})).expect("Value serializable"),
    };
    if output.len() > MAX_OUTPUT {
        serde_json::to_vec(&json!({"ok":false,"failure":Failure::Size}))
            .expect("Value serializable")
    } else {
        output
    }
}
