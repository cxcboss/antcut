"""Opt-in helper protocol: actual decoded scoped frames -> isolated loopback.

Run against actual Swift or Windows C++ helper. A C++ source helper on Mac is
protocol parity only, not genuine Windows qualification. No online credentials.
Not registered with CMake until explicitly reviewed.
"""
import argparse
import base64
import copy
import hashlib
import http.server
import json
import os
import socket
from pathlib import Path
import subprocess
import tempfile
import threading


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--helper", required=True, type=Path)
    p.add_argument("--kind", choices=("swift", "windows"), required=True)
    p.add_argument("--ffmpeg", default="ffmpeg")
    # Optional companion extends the original actual oracle without
    # changing its default registration, fault cases or exact counts.
    p.add_argument("--retry-authority-extra", action="store_true")
    args = p.parse_args()
    helper = args.helper.resolve()
    assert helper.is_file()
    with tempfile.TemporaryDirectory(prefix="ant-multimodal-") as folder:
        root = Path(folder)
        media = root / "PRIVATE_SCOPE_CANARY.mp4"
        encoder = "libopenh264" if os.name == "nt" else "libx264"
        subprocess.run(
            [args.ffmpeg, "-nostdin", "-v", "error", "-y",
             "-f", "lavfi", "-i", "color=red:s=160x90:r=25:d=1",
             "-f", "lavfi", "-i", "color=blue:s=160x90:r=25:d=1",
             "-f", "lavfi", "-i", "color=green:s=160x90:r=25:d=1",
             "-filter_complex", "[0:v][1:v][2:v]concat=n=3:v=1:a=0",
             "-c:v", encoder, "-pix_fmt", "yuv420p", str(media)],
            check=True, timeout=30)
        digest = hashlib.sha256(media.read_bytes()).hexdigest()
        mode = ["good"]
        requests, errors = [], []
        held = threading.Event()
        release = threading.Event()
        expected_windows = [(1000, 1400), (1400, 1800), (2000, 2800)]

        class Server(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def raw_reply(self, raw, status=200, size=None, content_type="application/json"):
                self.send_response(status)
                self.send_header("Content-Type", content_type)
                self.send_header("Content-Length", str(len(raw) if size is None else size))
                self.end_headers()
                self.wfile.write(raw)
                self.wfile.flush()

            def reply(self, content, finish=None):
                choice = {"message": {"content": json.dumps(content, ensure_ascii=False)}}
                if finish is not None:
                    choice["finish_reason"] = finish
                raw = json.dumps({"choices": [choice],
                                  "usage": {"prompt_tokens": 3, "completion_tokens": 5}}).encode()
                self.raw_reply(raw)

            def disconnect(self):
                # Read and retain the actual request before dropping the
                # transport. No complete response is sent.
                self.close_connection = True
                self.connection.shutdown(socket.SHUT_RDWR)
                self.connection.close()

            def do_POST(self):
                raw = self.rfile.read(int(self.headers.get("Content-Length", 0)))
                try:
                    for canary in (str(root), str(media), "PRIVATE_SCOPE_CANARY", digest, "PRIVATE_ASR_CANARY",
                                   "PRIVATE_SAMPLE_FIELD", "PRIVATE_METADATA_FIELD", "PRIVATE_SCOPE_FIELD",
                                   "nativeManagedVisualRequest"):
                        assert canary.encode() not in raw, canary
                    body = json.loads(raw)
                    assert "Authorization" not in self.headers
                    user, = [m for m in body["messages"] if m["role"] == "user"]
                    parts = user["content"]
                    text, = [x["text"] for x in parts if x["type"] == "text"]
                    images = [base64.b64decode(x["image_url"]["url"].split(",", 1)[1])
                              for x in parts if x["type"] == "image_url"]
                    assert len(images) == 3
                    if mode[0] == "legacy":
                        requests.append((mode[0], None))
                        self.reply({"descriptions": ["legacy"] * 3,
                                    "segments": [{"description": "legacy", "ocr": []}] * 3})
                        return
                    context = json.loads(text)
                    assert set(context) == {"frames"}, context
                    frames = context["frames"]
                    assert [x["frameId"] for x in frames] == ["f0", "f1", "f2"], frames
                    for i, (frame, jpeg) in enumerate(zip(frames, images)):
                        assert set(frame) == {"frameId", "startMs", "endMs", "sampleMs"}, frame
                        left, right = expected_windows[i]
                        assert frame["startMs"] == left and frame["endMs"] == right
                        assert left <= frame["sampleMs"] < right
                        rgb = subprocess.run(
                            [args.ffmpeg, "-nostdin", "-v", "error", "-i", "pipe:0", "-vf",
                             "scale=1:1,format=rgb24", "-f", "rawvideo", "-threads", "1", "pipe:1"],
                            input=jpeg, capture_output=True, check=True, timeout=15).stdout
                        assert len(rgb) == 3
                        channel = (2, 2, 1)[i]
                        assert rgb[channel] > max(rgb[j] for j in range(3) if j != channel) + 30, rgb
                    identities = [hashlib.sha256(jpeg).hexdigest() for jpeg in images]
                    assert identities[0] == identities[1] != identities[2], identities
                    # Private held-frame identities never appear in request metadata.
                    assert all(digest.encode() not in raw for digest in identities)
                    requests.append((mode[0], [dict(frame, jpegSha256=identity)
                                               for frame, identity in zip(frames, identities)]))
                    rows = [
                        {"frameId": "f0", "scene": "蓝画面", "events": ["画面呈蓝色"],
                         "visibleText": [{"text": "可见字幕", "role": "caption",
                                          "box": [0, 700, 1000, 100], "uncertain": False}]},
                        {"frameId": "f1", "scene": "", "events": [],
                         "visibleText": [{"text": "未核实文字", "role": "unknown",
                                          "box": None, "uncertain": True}]},
                        {"frameId": "f2", "scene": "", "events": [], "visibleText": []},
                    ]
                    response = {"frames": rows[::-1]}  # accept reorder only by ID
                    fault = mode[0]
                    if fault == "held-disconnect":
                        held.set()
                        assert release.wait(10), "held transport not released"
                        self.disconnect()
                        return
                    if fault == "truncated":
                        raw = b'{"choices":[{"message":{"content":"partial'
                        self.raw_reply(raw, size=len(raw)+100)
                        self.close_connection = True
                        return
                    if fault in ("auth-failure", "service-failure"):
                        self.raw_reply(b'{"error":{"type":"invalid_api_key"}}',
                                       status=401 if fault == "auth-failure" else 503)
                        return
                    if fault == "error-envelope":
                        self.raw_reply(b'{"error":{"type":"rate_limit_exceeded"}}')
                        return
                    if fault == "missing-envelope":
                        self.raw_reply(b'{"other":"not a model response"}')
                        return
                    if fault == "sse-incomplete":
                        content = b'data: {"choices":[{"delta":{"content":"not json"}}]}\n\n'
                        self.raw_reply(content, content_type="text/event-stream")
                        return
                    if fault == "explicit-stop-retry":
                        if sum(m == fault for m, _ in requests) == 1:
                            rows[0]["sourcePath"] = "/forged"
                        self.reply(response, finish="stop")
                        return
                    if fault in ("length", "content-filter", "host-no-retry"):
                        rows[0]["sourcePath"] = "/forged"
                        self.reply(response, finish={"length":"length", "content-filter":"content_filter",
                                                    "host-no-retry":"stop"}[fault])
                        return
                    if fault == "retry" and sum(m == "retry" for m, _ in requests) == 1:
                        rows[0]["sourcePath"] = "/forged"
                    elif fault == "duplicate":
                        rows[1]["frameId"] = "f0"
                    elif fault == "missing":
                        response["frames"] = rows[:1]
                    elif fault == "unknown":
                        rows[0]["frameId"] = "f99"
                    elif fault == "time":
                        rows[0]["sampleMs"] = 0
                    elif fault == "protected":
                        response["apiKey"] = "forged"
                    elif fault == "badbox":
                        rows[0]["visibleText"][0]["box"] = [999, 0, 2, 10]
                    elif fault == "boolbox":
                        rows[0]["visibleText"][0]["box"] = [False, 0, 20, 10]
                    elif fault == "notbool":
                        rows[0]["visibleText"][0]["uncertain"] = 1
                    elif fault == "badrole":
                        rows[0]["visibleText"][0]["role"] = "speech"
                    elif fault == "too-long":
                        rows[0]["scene"] = "x" * 401
                    self.reply(response)
                except Exception as exc:
                    errors.append(repr(exc))
                    self.reply({})

        service = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
        thread = threading.Thread(target=service.serve_forever, daemon=True)
        thread.start()
        endpoint = f"http://127.0.0.1:{service.server_port}/v1"
        sample_rows = [dict(startMs=a, endMs=b, sampleMs=a + 80, secret="PRIVATE_SAMPLE_FIELD")
                       for a, b in expected_windows]
        scoped_ranges = [dict(startMs=a, endMs=b, path="PRIVATE_SCOPE_FIELD") for a, b in expected_windows]
        request = {"op": "analyze", "path": str(media), "assetKind": "video",
                   "sourceRanges": scoped_ranges, "sourceStudy": True, "durationMs": 3000,
                   "sourceKey": digest, "cacheDir": str(root / "cache"), "multimodalEvidenceVersion": 1,
                   "metadata": "PRIVATE_METADATA_FIELD",
                   "audio": {"status": "fixture", "speech": [{"startMs": 1100, "endMs": 1700,
                                                              "text": "PRIVATE_ASR_CANARY"}]},
                   "sampling": {"samples": sample_rows, "maxEdge": 160, "quality": 66,
                                "workers": 1, "decoderThreads": 1},
                   "connection": {"kind": "api", "endpoint": endpoint, "model": "fixture-multimodal",
                                  "vision": True, "visionModel": "fixture-multimodal"}}
        env = dict(os.environ, HOME=folder, TMPDIR=folder, TMP=folder, TEMP=folder,
                   HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                   ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                   http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                   all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")

        def call(req):
            proc = subprocess.run([str(helper)], input=json.dumps(req).encode(),
                                  capture_output=True, env=env, timeout=90, check=True)
            return json.loads(proc.stdout)

        def valid(result):
            assert "error" not in result, result
            analysis = result["analysis"]
            assert analysis["visualEvidenceVersion"] == 1
            assert "nativeVisualEvidenceVersion" not in analysis and "visualTextEvidenceVersion" not in analysis
            assert analysis["audio"] == request["audio"], analysis
            segments = analysis["segments"]
            assert len(segments) == 3
            latest = requests[-1][1]
            for i, segment in enumerate(segments):
                assert set(segment) == {"startMs", "endMs", "sampleMs", "description", "visualObservation",
                                        "visualProvider", "visualSampleIdentity"}, segment
                assert all(segment[k] == latest[i][k] for k in ("startMs", "endMs", "sampleMs"))
                row = segment["visualObservation"]
                assert row["frameId"] == f"f{i}" and segment["description"] == row["scene"]
                assert segment["visualProvider"] == "fixture-multimodal"
                identity = segment["visualSampleIdentity"]
                assert set(identity) == {"jpegSha256", "timestamp"}
                assert identity["jpegSha256"] == latest[i]["jpegSha256"]
                timestamp = identity["timestamp"]
                if timestamp["status"] == "exact":
                    assert set(timestamp) <= {"status", "pts", "timeBaseNumerator", "timeBaseDenominator", "epoch"}
                    assert all(type(timestamp[key]) is int for key in ("pts", "timeBaseNumerator", "timeBaseDenominator"))
                    assert timestamp["pts"] >= 0 and timestamp["timeBaseNumerator"] > 0 and timestamp["timeBaseDenominator"] > 0
                    assert timestamp["pts"] * timestamp["timeBaseNumerator"] * 1000 // timestamp["timeBaseDenominator"] == segment["sampleMs"]
                else:
                    assert timestamp == {"status": "unavailable"}
            # This constant-frame-rate fixture has native PTS on both
            # decoders; if an actual decoder cannot supply it, report that
            # as a qualification gap rather than silently accepting all
            # unknown timestamps.
            assert any(x["visualSampleIdentity"]["timestamp"]["status"] == "exact" for x in segments)
            assert segments[0]["sampleMs"] != segments[1]["sampleMs"]
            assert segments[0]["visualSampleIdentity"]["jpegSha256"] == segments[1]["visualSampleIdentity"]["jpegSha256"]
            assert segments[2]["description"] == "" and segments[2]["visualObservation"] == {
                "frameId": "f2", "scene": "", "events": [], "visibleText": []}
            assert segments[0]["visualObservation"]["visibleText"][0]["role"] == "caption"
            assert segments[1]["visualObservation"]["visibleText"][0]["uncertain"] is True

        try:
            valid(call(request))
            assert len(requests) == 1 and not errors, errors
            mode[0] = "retry"
            valid(call(request))
            assert len(requests) == 3 and not errors
            for fault in ("duplicate", "missing", "unknown", "time", "protected", "badbox", "boolbox",
                          "notbool", "badrole", "too-long"):
                mode[0] = fault
                before = len(requests)
                result = call(request)
                assert result.get("error") and "analysis" not in result, (fault, result)
                assert len(requests) == before + 2, (fault, requests)
            before = len(requests)
            bad = copy.deepcopy(request)
            bad["sampling"]["samples"][0]["startMs"] = 900
            assert call(bad).get("error") and len(requests) == before
            bad = dict(request, multimodalEvidenceVersion=2)
            assert call(bad).get("error") and len(requests) == before
            bad = dict(request, connection={"kind": "local"})
            assert call(bad).get("error") and len(requests) == before
            mode[0] = "legacy"
            old = copy.deepcopy(request)
            old.pop("multimodalEvidenceVersion")
            old.pop("audio")
            old["sourceStudy"] = False
            old["sampling"]["samples"] = [{k: row[k] for k in ("startMs", "endMs", "sampleMs")}
                                            for row in sample_rows]
            previous = call(old)
            assert "error" not in previous, previous
            assert "visualEvidenceVersion" not in previous["analysis"]
            assert all("visualObservation" not in row and "visualSampleIdentity" not in row for row in previous["analysis"]["segments"])
            assert not errors and hashlib.sha256(media.read_bytes()).hexdigest() == digest, errors
            print(f"MULTIMODAL_HELPER_ACTUAL {args.kind} posts={len(requests)} strict_faults=10 held_frame=1 all_unknown=1 legacy=1")
            if args.retry_authority_extra:
                initial = len(requests)
                mode[0] = "explicit-stop-retry"
                before = len(requests)
                valid(call(request))
                assert len(requests) == before + 2, requests
                assert requests[-1][1] == requests[-2][1], "format retry changed actual frame evidence"

                # An owner-managed worker cannot authorize its own retry,
                # even after a structurally invalid but complete reply.
                managed = dict(request, nativeManagedVisualRequest=True)
                mode[0] = "host-no-retry"
                before = len(requests)
                result = call(managed)
                assert result.get("error") and "analysis" not in result, result
                assert len(requests) == before + 1, requests
                mode[0] = "good"
                before = len(requests)
                valid(call(managed))
                assert len(requests) == before + 1, requests

                for fault in ("truncated", "auth-failure", "service-failure", "error-envelope",
                              "missing-envelope", "sse-incomplete", "length", "content-filter"):
                    # Both legacy standalone and native-managed modes must
                    # not retransmit a failed or unproved response.
                    for req in (request, managed):
                        mode[0] = fault
                        before = len(requests)
                        result = call(req)
                        assert result.get("error") and "analysis" not in result, (fault, result)
                        assert len(requests) == before + 1, (fault, requests)

                # Transport disconnect after an actually captured and
                # deliberately held visual request. No host simulation:
                # the separate unchanged native manager GUI gate is
                # required to prove native Stop cancels an owned process.
                for req in (request, managed):
                    mode[0] = "held-disconnect"
                    before = len(requests)
                    held.clear()
                    release.clear()
                    proc = subprocess.Popen([str(helper)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            stderr=subprocess.PIPE, env=env)
                    try:
                        proc.stdin.write(json.dumps(req).encode())
                        proc.stdin.flush()
                        proc.stdin.close()
                        proc.stdin = None
                        assert held.wait(30), "no actual held request"
                        assert len(requests) == before + 1
                        release.set()
                        stdout, stderr = proc.communicate(timeout=60)
                        assert proc.returncode == 0, stderr
                        result = json.loads(stdout)
                        assert result.get("error") and "analysis" not in result, result
                        assert len(requests) == before + 1, requests
                    finally:
                        release.set()
                        if proc.poll() is None:
                            proc.kill()
                            proc.communicate(timeout=10)
                assert not errors and hashlib.sha256(media.read_bytes()).hexdigest() == digest, errors
                print(f"VISUAL_RETRY_AUTHORITY_EXTRA {args.kind} posts={len(requests)-initial} "
                      "complete_correction=1 host_correction_denied=1 held_disconnect=2 faults=16")
        finally:
            service.shutdown()
            service.server_close()
            thread.join(timeout=3)


if __name__ == "__main__":
    main()
