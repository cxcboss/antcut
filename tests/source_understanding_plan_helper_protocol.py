"""Independent source-understanding planner helper protocol, actual loopback only.

The synthetic B2-shaped evidence is not decoded media or a native write grant.
Run once against each real helper binary. A Windows-source binary built on Mac
is protocol parity only, not actual Windows qualification. No external API key.
"""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def compact(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(",", ":"))


def seal(payload=None, raw=None):
    text = compact(payload) if raw is None else raw
    return {"version": 1, "payloadJson": text, "sha256": hashlib.sha256(text.encode()).hexdigest()}


def window(a, b):
    return {"startMs": a, "endMs": b}


def frame(i, at, scene, visible=()):
    return {"id": i, "sampleMs": at, "scene": scene, "events": ["观察到移动"], "visibleText": list(visible),
            "origin": "provider_frame_observation", "coverage": "sample_point_only",
            "timestamp": {"status": "exact", "pts": at, "timeBaseNumerator": 1, "timeBaseDenominator": 1000}}


def cue(i, a, b, text):
    return {"id": i, **window(a, b), "text": text, "origin": "local_asr", "uncertain": True,
            "status": "estimate_not_verified"}


def observations(ranges, frames=(), speech=(), metrics=(), speakers=(), links=()):
    frames, speech, metrics, speakers, links = map(list, (frames, speech, metrics, speakers, links))
    return {"version": 1, "status": "observations_only" if frames or speech or metrics or speakers else "unknown",
            "requestedRanges": ranges, "scopeRestricted": False, "frames": frames, "speech": speech,
            "metrics": metrics, "speakers": speakers, "links": links, "unsampledTime": "unknown",
            "recommendationsOnly": True, "visualCoverage": "sample_points_only" if frames else "no_samples_or_unavailable",
            "speechCoverage": "observed_cue_intervals_only" if speech else "no_cues_or_unavailable",
            "metricCoverage": "observed_complete_intervals_only" if metrics else "no_metrics_or_unavailable",
            "speakerCoverage": "estimated_complete_intervals_only" if speakers else "no_speaker_rows_or_unavailable"}


def source(alias, ranges, obs):
    return {"source": alias, "sourceRanges": ranges, "declaredMedia": {
        "durationMs": 6000, "geometryStatus": "current_document_metadata", "kind": "video",
        "width": 640, "height": 360, "fps": 25, "hasAudio": True}, "evidenceStatus": obs["status"],
        "observations": obs}


def evidence():
    r0, r1 = [window(0, 4000)], [window(1000, 3500)]
    text = {"id": 0, "text": "海边", "role": "caption", "box": [100, 100, 300, 200], "uncertain": False}
    link = {"id": 0, "speech": 0, "matchingSamples": [], "reviewSamples": [
        {"frame": 0, "text": 0, "relation": "uncertain_match"}],
        "relation": "review_only", "coverage": "sample_points_only", "action": "review_no_automatic_edit"}
    o0 = observations(r0, [frame(0, 1000, "合成海岸", [text]), frame(1, 2000, "合成远景")],
                      [cue(0, 800, 1500, "海边"), cue(1, 1800, 2600, "语音区间待核")],
                      [{"id": 0, **window(500, 1500), "rmsDbfs": -18.5, "peakDbfs": -4,
                        "origin": "decoded_audio_metric"}],
                      [{"id": 0, **window(500, 1500), "speaker": 0, "origin": "estimated_diarization"}], [link])
    o1 = observations(r1, [frame(0, 2000, "合成林间小径")], [cue(0, 1200, 1800, "第二段语音估计")])
    return {"version": 1, "status": "scoped_projection", "revision": 3, "scopeSemantics": "authorized_members_only",
            "geometrySemantics": "half_open_nominal_document_metadata_not_rendered",
            "sourceAccess": "explicit_source_evidence",
            "sourceEvidenceSemantics": "samples_and_complete_cues_only_unobserved_time_unknown",
            "writeAuthority": False, "clips": [], "sources": [source("s0", r0, o0), source("s1", r1, o1)]}


def use(kind, ordinal):
    return {"kind": kind, "ordinal": ordinal}


def segment(alias, start, duration, refs):
    return {"sourceAlias": alias, "inMs": start, "durationMs": duration, "evidenceUses": refs}


