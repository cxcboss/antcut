"""Compare two real Studio binaries; no network, user projects or credentials."""
import argparse
import csv
import json
import math
import os
from pathlib import Path
import random
import statistics
import subprocess
import sys

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--baseline", required=True, type=Path)
p.add_argument("--candidate", required=True, type=Path)
p.add_argument("--output", required=True, type=Path, help="new output directory")
p.add_argument("--cues", nargs="+", type=int, default=[50, 500, 2000])
p.add_argument("--blocks", type=int, default=6)
p.add_argument("--samples", type=int, default=5, help="recorded trials per block; plus one warm-up")
args = p.parse_args()
if args.blocks < 1 or not 1 <= args.samples <= 99 or any(n < 2 or n > 100000 for n in args.cues):
    p.error("invalid block/sample/cue count")
args.output.mkdir(parents=True, exist_ok=False)
bins = {"baseline": args.baseline.resolve(), "candidate": args.candidate.resolve()}
rng = random.Random(1152)
env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
rows = []
for n in args.cues:
    for block in range(args.blocks):
        order = list(bins)
        rng.shuffle(order)
        for variant in order:
            command = [str(bins[variant]), str(n), str(args.samples + 1)]
            proc = subprocess.run(command, check=True, capture_output=True, text=True, env=env, timeout=1800)
            lines = list(csv.reader(proc.stdout.splitlines()))
            if len(lines) != args.samples + 1:
                raise ValueError("missing sample")
            for nc, trial, duration, undo, redo, digest, queue in lines[1:]:
                if int(nc) != n:
                    raise ValueError("wrong fixture")
                rows.append(dict(cues=n, block=block, backend=variant, trial=int(trial),
                                 wall_ms=float(duration), undo_ms=float(undo), redo_ms=float(redo),
                                 queued_ms=float(queue), clips_sha256=digest))
    if len({r["clips_sha256"] for r in rows if r["cues"] == n}) != 1:
        raise RuntimeError(f"output mismatch at {n} cues")
    (args.output / "samples.json").write_text(json.dumps(rows, indent=1), encoding="utf-8")
summary = []
for n in args.cues:
    for v in bins:
        data = [r for r in rows if r["cues"] == n and r["backend"] == v]
        entry = dict(cues=n, backend=v, count=len(data))
        for field in ("wall_ms", "queued_ms", "undo_ms", "redo_ms"):
            values = sorted(r[field] for r in data)
            entry[field+"_p50"] = statistics.median(values)
            if len(values) >= 20:
                entry[field+"_p95"] = values[math.ceil(.95*len(values))-1]
        summary.append(entry)
print(json.dumps(summary, indent=2))
(args.output / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
