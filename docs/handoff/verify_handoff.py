"""Offline integrity check for this handoff, not a runtime or provider test.

Run from anywhere: python3 -I -B docs/handoff/verify_handoff.py
Requires Python 3.9+, a clean byte-preserving checkout, and no external modules.
This does not inspect the user's projects, execute patches or send requests.
"""
import hashlib
import json
import re
import stat
import sys
from pathlib import Path, PurePosixPath

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read(path):
    rel = PurePosixPath(path)
    require(not rel.is_absolute() and str(rel) == path
            and ".." not in rel.parts and ".git" not in rel.parts
            and ":" not in path and "\\" not in path, "unsafe relative path")
    file = ROOT.joinpath(*rel.parts)
    require(file.resolve() == file and stat.S_ISREG(file.lstat().st_mode)
            and file.stat().st_size <= 4194304, f"not a normal input: {path}")
    return file.read_bytes()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def check_snapshot():
    catalog = json.loads(read("docs/handoff/snapshot.json"))
    require(catalog["schema"] == 1, "unsupported schema")
    files = catalog["files"]
    require(len(files) == catalog["count"] and len(files) >= 900, "file count")
    require(len(set(k.casefold() for k in files)) == len(files), "case collision")
    for name, expected in files.items():
        data = read(name)
        require(len(data) == expected["bytes"] and digest(data) == expected["sha256"],
                f"byte mismatch: {name} (check core.autocrlf)")
    print(f"Snapshot: {len(files)} tracked projection files match.")


def apply_in_memory(before, patch):
    """Accept only the exact UTF-8 unified diffs produced for this snapshot."""
    lines = patch.decode("utf-8").splitlines(keepends=True)
    i = 0
    after = {}
    while i < len(lines):
        require(lines[i].startswith("--- a/") and lines[i+1].startswith("+++ b/")
                and lines[i][6:] == lines[i+1][6:], "unexpected patch header")
        key = lines[i][6:-1]
        i += 2
        require(key in before and key not in after, "unlisted or repeated file")
        old = before[key].decode("utf-8").splitlines(keepends=True)
        position = 0
        result = []
        while i < len(lines) and not lines[i].startswith("--- "):
            m = re.fullmatch(r"@@ -(\d+),(\d+) \+(\d+),(\d+) @@\n", lines[i])
            require(m is not None, f"invalid hunk: {key}")
            l, u, j, v = map(int, m.groups())
            i += 1
            require(position <= l - 1 <= len(old), "old line range")
            result += old[position:l-1]
            position = l - 1
            require(len(result) == j - 1, "new line range")
            while (i < len(lines) and lines[i][0] in " +-"
                   and not lines[i].startswith("--- ")):
                prefix, text = lines[i][0], lines[i][1:]
                i += 1
                if prefix in " -":
                    require(position < len(old) and old[position] == text,
                            f"stale patch context: {key}")
                    position += 1
                if prefix in " +":
                    result.append(text)
            require(position == l-1+u and len(result) == j-1+v, "hunk length")
        result += old[position:]
        after[key] = "".join(result).encode("utf-8")
    require(set(after) == set(before), "patch member mismatch")
    return after


def check_patches():
    directory = "docs/handoff/experiments/"
    spec = json.loads(read(directory + "manifest.json"))
    require(spec["base"] == "H01c02" and spec["schema"] == 1, "wrong base")
    expected = [["01-connection-check.patch", "02-explicit-effort.patch"],
                ["03-history-draft.patch"]]
    require(spec["order"] == expected, "unexpected dependency graph")
    for stack in expected:
        overlay = {}
        for name in stack:
            record = spec["experiments"][name]
            text = read(directory + name)
            require(len(text) == record["bytes"]
                    and digest(text) == record["sha256"], f"bad patch: {name}")
            sources = {}
            for member, pins in record["files"].items():
                old = overlay[member] if member in overlay else read(member)
                require(digest(old) == pins[0], f"wrong predecessor: {member}")
                sources[member] = old
            changed = apply_in_memory(sources, text)
            for member, new in changed.items():
                require(digest(new) == record["files"][member][1],
                        f"unexpected patch result: {member}")
            overlay.update(changed)
            print(f"Text only: {name} ({len(changed)} files) matches.")


def check_record():
    record = json.loads(read("docs/handoff/first-cut.json"))
    require(record["source_snapshot"] == "H01c02" and record["revision"] == [1, 2],
            "draft identity")
    require(record["canvas"] == [1920, 1080, 30], "canvas")
    require(sum(record["samples"].values()) == 50, "sample count")
    calls = record["application_counters"]
    require([sum(r[k] for r in calls) for k in ("calls", "input", "output")]
            == [14, 20221, 4116], "local usage counters")
    clips = record["clips"]
    require([[c[k] for k in ("asset", "source_ms", "start_ms", "duration_ms")]
             for c in clips] == [["B", 0, 0, 2000], ["B", 9000, 2000, 2000],
                                 ["B", 17000, 4000, 3000]], "geometry")
    end = 0
    for clip in clips:
        require(clip["start_ms"] == end and clip["duration_ms"] > 0, "gap")
        end += clip["duration_ms"]
        require(end * 30 % 1000 == 0, "not on project frame grid")
    require(end == 7000, "duration")
    print("Redacted draft: 3 clips, 7000 ms; expected 210 frames on the project grid.")
    print("No app launched; no media, provider or invoice verified here.")


def main():
    check_snapshot()
    check_patches()
    check_record()


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, IndexError, TypeError, OSError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