def good_candidate():
    return {"version": 1, "disposition": "assemble", "segments": [
        segment("s0", 0, 2000, [use("frame", 0), use("speech", 0)]),
        segment("s1", 1000, 2000, [use("frame", 0)])]}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--helper", type=Path, required=True)
    parser.add_argument("--kind", choices=("swift", "windows"), required=True)
    args = parser.parse_args()
    helper = args.helper.resolve()
    assert helper.is_file()
    requests, errors, replies = [], [], []
    expected = {"context": None, "route": "plan", "auth": None, "hash": None}
    case_count = 0
    owner = "请做一部安静的旅行短片，暂不添加音效"
    initial = {"prompt": owner, "projection": evidence()}
    candidate = good_candidate()
    clarification = {"version": 1, "disposition": "clarify", "segments": []}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            raw = self.rfile.read(int(self.headers["Content-Length"]))
            try:
                body = json.loads(raw)
                assert self.path == "/v1/chat/completions"
                assert body["model"] == "synthetic-editor-model"
                assert "tools" not in body and "functions" not in body and body["stream"] is False
                messages = body["messages"]
                assert len(messages) == 2 and {x["role"] for x in messages} == {"system", "user"}
                system = next(x["content"] for x in messages if x["role"] == "system")
                user = next(x["content"] for x in messages if x["role"] == "user")
                assert isinstance(user, str), "planner must not send images/audio/old generic context"
                context = json.loads(user)
                requests.append({"system": system, "context": context, "raw": raw.decode()})
                assert context == expected["context"], context
                assert self.headers.get("Authorization") == expected["auth"]
                if expected["route"] == "plan":
                    assert "独立的素材理解剪辑方案模型" in system
                    assert set(context) == {"prompt", "projection"}
                    assert "commands" not in context and "project" not in context
                    forbidden = ("PRIVATE_", "sourceUnderstandingEnvelope", "plannerRoute", "payloadJson",
                                 "jpegSha256", "contentSignature", "assetId", "projectId", "rawRef",
                                 "profileFingerprint", "fixture-authorization-secret")
                    assert all(marker.encode() not in raw for marker in forbidden), raw
                    assert expected["hash"].encode() not in raw, "host transport hash must not be sent"
                else:
                    assert "只读咨询" in system and "素材理解剪辑方案模型" not in system
                    assert b"PRIVATE_" not in raw
                assert replies, "unexpected extra POST"
                answer = replies.pop(0)
            except Exception as e:
                errors.append(repr(e))
                answer = {}
            content = answer if isinstance(answer, str) else compact(answer)
            data = json.dumps({"model": "untrusted-provider-model-label",
                               "choices": [{"message": {"content": content}}],
                               "usage": {"prompt_tokens": 4, "completion_tokens": 2}}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        endpoint = f"http://127.0.0.1:{server.server_port}/v1"
        conn = {"kind": "api", "endpoint": endpoint, "model": "synthetic-editor-model"}
        request = {"op": "sourceUnderstandingPlan", "prompt": owner,
                   "sourceUnderstandingEnvelope": seal(initial),
                   "plannerRoute": {"version": 1, **conn}, "connection": conn.copy(),
                   "progressToken": "fixture_progress"}
        with tempfile.TemporaryDirectory(prefix="antcut-source-plan-wire-") as tmp:
            env = dict(os.environ, HOME=tmp, TMPDIR=tmp, TMP=tmp, TEMP=tmp,
                       HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                       ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                       http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                       all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")

            def invoke(req):
                proc = subprocess.run([str(helper)], input=compact(req).encode(), capture_output=True,
                                      env=env, timeout=40, check=True)
                return json.loads(proc.stdout)

            def run(req, answers, expected_candidate, context=initial, auth=None):
                nonlocal case_count
                before = len(requests)
                replies[:] = answers
                expected.update(context=context, route="plan", auth=auth, hash=req["sourceUnderstandingEnvelope"]["sha256"])
                result = invoke(req)
                assert not errors and len(requests) == before + len(answers) and not replies, (result, errors, requests[before:])
                if expected_candidate is None:
                    assert result.get("error") and "candidate" not in result, result
                else:
                    assert result.get("candidate") == expected_candidate and not result.get("error"), result
                    assert result["usage"]["remoteRequests"] == len(answers), result
                    assert result["usage"]["model"] == conn["model"], result
                assert not any(key in result for key in ("commands", "success", "approved", "export", "reply", "completionCheck"))
                if len(answers) == 2:
                    assert requests[before]["context"] == requests[before+1]["context"] == context
                    assert "上一份结构不符合契约" in requests[before+1]["system"]
                    assert "PRIVATE_INVALID_REPLY" not in requests[before+1]["raw"]
                case_count += 1

            decorated = copy.deepcopy(candidate)
            decorated["reply"] = "模型声称已经完成了剪辑"
            decorated["segments"][0]["reason"] = "未核实的创作推断，不是事实"
            run(request, [decorated], candidate)
            run(request, [{"PRIVATE_INVALID_REPLY": "PRIVATE_INVALID_REPLY"}, candidate], candidate)
            authorized = copy.deepcopy(request)
            authorized["connection"]["apiKey"] = "fixture-authorization-secret"
            run(authorized, [candidate], candidate, auth="Bearer fixture-authorization-secret")
            run(request, [clarification], clarification)
            disjoint = {"version": 1, "disposition": "assemble", "segments": [
                segment("s0", 0, 2000, [use("frame", 0)]), segment("s0", 2000, 1000, [use("frame", 1)])]}
            run(request, [disjoint], disjoint)

            def changed_piece(**kwargs):
                out = copy.deepcopy(candidate)
                out["segments"][0].update(kwargs)
                return out

            faults = [
                dict(candidate, version=2),
                dict(candidate, disposition="completed"),
                dict(candidate, success=True),
                dict(candidate, commands=[{"type": "export"}]),
                dict(candidate, disposition="clarify"),
                dict(candidate, candidate=candidate),
                changed_piece(sourceAlias="s2"),
                changed_piece(sourceAlias="PRIVATE_NATIVE_ASSET"),
                changed_piece(assetId="PRIVATE_NATIVE_ASSET"),
                changed_piece(inMs=-1),
                changed_piece(durationMs=249),
                changed_piece(durationMs=2000.25),
                changed_piece(durationMs=4200),
                changed_piece(evidenceUses=[use("frame", 1)]),  # half-open boundary
                changed_piece(evidenceUses=[use("frame", 99)]),
                changed_piece(evidenceUses=[use("speech", 1)]),  # partial cue
                changed_piece(evidenceUses=[use("frame", True)]),
                changed_piece(evidenceUses=[use("metric", 0)]),
                changed_piece(evidenceUses=[use("frame", 0), use("frame", 0)]),
                changed_piece(evidenceUses=[]),
                changed_piece(reason="/tmp/PRIVATE_MODEL_LEAK.mov"),
                dict(candidate, reply="PRIVATE_INVALID_REPLY " + "a"*64),
                {"version": 1, "disposition": "assemble", "segments": [
                    segment("s0", 0, 2000, [use("frame", 0)]), segment("s0", 1000, 2000, [use("frame", 1)])]},
                {"version": 1, "disposition": "assemble", "segments": [candidate["segments"][0]] * 9},
                '{"version":2,"version":1,"disposition":"clarify","segments":[]}',
                "not-json PRIVATE_INVALID_REPLY",
                "x" * (64 * 1024 + 1),
            ]
            for fault in faults:
                run(request, [fault, fault], None)

            unavailable = copy.deepcopy(initial)
            unavailable["projection"]["sources"][1]["evidenceStatus"] = "unavailable"
            unavailable["projection"]["sources"][1].pop("observations")
            missing = dict(request, sourceUnderstandingEnvelope=seal(unavailable))
            run(missing, [candidate, clarification], clarification, unavailable)
            unknown = copy.deepcopy(initial)
            source1 = unknown["projection"]["sources"][1]
            source1["evidenceStatus"] = "unknown"
            source1["observations"] = observations(source1["sourceRanges"])
            run(dict(request, sourceUnderstandingEnvelope=seal(unknown)), [clarification], clarification, unknown)

            def bad_payload(change):
                value = copy.deepcopy(initial)
                change(value)
                return dict(request, sourceUnderstandingEnvelope=seal(value))

            def p(value):
                return value["projection"]

            def s(value):
                return p(value)["sources"][0]

            def o(value):
                return s(value)["observations"]

            invalid_inputs = [
                dict(request, sourceUnderstandingEnvelope=dict(request["sourceUnderstandingEnvelope"], sha256="0"*64)),
                dict(request, prompt="另一个请求"),
                dict(request, history=["PRIVATE_PRIOR_OWNER"]),
                dict(request, plannerRoute=dict(request["plannerRoute"], model="other-model")),
                dict(request, connection=dict(conn, kind="local")),
                dict(request, connection=dict(conn, authMode="official")),
                dict(request, connection=dict(conn, arbitraryHeader="PRIVATE_UNKNOWN_HEADER")),
                dict(request, connection=dict(conn, endpoint=endpoint+"?token=bad"),
                     plannerRoute=dict(request["plannerRoute"], endpoint=endpoint+"?token=bad")),
                dict(request, progressToken="/tmp/PRIVATE_PROGRESS"),
                bad_payload(lambda x: x.update(project={"path": "/tmp/PRIVATE_PROJECT.mov"})),
                bad_payload(lambda x: p(x).update(history=[{"text": "PRIVATE_HISTORY"}])),
                bad_payload(lambda x: p(x).update(sourceAccess="metadata_only")),
                bad_payload(lambda x: p(x).update(writeAuthority=True)),
                bad_payload(lambda x: p(x).update(clips=[{"clip": "c0", "source": "s0"}])),
                bad_payload(lambda x: s(x).update(assetId="PRIVATE_NATIVE_ASSET")),
                bad_payload(lambda x: s(x).update(rawRef="PRIVATE_RAW_REF")),
                bad_payload(lambda x: s(x).update(source="s2")),
                bad_payload(lambda x: s(x)["declaredMedia"].update(path="/tmp/PRIVATE_SOURCE.mov")),
                bad_payload(lambda x: s(x)["declaredMedia"].update(durationMs=True)),
                bad_payload(lambda x: s(x).update(sourceRanges=[window(0, 3000), window(2000, 4000)])),
                bad_payload(lambda x: o(x).update(scopeRestricted=True)),
                bad_payload(lambda x: o(x).update(profileFingerprint="PRIVATE_PROFILE")),
                bad_payload(lambda x: o(x)["frames"][0].update(jpegSha256="a"*64)),
                bad_payload(lambda x: o(x)["frames"][0].update(scene="/tmp/PRIVATE_FRAME.mov")),
                bad_payload(lambda x: o(x)["frames"][0].update(scene="a"*64)),
                bad_payload(lambda x: o(x)["frames"][0].update(sampleMs=4000)),
                bad_payload(lambda x: o(x)["frames"][0]["timestamp"].update(pts=1001)),
                bad_payload(lambda x: o(x)["frames"][0]["visibleText"][0].update(uncertain=1)),
                bad_payload(lambda x: o(x)["speech"][0].update(endMs=4001)),
                bad_payload(lambda x: o(x)["speech"][0].update(text="api_key=PRIVATE_SPEECH_KEY")),
                bad_payload(lambda x: o(x)["links"][0]["reviewSamples"][0].update(frame=22)),
                bad_payload(lambda x: o(x)["metrics"][0].update(rmsDbfs=-2)),
                bad_payload(lambda x: o(x)["speakers"][0].update(speaker="PRIVATE_SPEAKER")),
                bad_payload(lambda x: o(x).update(visualCoverage="continuous")),
                dict(request, sourceUnderstandingEnvelope=seal(raw='{"prompt":"bad","prompt":'+compact(owner)+
                     ',"projection":'+compact(initial["projection"])+'}')),
            ]
            for invalid_prompt in ("/tmp/PRIVATE_INPUT.mov", "api_key=PRIVATE_PROMPT", "a"*64,
                                   "4c42fa55-8331-4564-9c00-abc123abc123"):
                bad_context = dict(initial, prompt=invalid_prompt)
                invalid_inputs.append(dict(request, prompt=invalid_prompt, sourceUnderstandingEnvelope=seal(bad_context)))
            before = len(requests)
            expected.update(context=initial, route="plan", auth=None, hash=request["sourceUnderstandingEnvelope"]["sha256"])
            replies[:] = []
            for req in invalid_inputs:
                result = invoke(req)
                assert result.get("error") and "candidate" not in result and len(requests) == before and not errors, result
                case_count += 1

            # Existing generic dialogue protocol remains unchanged; new
            # specialized worker never falls back to it on malformed input.
            old_owner = "当前工程帧率是多少？"
            contract = {"version": 1, "mode": "answer_or_clarify"}
            old_payload = {"prompt": old_owner, "dialogueContract": contract, "requiresTimelineEdit": False,
                           "project": {"id": "fixture-project", "revision": 1, "fps": 25}}
            old = {"op": "plan", "connection": conn, "prompt": old_owner, "dialogueContract": contract,
                   "providerEnvelope": seal(old_payload), "history": ["PRIVATE_LEGACY_HISTORY"]}
            expected.update(context=old_payload, route="legacy", auth=None, hash=None)
            replies[:] = [{"reply": "25 fps", "commands": []}]
            result = invoke(old)
            assert len(requests) == before + 1 and not errors and not replies, (result, errors)
            assert result.get("dialogueRawVerified") is True and result.get("commands") == [] and "candidate" not in result, result
            case_count += 1

        print(f"SOURCE_UNDERSTANDING_PLAN_HELPER_PROTOCOL {args.kind} cases={case_count} actual_posts={len(requests)} "
              f"zero_post_negatives={len(invalid_inputs)} strict_reply_faults={len(faults)}")
    finally:
        server.shutdown()
        server.server_close()


if __name__ == "__main__":
    main()
