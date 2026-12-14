"""Actual helper loopback for the ordinary no-media opaque v1 route.

Synthetic data only. Relay tests intentionally give candidate content the host
must later reject: helper transport success does not grant authority. A Windows
source helper built on Mac proves protocol parity, not native Windows runtime.
"""
import argparse
import copy
import hashlib
import json
import os
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


def compact(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


def seal(raw):
    return {"version": 1, "payloadJson": raw, "sha256": hashlib.sha256(raw.encode()).hexdigest()}


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--helper", required=True, type=Path)
    cli.add_argument("--kind", required=True, choices=("swift", "windows"))
    args = cli.parse_args()
    nonce = "d" + "ab" * 16
    alias = lambda s: nonce + "_" + s
    project = {
        "id": alias("P1"), "revision": 4, "width": 1920, "height": 1080, "fps": 30,
        "clips": [
            {"id": alias("C2"), "editRef": alias("C2"), "displayRef": "C1",
             "assetId": alias("A9"), "videoLane": alias("L3"), "track": "video",
             "startMs": 0, "inMs": 100, "durationMs": 3000, "volume": 0.8,
             "crop": {"x": 0, "width": 100}, "mixEnvelope": [{"timeMs": 0, "gain": 0.7}]},
            {"id": alias("C4"), "assetId": alias("A10"), "track": "voice",
             "pairId": alias("R5"), "voicePreset": alias("V6"), "durationMs": 3000},
            {"id": alias("C7"), "track": "subtitle", "text": "合成字幕",
             "paragraphVoiceId": alias("C4"), "pairId": alias("R5"),
             "captionStyleId": alias("S8"), "durationMs": 1000,
             "graphic": {"kind": "card", "items": [{"label": "标题", "value": "说明"}]}},
        ],
        "assets": [
            {"id": alias("A9"), "editRef": alias("A9"), "displayRef": "A1",
             "kind": "video", "durationMs": 4000, "name": "合成画面.mov"},
            {"id": alias("A10"), "kind": "audio", "durationMs": 4000,
             "audioLibrary": {"id": alias("B11"), "kind": "music", "title": "合成音色"}},
        ],
        "markers": [{"id": alias("M12"), "atMs": 500, "label": "切点"}],
        "exportSegments": [{"id": alias("E13"), "name": "片段", "startMs": 0, "endMs": 2000}],
        "workRange": {"startMs": 0, "endMs": 3000},
    }
    payload = {"version": 1, "dispatch": nonce, "prompt": "把 C1 的音量调小，保留 A1 原画面和字幕。",
               "project": project, "executionMode": "plan", "requiresTimelineEdit": True,
               "selectedClipId": alias("C2"), "selectedClipIds": [alias("C2"), alias("C7")],
               "playheadMs": 500, "sourceStudy": False, "pendingExport": False}
    candidate = {"version": 1, "dispatch": nonce, "reply": "候选方案",
                 "commands": [{"type": "volume", "clipId": alias("C2"), "volume": 0.5},
                              {"type": "subtitle", "clipId": alias("C7"), "fontSize": 42}]}
    posts, errors, responses = [], [], []
    expected = {"raw": compact(payload), "hash": ""}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_): pass
        def do_POST(self):
            raw = self.rfile.read(int(self.headers["Content-Length"]))
            posts.append(raw)
            try:
                body = json.loads(raw)
                assert self.path == "/v1/chat/completions"
                assert self.headers.get("Authorization") == "Bearer fixture-only"
                assert self.headers.get("x-opencode-session") is None
                assert set(body) == {"model", "stream", "messages"}
                assert body["model"] == "generic-fixture-model" and body["stream"] is False
                assert len(body["messages"]) == 2
                assert body["messages"][0]["role"] == "system"
                system = body["messages"][0]["content"]
                assert "dispatch-local" in system and "metadata only" in system
                assert body["messages"][1] == {"role": "user", "content": expected["raw"]}
                forbidden = ("providerEnvelope", "plannerRoute", "payloadJson", expected["hash"],
                             "fixture-only", "PRIVATE_NATIVE", "sessionId")
                assert all(x.encode() not in raw for x in forbidden)
                assert responses, "unexpected retry/redirect/double POST"
                status, body_bytes, headers = responses.pop(0)
            except Exception as e:
                errors.append(repr(e))
                status, body_bytes, headers = 500, b"{}", {}
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body_bytes)))
            for k, v in headers.items(): self.send_header(k, v)
            self.end_headers()
            try: self.wfile.write(body_bytes)
            except BrokenPipeError: pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    cases = 0
    no_posts = 0
    raw_relays = 0
    one_post_denials = 0
    def response(text):
        outer = {"model": "generic-fixture-model", "usage": {"prompt_tokens": 3, "completion_tokens": 2},
                 "choices": [{"message": {"content": text}}]}
        return 200, compact(outer).encode(), {}
    try:
        route = {"version": 1, "kind": "api", "endpoint": f"http://127.0.0.1:{server.server_port}/v1",
                 "model": "generic-fixture-model", "dispatch": nonce}
        req = {"op": "opaqueGenericPlan", "plannerRoute": route,
               "connection": {**{k: route[k] for k in ("kind","endpoint","model")}, "apiKey": "fixture-only"},
               "providerEnvelope": seal(compact(payload))}
        with tempfile.TemporaryDirectory(prefix="antcut-generic-wire-") as tmp:
            env = dict(os.environ, HOME=tmp, TMPDIR=tmp, TMP=tmp, TEMP=tmp,
                       HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                       ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                       http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                       all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")
            def invoke(request):
                wire = request if isinstance(request, str) else compact(request)
                p = subprocess.run([str(args.helper.resolve())], input=wire.encode(),
                                   capture_output=True, env=env, timeout=40, check=True)
                return json.loads(p.stdout)
            def invalid(request):
                nonlocal cases, no_posts
                before = len(posts)
                r = invoke(request)
                assert r.get("error") and "rawCandidate" not in r and len(posts) == before and not errors, (r, errors)
                cases += 1
                no_posts += 1
            def exchange(request, packet, raw=None):
                nonlocal cases, raw_relays, one_post_denials
                before = len(posts)
                expected.update(raw=request["providerEnvelope"]["payloadJson"],
                                hash=request["providerEnvelope"]["sha256"])
                responses.append(packet)
                r = invoke(request)
                assert not errors and not responses and len(posts) == before + 1, (r, errors)
                if raw is None:
                    assert r.get("error") and "rawCandidate" not in r, r
                    one_post_denials += 1
                else:
                    assert set(r) == {"rawCandidate", "usage"} and r["rawCandidate"] == raw, r
                    usage = r["usage"]
                    assert usage["remoteRequests"] == 1 and usage["model"] == "generic-fixture-model"
                    assert usage["provider"] == "api" and usage.get("input") == 3 and usage.get("output") == 2
                    raw_relays += 1
                cases += 1
            # Raw valid and deliberately invalid model candidates reach only
            # the host decoder. This verifies no helper parsing/reconstruction.
            for raw in (compact(candidate), "  \n" + compact(candidate) + "\r\n ",
                        '{"version":1,"version":2,"dispatch":"' + nonce + '"}',
                        '{"reply":"first","\\u0072eply":"second"}',
                        compact({**candidate,"dispatch":"d"+"cd"*16}),
                        compact({**candidate,"commands":[{"type":"volume","clipId":alias("A9"),"volume":0.1}]}),
                        compact({**candidate,"commands":[{"type":"unsupported","path":"PRIVATE_NATIVE"}]}),
                        "not JSON"):
                exchange(req, response(raw), raw)
            # The outer provider response, unlike content, has a strict
            # single-string envelope; no SSE, multipart or duplicate fallback.
            exchange(req, response([{"text": compact(candidate)}]))
            exchange(req, (200, b'{"choices":[{"message":{"content":"ok","content":"ambiguous"}}]}', {}))
            exchange(req, (200, b'{"choices":[{"message":{"content":"one"}},{"message":{"content":"two"}}]}', {}))
            exchange(req, (200, b'data: {"choices":[{"delta":{"content":"partial"}}]}\n\n', {}))
            exchange(req, response("x" * (1024*1024 + 1)))
            exchange(req, (302, b"", {"Location": f"http://127.0.0.1:{server.server_port}/unexpected"}))
            exchange(req, (429, b'{"error":{"message":"PRIVATE_NATIVE","code":"rate_limit_exceeded"}}', {}))
            minimal = {"version":1,"dispatch":nonce,"prompt":"当前时间线有什么可调整的？",
                       "project":{"id":alias("P1"),"revision":0},"requiresTimelineEdit":False}
            small = copy.deepcopy(req);small["providerEnvelope"] = seal(compact(minimal))
            exchange(small, response(compact(candidate)), compact(candidate))

            mutations = (
                lambda p: p.update(analysis=[]), lambda p: p.update(guidance=[]),
                lambda p: p.update(remainingCommands=[]), lambda p: p.update(verifiedSteps=[]),
                lambda p: p.update(style={}), lambda p: p.update(library={}),
                lambda p: p.update(executionMode="verify"), lambda p: p.update(sourceStudy=True),
                lambda p: p.update(pendingExport=True), lambda p: p.update(creativeAuthority=True),
                lambda p: p.update(prompt="编辑 /Users/private/source.mov"),
                lambda p: p["project"].update(path="PRIVATE_NATIVE"),
                lambda p: p["project"]["clips"][0].update(unknown=1),
                lambda p: p["project"]["clips"][0].update(crop={"unknown":1}),
                lambda p: p["project"]["clips"][0].update(assetId=alias("C4")),
                lambda p: p["project"]["clips"][0].update(assetId=alias("A99")),
                lambda p: p["project"]["clips"][0].update(assetId="PRIVATE_NATIVE"),
                lambda p: p["project"]["clips"][0].update(editRef=alias("C7")),
                lambda p: p["project"]["clips"][0].update(displayRef="C9"),
                lambda p: p["project"]["clips"][0].update(videoLane=alias("V3")),
                lambda p: p["project"]["clips"][1].update(voicePreset="d"+"cd"*16+"_V6"),
                lambda p: p["project"]["clips"][1].update(voicePreset=alias("V5")),
                lambda p: p["project"]["clips"][2].update(paragraphVoiceId=alias("V6")),
                lambda p: p["project"]["clips"][2].update(text="password: SECRET"),
                lambda p: p["project"]["clips"][2]["graphic"]["items"][0].update(sourcePath="secret"),
                lambda p: p["project"]["assets"][1]["audioLibrary"].update(id=alias("S11")),
                lambda p: p["project"]["assets"][1].update(name="c:/private/audio.wav"),
                lambda p: p["project"]["clips"].append(copy.deepcopy(p["project"]["clips"][0])),
                lambda p: p["project"]["markers"][0].update(id=alias("E12")),
                lambda p: p.update(selectedClipId=alias("A9")),
                lambda p: p.update(selectedClipIds=[alias("C2"),alias("C2")]),
                lambda p: p.update(selectedClipIds=[alias("C99")]),
                lambda p: p.update(dispatch="d"+"cd"*16),
            )
            for change in mutations:
                bad = copy.deepcopy(payload);change(bad)
                changed = copy.deepcopy(req);changed["providerEnvelope"] = seal(compact(bad))
                invalid(changed)
            for change in (
                lambda r: r.update(nativeDocument={}), lambda r: r.update(prompt="PRIVATE_NATIVE"),
                lambda r: r["plannerRoute"].update(dispatch="d"+"cd"*16),
                lambda r: r["plannerRoute"].update(model="wrong"),
                lambda r: r["connection"].update(kind="codex"),
                lambda r: r["connection"].update(sessionId=nonce),
                lambda r: r["connection"].update(unknown="PRIVATE_NATIVE"),
                lambda r: r["providerEnvelope"].update(sha256="0"*64),
                lambda r: r["providerEnvelope"].update(payloadJson='{"version":2,'+compact(payload)[1:]),
            ):
                bad = copy.deepcopy(req);change(bad);invalid(bad)
            dup = copy.deepcopy(req)
            dup["providerEnvelope"] = seal('{"version":1,' + compact(payload)[1:])
            invalid(dup)
            dup = copy.deepcopy(req)
            dup["providerEnvelope"] = seal(compact(payload).replace('"revision":4','"revision":4,"\\u0072evision":4'))
            invalid(dup)
            invalid('{"op":"opaqueGenericPlan",'+compact(req)[1:])  # strict outer duplicate
            for endpoint in ("http://192.0.2.10/v1", route["endpoint"]+"?unexpected=1",
                             route["endpoint"]+"/unexpected"):
                bad = copy.deepcopy(req);bad["connection"]["endpoint"]=endpoint;bad["plannerRoute"]["endpoint"]=endpoint
                invalid(bad)
    finally:
        server.shutdown()
        server.server_close()
    assert cases == no_posts + raw_relays + one_post_denials
    print(f"{args.kind}: {cases} actual synthetic opaque helper wire cases; {raw_relays} raw relays, "
          f"{one_post_denials} single POST denials, {no_posts} zero POST denials; no native execution/platform proof")


if __name__ == "__main__":
    main()
