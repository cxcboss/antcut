"""Replay provider verification envelopes using the actual assistant executable.

All requests use a local synthetic HTTP server and an invented project. This
checks transport, strict envelope validation and bounded correction only; it
does not execute commands, grade an external model, or qualify another OS.
Usage: python3 tests/provider_completion_protocol.py --helper <AntAssistant> --kind swift|windows
"""
import argparse
from contextlib import contextmanager
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from pathlib import Path
import json
import hashlib
import os
import subprocess
import tempfile
import threading
import time
from provider_envelope_fixture import seal_fixture


def completion(status, commands, summary="合成验收"):
    return {"reply": "合成回复", "commands": commands, "completionCheck": {"status": status, "summary": summary}}


ONE = {"type": "volume", "clipId": "synthetic-c", "volume": 0.5}
SIXTEEN = [dict(ONE) for _ in range(16)]
BASE = {
    "op": "plan", "prompt": "检查本次已授权修改后的实际草稿", "executionMode": "verify",
    "project": {"id": "synthetic-p", "revision": 12,
                "assets": [{"id": "synthetic-a", "editRef": "A1", "durationMs": 3000, "kind": "video",
                            "path": "/synthetic/never-accessed.mp4",
                            "proxyPath": "/synthetic/never-accessed-proxy.mp4"}],
                "clips": [{"id": "synthetic-c", "editRef": "C1", "track": "video", "assetId": "synthetic-a",
                           "startMs": 0, "inMs": 0, "durationMs": 2000, "volume": 1}]},
    "verifiedSteps": [{"type": "trim", "saved": True, "clipId": "C1", "actualDurationMs": 2000}],
    "technicalReview": {"pictureContinuous": True}, "requiresTimelineEdit": True,
}


@contextmanager
def local_provider(responses, delays=()):
    seen = []
    event = threading.Event()

    class Endpoint(BaseHTTPRequestHandler):
        def do_POST(self):
            payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            user = next(m["content"] for m in payload["messages"] if m["role"] == "user")
            system = next(m["content"] for m in payload["messages"] if m["role"] == "system")
            seen.append({"input": json.loads(user), "system": system})
            event.set()
            index = len(seen) - 1
            if index < len(delays):
                time.sleep(delays[index])
            reply = responses[min(index, len(responses) - 1)]
            body = json.dumps({
                "choices": [{"message": {"role": "assistant", "content":
                                          reply if isinstance(reply, str) else json.dumps(reply, ensure_ascii=False)}}],
                "usage": {"prompt_tokens": 7, "completion_tokens": 3, "prompt_cache_hit_tokens": 1}
            }).encode()
            try:
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            except OSError:
                pass

        def log_message(self, *_):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Endpoint)
    server.daemon_threads = True
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield f"http://127.0.0.1:{server.server_port}/v1", seen, event
    finally:
        server.shutdown()
        server.server_close()
        thread.join()


def execute(executable, kind, responses, extra=None, delays=(), stop=False, timeout_probe=False, envelope=True, corrupt=False, forbidden=False):
    with tempfile.TemporaryDirectory(prefix="antcut-provider-protocol-") as folder:
        with local_provider(responses, delays) as (endpoint, seen, event):
            request = json.loads(json.dumps(BASE))
            request.update(extra or {})
            request["connection"] = {"kind": "api", "model": "model-alpha", "endpoint": endpoint}
            if timeout_probe:
                request["connection"]["probeTimeout"] = 500 if kind == "windows" else 1
            if envelope:
                request = seal_fixture(request)
                if corrupt: request["providerEnvelope"]["sha256"] = "0" * 64
                if forbidden:
                    # A digest is not permission: even a correctly sealed
                    # envelope with a raw private nested key must fail before POST.
                    projected=json.loads(request["providerEnvelope"]["payloadJson"])
                    projected["project"]["assets"][0]["path"]="/synthetic/private-must-not-leak.mp4"
                    raw=json.dumps(projected,ensure_ascii=False,separators=(",",":"))
                    request["providerEnvelope"]["payloadJson"]=raw
                    request["providerEnvelope"]["sha256"]=hashlib.sha256(raw.encode()).hexdigest()
            env = dict(os.environ, HOME=folder, TMPDIR=folder, TMP=folder, TEMP=folder)
            process = subprocess.Popen([str(executable)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                       stderr=subprocess.PIPE, env=env)
            try:
                data = json.dumps(request, ensure_ascii=False).encode()
                if stop:
                    process.stdin.write(data)
                    process.stdin.close()
                    assert event.wait(8), "provider never received the test request"
                    process.terminate()
                    process.wait(timeout=5)
                    assert len(seen) == 1, "cancelled helper retried"
                    return {}, seen
                stdout, stderr = process.communicate(input=data, timeout=30)
                assert process.returncode == 0, (process.returncode, stderr[:300])
                return json.loads(stdout), scene_copy(seen)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)


