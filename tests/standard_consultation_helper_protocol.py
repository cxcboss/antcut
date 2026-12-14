"""Actual helper wire boundary only (synthetic loopback, no host grant).
Run each real Swift and Windows helper; Mac-host C++ is parity only.
"""
import argparse
import copy
import hashlib
import json
import os
import subprocess
import threading
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def compact(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(",", ":"))


def envelope(payload=None, raw=None):
    text = compact(payload) if raw is None else raw
    return {"version": 1, "payloadJson": text, "sha256": hashlib.sha256(text.encode()).hexdigest()}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--helper", type=Path, required=True)
    parser.add_argument("--kind", choices=("swift", "windows"), required=True)
    args = parser.parse_args()
    seen = []
    response = {"content": compact({"version": 1, "disposition": "answer", "advice": "先明确主线，再决定镜头节奏。"})}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            seen.append((body, self.path))
            data = compact({"choices": [{"message": {"content": response["content"]}, "finish_reason": "stop"}],
                            "usage": {"prompt_tokens": 8, "completion_tokens": 7}}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    url = f"http://127.0.0.1:{server.server_port}/v1"
    payload = {"version": 1, "purpose": "consultation", "prompt": "讨论一下剪辑节奏"}
    base = {"op": "standardConsultation", "providerEnvelope": envelope(payload),
            "connection": {"kind": "api", "endpoint": url, "model": "fixture-model"},
            "plannerRoute": {"version": 1, "kind": "api", "endpoint": url, "model": "fixture-model"}}
    env = {k: v for k, v in os.environ.items() if not k.startswith("ANTCUT_")}

    def run(request, expected_posts, success, raw=None):
        prior = len(seen)
        incoming = compact(request) if raw is None else raw
        proc = subprocess.run([str(args.helper.resolve())], input=incoming.encode(), stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, env=env, timeout=120, check=False)
        assert proc.returncode == 0, (args.kind, proc.returncode, proc.stderr.decode(errors="replace"))
        result = json.loads(proc.stdout)
        assert len(seen) - prior == expected_posts, (result, seen[prior:])
        if success:
            assert result.get("rawCandidate") == response["content"] and not result.get("error"), result
        else:
            assert result.get("error") and not result.get("rawCandidate"), result
        if expected_posts:
            body, path = seen[-1]
            assert path == "/v1/chat/completions" and body.get("model") == "fixture-model"
            messages = body["messages"]
            assert len(messages) == 2 and all(isinstance(m["content"], str) for m in messages)
            assert json.loads(messages[-1]["content"]) == payload
            assert "project" not in messages[-1]["content"] and "history" not in messages[-1]["content"]

    try:
        run(base, 1, True)
        response["content"] = compact({"version": 1, "disposition": "clarify", "question": "希望节奏快还是慢？"})
        run(base, 1, True)
        for extra in [("project", {"id": "native"}), ("history", ["private"]), ("attachments", []), ("prompt", payload["prompt"])]:
            q = copy.deepcopy(base)
            q[extra[0]] = extra[1]
            run(q, 0, False)
        for item in [dict(payload, project={"id": "x"}), dict(payload, history=[]),
                     dict(payload, prompt=payload["prompt"] + " 4a241674-0b7e-496e-88e8-5fd97d189d61"),
                     dict(payload, prompt="请解释 /private/fixture.mp4")]:
            q = copy.deepcopy(base)
            q["providerEnvelope"] = envelope(item)
            run(q, 0, False)
        q = copy.deepcopy(base); q["providerEnvelope"]["sha256"] = "a" * 64; run(q, 0, False)
        q = copy.deepcopy(base); q["connection"]["sessionId"] = "private"; run(q, 0, False)
        q = copy.deepcopy(base); q["plannerRoute"]["model"] = "wrong"; run(q, 0, False)
        q = copy.deepcopy(base); q["providerEnvelope"] = envelope(raw='{"version":1,"purpose":"consultation","prompt":"a","prompt":"b"}'); run(q, 0, False)
        run(base, 0, False, raw=compact(base)[:-1]+',"op":"standardConsultation"}')
        for invalid in [
            {"version": 1, "disposition": "answer", "advice": "建议", "commands": [{"type": "export"}]},
            {"version": 1, "disposition": "edit", "advice": "建议"},
            {"version": 1, "disposition": "answer", "advice": "4a241674-0b7e-496e-88e8-5fd97d189d61"},
            {"version": 1, "disposition": "answer", "advice": ""},
            {"version": 1, "disposition": "answer", "reply": "旧通用字段"},
            {"version": 1, "disposition": "clarify", "advice": "错误字段"},
        ]:
            response["content"] = compact(invalid)
            run(base, 1, False)
        response["content"] = '{"version":1,"disposition":"answer","advice":"建议","advice":"重复"}'
        run(base, 1, False)
        print("STANDARD_CONSULTATION_HELPER two valid exact prompt-only advice/question POSTs, thirteen malformed/private outer+inner zero-POST refusals, seven invalid responses; no host authority inferred")
    finally:
        server.shutdown()
        server.server_close()
        thread.join()


if __name__ == "__main__":
    main()
