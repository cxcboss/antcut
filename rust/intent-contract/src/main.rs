//! Host-only command-line test transport.
use antcut_intent_contract::protocol::{request_bytes, MAX_INPUT};
use std::io::{self, Read, Write};
fn main() {
    let mut input = Vec::new();
    if io::stdin()
        .take((MAX_INPUT + 1) as u64)
        .read_to_end(&mut input)
        .is_err()
    {
        input = b"invalid input".to_vec();
    }
    let answer = request_bytes(
        &input,
        std::env::args().nth(1).as_deref() == Some("--hash-document"),
    );
    let _ = io::stdout().write_all(&answer);
}