def scene_copy(rows):
    return json.loads(json.dumps(rows))


def assert_retry(result, seen, reason, status, count=None):
    assert len(seen) == 2, f"expected one bounded correction, got {len(seen)}"
    first, second = scene_copy(seen)
    feedback = second["input"].pop("validationFeedback")
    repair = second["input"].pop("verificationRepair")
    assert isinstance(feedback, str) and feedback
    assert repair["reason"] == reason
    assert repair["previousStatus"] == status
    if count is not None:
        assert repair["previousCommandCount"] == count
    assert first["input"] == second["input"], "retry changed source/current-draft context"
    assert "needsChanges" in second["system"] and "blocked" in second["system"]
    assert "上一轮命令没有执行" in second["system"], "repair prompt lost actual command status"
    assert "verificationRepair" in second["system"], "repair prompt missing explicit schema correction"
    assert not any(k in first["input"]["project"]["assets"][0] for k in ("path", "proxyPath", "sourcePath", "filePath"))
    checks = result["planChecks"]
    assert len(checks) == 2 and checks[0]["reason"] == reason and checks[0]["retry"] is True
    assert checks[0].get("rawCommandCount") == count if count is not None else True
    assert result["usage"]["remoteRequests"] == 2


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--helper", type=Path, required=True)
    ap.add_argument("--kind", choices=("windows", "swift"), required=True)
    args = ap.parse_args()
    executable = args.helper.resolve(strict=True)
    cases = []

    def run(name, responses, *, extra=None, delays=(), stop=False, timeout_probe=False):
        result, seen = execute(executable, args.kind, responses, extra, delays, stop, timeout_probe)
        cases.append({"case": name, "requests": len(seen), "resultKeys": sorted(result),
                      "checks": result.get("planChecks", []),
                      "status": result.get("completionCheck", {}).get("status")})
        return result, seen

    if args.kind == "swift":
        reply = {"reply": "请确认范围", "commands": []}
        project = dict(BASE["project"], clips=[])
        _, first = run("picture-first-cut", [reply], extra={
            "executionMode": "plan", "prompt": "帮我剪个节奏快一点的短视频",
            "project": project, "analysis": [{"assetId": "synthetic-a"}]})
        _, follow = run("picture-follow-up", [reply], extra={
            "executionMode": "plan", "prompt": "把后面剪紧凑一点"})
        assert first and "每次切换带来新信息" in first[0]["system"]
        assert follow and "手动留白和字幕时码" in follow[0]["system"]
        assert "每次切换带来新信息" not in follow[0]["system"]
        assert "手动留白和字幕时码" not in first[0]["system"]

    for mode in ("missing", "tampered", "forbidden", "private-prompt"):
        denied, seen = execute(executable, args.kind, [completion("passed", [])], extra={"prompt":"字幕写成 /synthetic/private.mp4"} if mode=="private-prompt" else None,
                               envelope=mode!="missing", corrupt=mode=="tampered", forbidden=mode=="forbidden")
        assert "error" in denied and not seen, "unprojected helper request reached provider"
        cases.append({"case": "privacy-envelope-"+mode, "requests": len(seen), "resultKeys": sorted(denied)})
    # Structurally equivalent to reported raw 16 then 0; not the original
    # unknown model operations. A repeated contradiction must remain an error.
    bad, seen = run("two-conflicting-envelopes", [completion("passed", SIXTEEN), completion("needsChanges", [])])
    assert_retry(bad, seen, "completion_commands_inconsistent", "passed", 16)
    assert "error" in bad and "commands" not in bad and "completionCheck" not in bad
    assert bad["planChecks"][1]["reason"] == "completion_commands_inconsistent"
    assert bad["planChecks"][1]["rawCommandCount"] == 0 and bad["planChecks"][1]["retry"] is False

    fixed, seen = run("correct-real-repair", [completion("passed", SIXTEEN), completion("needsChanges", [ONE])])
    assert_retry(fixed, seen, "completion_commands_inconsistent", "passed", 16)
    assert fixed["completionCheck"]["status"] == "needsChanges" and fixed["commands"] == [ONE], "lost real repair"

    for status in ("passed", "informational", "blocked"):
        fixed, seen = run("correct-" + status, [completion(status, [ONE]), completion(status, [])])
        assert_retry(fixed, seen, "completion_commands_inconsistent", status, 1)
        assert fixed["completionCheck"]["status"] == status and fixed["commands"] == []
    fixed, seen = run("empty-needsChanges-to-honest-blocked", [completion("needsChanges", []),
                     completion("blocked", [], "所需素材不足，未修改")])
    assert_retry(fixed, seen, "completion_commands_inconsistent", "needsChanges", 0)
    assert fixed["completionCheck"]["status"] == "blocked" and fixed["commands"] == []

    variants = [
        ("missing-status", {"commands": []}, "completion_check_missing", "missing", 0),
        ("invalid-status", completion("PRIVATE_SYNTHETIC_STATUS", []), "completion_status_invalid", "invalid", 0),
        ("empty-summary", completion("passed", [], " "), "completion_summary_missing", "passed", 0),
        ("bad-array", completion("passed", {"type": "volume"}), "plan_commands_invalid", "passed", None),
        ("null-array", completion("passed", None), "plan_commands_invalid", "passed", None),
        ("invalid-entry", completion("needsChanges", [{"volume": 0.5}]), "plan_command_type_missing", "needsChanges", 1),
        ("oversized-array", completion("needsChanges", [ONE] * 251), "plan_commands_invalid", "needsChanges", 251),
        ("lookup-list", dict(completion("passed", []), managerLookups=[{"kind": "memories"}]),
         "completion_lookup_not_allowed", "passed", 0),
        ("lookup-object", dict(completion("passed", []), managerLookups={"kind": "memories"}),
         "completion_lookup_not_allowed", "passed", 0),
        ("non-json", "incomplete", "plan_reply_not_json", "missing", None),
    ]
    for name, response, reason, status, count in variants:
        fixed, seen = run("correct-" + name, [response, completion("blocked", [])])
        assert_retry(fixed, seen, reason, status, count)
        assert "PRIVATE_SYNTHETIC_STATUS" not in json.dumps(seen[1], ensure_ascii=False)
        assert fixed["completionCheck"]["status"] == "blocked" and fixed["commands"] == []

    for status in ("passed", "informational", "blocked", "needsChanges"):
        commands = [ONE] if status == "needsChanges" else []
        good, seen = run("valid-" + status, [completion(status, commands)])
        assert len(seen) == 1 and good["commands"] == commands and good["completionCheck"]["status"] == status
        assert "error" not in good and good["usage"]["remoteRequests"] == 1
    legacy, seen = run("legacy-omitted-empty-commands", [{"completionCheck": {"status": "passed", "summary": "旧兼容"}}])
    assert len(seen) == 1 and legacy["commands"] == [] and "error" not in legacy

    private = {"history": [{"text": "SYNTHETIC_PRIVATE_CONTEXT"}], "conversation": [{"text": "synthetic"}],
               "memories": [{"text": "synthetic"}], "manualEdits": [{"text": "synthetic"}]}
    creative, seen = run("creative-repair-minimized", [completion("needsChanges", []), completion("needsChanges", [ONE])],
                         extra=dict(private, creativeAuthority=True, sourceStudy=True,
                                    analysis=[{"assetId": "synthetic-a", "segments": [{"description": "synthetic frame"}]}]))
    assert_retry(creative, seen, "completion_commands_inconsistent", "needsChanges", 0)
    for item in seen:
        assert "SYNTHETIC_PRIVATE_CONTEXT" not in json.dumps(item["input"])
        assert not set(private).intersection(item["input"])
        assert item["input"]["analysis"] and item["input"]["creativeAuthority"]
        assert item["input"]["requiresTimelineEdit"] is True
    assert creative["commands"] == [ONE]

    typed, seen = run("typed-reject-no-retry", [completion("needsChanges", []), completion("needsChanges", [ONE])],
                       extra=dict(private, typedIntentContract={"mode": "bound", "nativeCommands": [ONE]}))
    assert len(seen) == 1 and "error" in typed and "commands" not in typed
    assert not set(private).intersection(seen[0]["input"])
    assert typed["planChecks"][0]["retry"] is False

    timeout, seen = run("second-transport-timeout", [completion("needsChanges", []), completion("needsChanges", [ONE])],
                         delays=(0, 2), timeout_probe=True)
    assert len(seen) == 2 and "error" in timeout and "commands" not in timeout and "completionCheck" not in timeout
    assert len(timeout["planChecks"]) == 1 and timeout["planChecks"][0]["retry"] is True
    _, seen = run("stop-inflight", [completion("needsChanges", [])], delays=(2,), stop=True)
    assert len(seen) == 1

    print(json.dumps({"helperKind": args.kind, "cases": cases, "count": len(cases),
                      "scope": "actual helper protocol only; no command execution"}, ensure_ascii=False))


if __name__ == "__main__":
    main()
