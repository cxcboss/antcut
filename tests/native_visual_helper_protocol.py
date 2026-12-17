"""Actual local helper decode -> loopback model -> native color provenance.

The Windows C++ source can also be compiled/run on macOS for protocol parity;
that execution is not a Windows platform validation.
"""
import argparse
import base64
import hashlib
import http.server
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--helper", required=True)
    p.add_argument("--kind", choices=("swift", "windows"), required=True)
    p.add_argument("--ffmpeg", default="ffmpeg")
    p.add_argument("--windows-bundled-provenance", action="store_true",
                   help="new isolated true-Windows bundled-vs-provider provenance gate")
    args = p.parse_args()
    helper = Path(args.helper).resolve()
    assert helper.is_file(), helper
    with tempfile.TemporaryDirectory(prefix="ant-native-visual-") as folder:
        root = Path(folder)
        path = root / "PRIVACY_NATIVE_SOURCE.mp4"
        encoder = "libopenh264" if os.name == "nt" else "libx264"
        subprocess.run([args.ffmpeg, "-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i",
                        "color=blue:s=160x90:r=25:d=3", "-f", "lavfi", "-i",
                        "sine=frequency=437:sample_rate=48000:duration=3", "-t", "3",
                        "-c:v", encoder, "-pix_fmt", "yuv420p", "-c:a", "aac", str(path)],
                       check=True, timeout=30)
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        seen = []
        images_seen = []
        errors = []
        film_batches = []
        test_film = False
        fault = None

        class Loopback(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def reply(self, obj):
                data = json.dumps(obj, ensure_ascii=False).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

            def do_GET(self):
                self.reply({"data": [{"id": "fixture-visual"}]})

            def do_POST(self):
                raw = self.rfile.read(int(self.headers.get("Content-Length", 0)))
                seen.append(raw)
                try:
                    assert str(path).encode() not in raw
                    assert str(root).encode() not in raw
                    assert b"PRIVACY_NATIVE_SOURCE" not in raw
                    assert b"nativeVisualRanges" not in raw
                    body = json.loads(raw)
                    images = []
                    for message in body.get("messages", []):
                        content = message.get("content")
                        if isinstance(content, list):
                            for item in content:
                                if item.get("type") == "image_url":
                                    uri = item["image_url"]["url"]
                                    images.append(base64.b64decode(uri.split(",", 1)[1]))
                    if fault in ("timing", "unauthorized", "duplicate"):
                        assert not images and json.loads(body["messages"][-1]["content"]) == timeline
                        actions = {"timing": ["syncCaptions"], "unauthorized": ["trimTail"],
                                   "duplicate": ["syncCaptions", "syncCaptions"]}[fault]
                        reply = json.dumps({"repairs": actions, "summary": "配对时间错位"})
                        self.reply({"choices": [{"message": {"content": reply}, "finish_reason": "stop"}]})
                        return
                    if fault in ("probe-invalid", "probe-ok"):
                        assert not images
                        reply = "OK" if fault == "probe-invalid" else '{"ok":true}'
                        self.reply({"choices": [{"message": {"content": reply}}]})
                        return
                    assert images, "no genuine sampled frame sent"
                    for jpeg in images:
                        rgb = subprocess.run([args.ffmpeg, "-nostdin", "-v", "error", "-i", "pipe:0",
                                              "-vf", "scale=1:1,format=rgb24", "-f", "rawvideo",
                                              "-threads", "1", "pipe:1"],
                                             input=jpeg, capture_output=True, check=True, timeout=15).stdout
                        assert len(rgb) == 3 and rgb[2] > rgb[0] + 30 and rgb[2] > rgb[1] + 30, rgb
                        images_seen.append(rgb.hex())
                    # Model intentionally lies about color / OCR. The helper
                    # must keep actual locally measured native facts separate.
                    response = {"descriptions": ["暖红色" for _ in images],
                                "segments": [{"description": "暖红色", "tone": "暖红色",
                                              "ocr": ["FORGED_REMOTE_OCR"]} for _ in images]}
                    if fault == "mac-format":
                        response.pop("segments")
                    if test_film:
                        assert b"filmObservationJob" not in raw
                        assert f"恰好 {len(images)} 条" in body["messages"][0]["content"]
                        film_batches.append(len(images))
                        if fault in ("descriptions", "single", "empty", "partial"):
                            if fault == "descriptions":
                                response = {"descriptions": response["descriptions"]}
                            elif fault == "single":
                                response = {"description": "单张画面"}
                            elif fault == "empty":
                                response = {"descriptions": ["  " for _ in images]}
                            else:
                                response["segments"].pop()  # a complete alternate list cannot hide missing rows
                            self.reply({"choices": [{"message": {"content": json.dumps(response)}}]})
                            return
                        if fault == "truncated":
                            self.reply({"choices": [{"message": {"content": "{"}, "finish_reason": "length"}]})
                            return
                        if fault == "mixed":
                            pair.wait(timeout=10)
                            if json.loads(body["messages"][1]["content"][0]["text"])["frames"][0]["startMs"]:
                                self.send_error(503)
                            else:
                                self.reply({"choices": [{"message": {"content": "invalid JSON"}, "finish_reason": "stop"}]})
                            return
                        if args.kind == "windows" and len(film_batches) == 3:
                            self.reply({"choices": [{"message": {"content": "invalid JSON"}, "finish_reason": "stop"}]})
                            return
                        if len(film_batches) in (2, 3):
                            response["segments"].pop()
                            response["descriptions"].pop()  # wrong length, must not save a partial batch
                    self.reply({"choices": [{"message": {"content": json.dumps(response, ensure_ascii=False)}}],
                                "usage": {"prompt_tokens": 1, "completion_tokens": 1}})
                except Exception as exc:
                    errors.append(str(exc))
                    self.reply({"choices": [{"message": {"content": "{}"}}]})

        service = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Loopback)
        thread = threading.Thread(target=service.serve_forever, daemon=True)
        thread.start()
        endpoint = f"http://127.0.0.1:{service.server_port}/v1"
        ranges = [{"startMs": 0, "endMs": 3000}]
        samples = [{"startMs": i, "endMs": i + 1000, "sampleMs": i} for i in range(0, 3000, 1000)]
        cache = root / "cache"
        request = {"op": "analyze", "path": str(path), "assetKind": "video",
                   "sourceRanges": ranges, "sourceStudy": False, "durationMs": 3000,
                   "sourceKey": digest, "cacheDir": str(cache),
                   "sampling": {"samples": samples, "maxEdge": 160, "quality": 66,
                                "workers": 1, "decoderThreads": 1},
                   "connection": {"kind": "api", "endpoint": endpoint, "model": "fixture-visual",
                                  "vision": True, "visionModel": "fixture-visual"}}
        env = dict(os.environ, HOME=folder, TMPDIR=folder, TMP=folder, TEMP=folder,
                   HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                   ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                   http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                   all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")
        def observe(req):
            process = subprocess.run([str(helper)], input=json.dumps(req).encode(),
                                     capture_output=True, env=env, timeout=90, check=True)
            result = json.loads(process.stdout)
            assert "analysis" in result, (result, process.stderr[:250])
            return result
        def assert_native(result):
            analysis = result["analysis"]
            assert analysis["nativeVisualEvidenceVersion"] == 1
            assert analysis["nativeVisualRanges"] == ranges
            assert not isinstance(analysis.get("audio"), dict)
            assert len(analysis["segments"]) == 3
            for f in analysis["segments"]:
                assert f["tone"] == "蓝色", f
                assert f["description"] == "暖红色", f
                assert "FORGED_REMOTE_OCR" not in f.get("ocr", []), f
                assert 0 <= f["startMs"] <= f["sampleMs"] < f["endMs"] <= 3000, f
        try:
            if args.windows_bundled_provenance:
                # This is a separate actual-Windows gate, not a cross-source
                # helper run on macOS. The source is deliberately blank blue.
                assert os.name == "nt" and args.kind == "windows"
                assert helper.with_name("LocalVision").joinpath("observe.cjs").is_file(), \
                    "bundled runtime missing; strict local proof cannot be claimed"
                bounded = [{"startMs": 1000, "endMs": 2000}]
                # At 25 fps the first frame at or after 1500 ms is at 1520 ms.
                sample = [{"startMs": 1000, "endMs": 2000, "sampleMs": 1500}]
                local_request = dict(request, connection={"id": "local", "kind": "local",
                                                          "name": "本机识别", "vision": False},
                                     sourceRanges=bounded, sourceStudy=True,
                                     visualTextStudy=True, nativeVisualEvidenceVersion=1,
                                     sampling=dict(request["sampling"], samples=sample))
                local = observe(local_request)
                local_frames = local["analysis"]["segments"]
                assert local["analysis"]["source"] == "FFmpeg + SqueezeNet + Tesseract"
                assert local["usage"]["provider"] == "local"
                assert local["usage"]["model"] == "SqueezeNet + Tesseract"
                assert local["usage"]["remoteRequests"] == 0
                assert local["analysis"]["nativeVisualEvidenceVersion"] == 1
                assert local["analysis"]["nativeVisualRanges"] == bounded
                assert local["analysis"]["visualTextEvidenceVersion"] == 1
                assert len(local_frames) == 1
                frame = local_frames[0]
                assert frame["startMs"] == 1000 and frame["endMs"] == 2000, frame
                assert frame["sampleMs"] == 1520, frame
                assert "visualProvider" not in frame, frame
                assert frame["tone"] == "蓝色", frame
                # Blank solid color is not literal text. A low candidate (if
                # the recognizer produces one) is never verified OCR.
                assert frame.get("ocr", []) == [], frame
                for candidate in frame.get("ocrCandidates", []):
                    assert candidate["lowConfidence"] is True
                    assert 0.2 <= candidate["confidence"] < 0.5
                assert local["analysis"].get("audio", {}).get("speech", []) == []
                assert not seen and not images_seen and not errors, errors

                # A selected API model can have exactly the same spelling as
                # the bundled classifier. Its description must stay marked
                # as provider-enriched despite the identical name/source.
                remote_connection = dict(request["connection"], model="SqueezeNet + Tesseract",
                                         visionModel="SqueezeNet + Tesseract")
                remote = observe(dict(local_request, connection=remote_connection))
                assert remote["analysis"]["source"] == local["analysis"]["source"]
                assert remote["usage"]["remoteRequests"] > 0
                assert remote["analysis"]["nativeVisualRanges"] == bounded
                remote_frame = remote["analysis"]["segments"][0]
                assert remote_frame["visualProvider"] == "SqueezeNet + Tesseract", remote_frame
                assert remote_frame["description"] == "暖红色", remote_frame
                assert remote_frame["tone"] == "蓝色", remote_frame
                assert "FORGED_REMOTE_OCR" not in remote_frame.get("ocr", []), remote_frame
                assert seen and len(images_seen) == 1 and not errors, errors
                assert hashlib.sha256(path.read_bytes()).hexdigest() == digest
                print("WINDOWS_BUNDLED_VISUAL_PROVENANCE_ACTUAL local_marker_absent=1 "
                      "remote_same_name_marker_retained=1 local_posts=0 actual_blue=1 "
                      "forged_remote_ocr_rejected=1")
                return
            timeline = {"rows": [{"track": "video", "startMs": 0, "durationMs": 3000},
                                 {"track": "subtitle", "pair": 1, "startMs": 200, "durationMs": 1000},
                                 {"track": "voice", "pair": 1, "startMs": 400, "durationMs": 1000}],
                        "allowed": ["syncCaptions"], "gaps": [], "pictureEndMs": 3000}
            audit = dict(op="reviewEditor", scope="timingAudit", timeline=timeline,
                         frameSheet="ZmFrZQ==", connection=request["connection"])
            for fault in ("timing", "unauthorized", "duplicate"):
                before = len(seen)
                proc = subprocess.run([str(helper)], input=json.dumps(audit).encode(),
                                      capture_output=True, env=env, timeout=30, check=True)
                reply = json.loads(proc.stdout)
                assert len(seen) == before + 1 and not errors, (reply, errors)
                if fault == "timing":
                    assert reply["repairs"] == ["syncCaptions"], reply
                else:
                    assert "error" in reply and "repairs" not in reply, reply
            fault = None
            old = observe(request)["analysis"]
            assert "nativeVisualEvidenceVersion" not in old
            assert len(images_seen) == 3 and not errors, errors
            new = observe(dict(request, nativeVisualEvidenceVersion=1))
            assert_native(new)
            assert len(images_seen) == 6 and not errors, errors
            before = len(images_seen)
            assert_native(observe(dict(request, nativeVisualEvidenceVersion=1)))
            # The Swift helper's own independently versioned cache must hit;
            # the Windows helper relies on host's SourceAnalysis cache.
            if args.kind == "swift":
                assert len(images_seen) == before, "warm measured helper cache missed"
            else:
                assert len(images_seen) == before + 3
            if args.kind == "windows":
                fault = "mac-format"
                assert_native(observe(dict(request, nativeManagedVisualRequest=True, nativeVisualEvidenceVersion=1)))
                assert len(images_seen) == before + 6 and not errors, errors
                fault = None
            test_film = True
            nine = [{"startMs": i, "sampleMs": i, "endMs": i+300} for i in range(0,2700,300)]
            film = dict(request, nativeManagedVisualRequest=True, sourceStudy=True,
                        sampling=dict(request["sampling"], samples=nine),
                        filmObservationJob="1ed9f228-0e32-4c72-aca1-e697e0cef345")
            for attempt, counts in enumerate(([4,4],[4,4,2])):
                proc = subprocess.run([str(helper)], input=json.dumps(dict(film, filmObservationAttempt=attempt)).encode(),
                                      capture_output=True, env=env, timeout=90)
                failure = json.loads(proc.stdout)
                assert "analysis" not in failure and "抽帧顺序" in str(failure), (failure,errors)
                if args.kind == "windows":
                    assert failure["filmReplyIssue"] == ("not_json" if attempt else "count_mismatch"), failure
                    assert (failure["expectedFrames"], failure["receivedFrames"]) == ((2, 0) if attempt else (4, 3))
                assert film_batches == counts and not errors, (film_batches, errors)
            recovered = observe(dict(film, filmObservationAttempt=2))
            assert film_batches == [4,4,2,1,1,1,1,1] and not errors, (film_batches,errors)
            assert len(recovered["analysis"]["segments"]) == 9
            assert recovered["usage"]["remoteRequests"] == 5
            assert recovered["usage"]["cachedFrames"] == 4
            if args.kind == "windows":
                assert not list(cache.glob("film-*.json"))
                for fault, workers, expected in (("truncated", 1, "未自动重发"), ("mixed", 2, "503")):
                    pair = threading.Barrier(2)
                    film_batches.clear()
                    req = dict(film, sampling=dict(film["sampling"], workers=workers))
                    proc = subprocess.run([str(helper)], input=json.dumps(req).encode(), capture_output=True,
                                          env=env, timeout=90, check=True)
                    failure = json.loads(proc.stdout)
                    assert expected in failure["error"] and "analysis" not in failure, (failure,errors)
                    assert film_batches == [4]*workers and not errors, (film_batches,errors)
                    assert not list(cache.glob("film-*.json"))
                for fault in ("descriptions", "single"):
                    req = dict(film, filmObservationAttempt=2 if fault == "single" else 0,
                               sampling=dict(film["sampling"], samples=nine[:2]))
                    rows = observe(req)["analysis"]["segments"]
                    assert [f["startMs"] for f in rows] == [0, 300]
                    assert [f["description"] for f in rows] == ["单张画面" if fault == "single" else "暖红色"] * 2
                for fault, reason in (("empty", "empty_description"), ("partial", "count_mismatch")):
                    proc = subprocess.run([str(helper)], input=json.dumps(film).encode(), capture_output=True,
                                          env=env, timeout=90, check=True)
                    failure = json.loads(proc.stdout)
                    assert "analysis" not in failure and failure["filmReplyIssue"] == reason, failure
                for fault in ("probe-invalid", "probe-ok"):
                    req = dict(op="test", connection=request["connection"])
                    proc = subprocess.run([str(helper)], input=json.dumps(req).encode(), capture_output=True,
                                          env=env, timeout=30, check=True)
                    probe = json.loads(proc.stdout)
                    if fault == "probe-invalid":
                        assert "连接测试" in probe["error"] and "JSON" in probe["error"], probe
                    else:
                        assert "reply" in probe and not errors, (probe, errors)
            assert hashlib.sha256(path.read_bytes()).hexdigest() == digest
            print(f"NATIVE_VISUAL_HELPER_ACTUAL {args.kind} posts={len(seen)} images={len(images_seen)} old_unmeasured=1 native_blue=1 forged_ocr_rejected=1")
        finally:
            service.shutdown()
            service.server_close()
            thread.join(timeout=3)


if __name__ == "__main__":
    main()
