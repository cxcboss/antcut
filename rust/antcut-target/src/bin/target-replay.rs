//! Line-oriented offline selector CLI. First line is a UTF-8 prompt. Second line: head mark-in mark-out flags.
//! Following lines: start end lane flags for each snapshot row, separated by spaces.
use antcut_target::{resolve, Clip, Ctx};
use std::io::{self, Read};
fn parse<T: std::str::FromStr>(v: &str) -> Result<T, &'static str> {
    v.parse().map_err(|_| "invalid numeric field")
}
fn run() -> Result<(), &'static str> {
    let mut buf = String::new();
    io::stdin()
        .take(12_000_001)
        .read_to_string(&mut buf)
        .map_err(|_| "input must be UTF-8")?;
    if buf.len() > 12_000_000 {
        return Err("input too large");
    }
    let mut lines = buf.lines();
    let q = lines.next().ok_or("missing prompt")?;
    let c: Vec<_> = lines
        .next()
        .ok_or("missing context")?
        .split_whitespace()
        .collect();
    if c.len() != 4 {
        return Err("context requires four fields");
    }
    let ctx = Ctx {
        playhead_ms: parse(c[0])?,
        mark_start_ms: parse(c[1])?,
        mark_end_ms: parse(c[2])?,
        flags: parse(c[3])?,
        reserved: 0,
    };
    let mut clips = Vec::new();
    for line in lines.filter(|l| !l.trim().is_empty()) {
        if clips.len() >= 131072 {
            return Err("too many rows");
        }
        let f: Vec<_> = line.split_whitespace().collect();
        if f.len() != 4 {
            return Err("clip requires four fields");
        }
        clips.push(Clip {
            start_ms: parse(f[0])?,
            end_ms: parse(f[1])?,
            kind: parse(f[2])?,
            flags: parse(f[3])?,
        });
    }
    let out = resolve(q, &clips, ctx);
    println!(
        "{{\"version\":1,\"tag\":{},\"index\":{},\"anchor\":{},\"lane\":{}}}",
        out.tag, out.index, out.anchor, out.lane
    );
    Ok(())
}
fn main() {
    if let Err(e) = run() {
        eprintln!("{e}");
        std::process::exit(2)
    }
}
