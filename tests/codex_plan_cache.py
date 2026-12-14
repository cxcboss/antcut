"""Check Codex plan reuse, privacy and invalidation without a model service."""
from concurrent.futures import ThreadPoolExecutor
from copy import deepcopy
import json
from pathlib import Path
import subprocess
import sys
from provider_envelope_fixture import seal_fixture
from tempfile import TemporaryDirectory


def check(worker, folder):
    cli = folder / "fixture-cli"
    journal = folder / "calls.jsonl"
    cli.write_text("""#!/usr/bin/env python3
import fcntl, json, pathlib, sys, time
body = json.load(sys.stdin)
journal = pathlib.Path(__file__).with_name("calls.jsonl")
with journal.open("a") as f:
    fcntl.flock(f, fcntl.LOCK_EX)
    f.write(json.dumps(body, ensure_ascii=False) + "\\n")
time.sleep(0.05)
if body.get("prompt") == "把选中片段的音量调到35%。":
    commands = [{"type":"volume","clipId":body["selectedClipId"],"volume":.35}]
else:
    commands = [{"type":"subtitle","startMs":0,"durationMs":500,"text":"出发"}]
reply = {"reply":"收到", "commands":commands}
if body.get("prompt") == "重试不完整的剪辑指令" and sum(
        json.loads(line).get("prompt") == body["prompt"] for line in journal.read_text().splitlines()) == 1:
    reply["commands"] = {"type":"subtitle"}
pathlib.Path(sys.argv[sys.argv.index("-o") + 1]).write_text(json.dumps(reply))
print(json.dumps({"type":"turn.completed","usage":{"input_tokens":100,"cached_input_tokens":8,"output_tokens":12}}))
""")
    cli.chmod(0o700)
    secret = "fixture-value-must-stay-local"
    request = {
        "op": "plan", "cacheDir": str(folder), "planRequestId": "round-1",
        "connection": {"kind": "codex", "cliPath": str(cli), "model": "fixture", "apiKey": secret},
        "project": {"id": "draft", "clips": [
            {"id": clip, "track": "video", "durationMs": 1000, "startMs": at}
            for clip, at in [("a", 0), ("b", 1000)]
        ]},
        "selectedClipId": "a", "prompt": "把选中片段的音量调到35%。", "history": [],
    }

    def run(req):
        result = json.loads(subprocess.check_output(
            [worker], input=json.dumps(seal_fixture(req), ensure_ascii=False).encode(), timeout=15
        ))
        assert "error" not in result, result
        return result

    def hit(req, expected):
        result = run(req)
        assert result["cached"] is expected
        usage = result["usage"]
        assert usage["remoteRequests"] == (0 if expected else 1)
        assert [usage[k] for k in ["input", "cached", "output"]] == (
            [0, 0, 0] if expected else [100, 8, 12]
        )
        if expected:
            assert usage["localHits"] == 1
            assert [usage["savedInputTokens"], usage["savedOutputTokens"]] == [100, 12]
        return result["commands"]

    first = hit(request, False)
    assert hit(request, True) == hit(dict(request, planRequestId="round-2"), True) == first
    assert hit(dict(request, selectedClipId="b"), False)[0]["clipId"] == "b"
    cut = deepcopy(request)
    cut["project"]["clips"][0]["durationMs"] = 900
    hit(cut, False)
    hit(dict(request, history=[{"label": "改过切点"}]), False)
    hit(dict(request, conversation=[{"role": "assistant", "text": "上一轮"}]), False)
    hit(dict(request, connection=dict(request["connection"], model="fixture-2")), False)
    updated = dict(request, style={"version": 2, "writing": "简明"})
    with ThreadPoolExecutor(max_workers=4) as jobs:
        results = list(jobs.map(run, [updated] * 4))
    assert sorted(r["usage"]["remoteRequests"] for r in results) == [0, 0, 0, 1]

    reference = folder / "reference.txt"
    reference.write_text("第一次")
    notes = dict(request, attachments=[{"path": str(reference), "role": "参考"}])
    hit(notes, False)
    hit(notes, True)
    reference.write_text("更新参考内容")
    hit(notes, False)

    # Same round may recover the plan, but a new edit must get a new add-subtitle proposal.
    prompt = "在 0 秒加半秒字幕「出发」。"
    general = dict(request, prompt=prompt, conversation=[{"role": "user", "text": prompt}],
                   library={"projects": [{"id": n, "name": n, "authorization": secret} for n in "abc"]})
    subtitle = hit(general, False)
    assert hit(general, True) == hit(dict(general, planRequestId="new-edit"), False) == subtitle
    legacy = dict(general)
    del legacy["planRequestId"]
    hit(legacy, False)
    hit(legacy, False)
    entries = [json.loads(line) for line in journal.read_text().splitlines()]
    assert set(entries[0]) == {"selectedClipId", "prompt"}
    assert "conversation" not in entries[-1] and "history" not in entries[-1]
    assert "projects" not in entries[-1].get("library", {}), "unrelated project index leaked"
    assert secret not in journal.read_text()
    files = list((folder / "codex-plans-v1").glob("*.json"))
    assert files and all(secret not in path.read_text() for path in files)
    for path in files:
        record = json.loads(path.read_text())
        if record["plan"]["commands"] == subtitle:
            record["plan"]["commands"] = [{"type": "notAnEditorCommand"}]
            path.write_text(json.dumps(record))
    assert hit(general, False) == subtitle
    repaired = run(dict(general, prompt="重试不完整的剪辑指令", planRequestId="repair-1"))
    assert repaired["commands"] == subtitle and repaired["usage"]["remoteRequests"] == 2, repaired
    assert repaired["usage"]["input"] == 200 and repaired["usage"]["output"] == 24, repaired
    print("Codex 规划缓存通过：目标、切点、历史、参考、参数、跨任务、并发和命中复验。")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="ant-plan-cache-fixture-") as temp:
        check(Path(sys.argv[1]).resolve(), Path(temp))
