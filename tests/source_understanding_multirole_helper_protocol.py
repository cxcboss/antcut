"""Mixed-source v1 helper wire test with synthetic evidence, loopback only.

No physical decoding, owner action, native transaction or Windows-platform
qualification is implied. When run against a Mac-built Windows-source helper,
only helper protocol parity is asserted.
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

def span(a, b):
    return {"startMs": a, "endMs": b}

def main():
    args = argparse.ArgumentParser()
    args.add_argument("--helper", type=Path, required=True)
    args.add_argument("--kind", choices=("swift", "windows"), required=True)
    opt = args.parse_args()
    nonce = "d" + "ab" * 16
    duration = 2000
    video = {"source":nonce+"_v0","sourceRanges":[span(0,3000)],
             "observations":{"frames":[{"id":0,"origin":"provider_frame_observation","coverage":"sample_point_only",
                 "sampleMs":500,"scene":"合成海边","events":[],"visibleText":[]}],
                 "speech":[],"unobservedTime":"unknown"}}
    speech = {"id":0,"origin":"local_asr","status":"estimate_not_verified","uncertain":True,
              "text":"合成语音","startMs":250,"endMs":900}
    caption = {"id":0,"origin":"authored_srt","status":"authored_literal_not_speech",
               "text":"合成字幕","startMs":250,"endMs":900}
    roles = [{"sourceAlias":nonce+"_a","role":"external_audio","startMs":0,"inMs":0,
              "durationMs":duration,"gain":0.5,
              "evidence":{"coverage":"decoded_pcm_interval_only","speech":[speech],
                          "speechCoverage":"estimates_only_unobserved_time_unknown"}},
             {"sourceAlias":nonce+"_c","role":"authored_caption","startMs":0,"inMs":0,
              "durationMs":duration,"cueScope":span(0,duration),
              "evidence":{"coverage":"authored_cue_union_only","clock":"source_zero_timeline_zero","cues":[caption]}}]
    projection = {"version":1,"dispatch":nonce,"writeAuthority":False,"scope":"explicit_roles_no_association",
                  "purpose":{"kind":"compose_picture_to_paired_roles","goal":"Choose a calm visual story"},
                  "videos":[video],"roles":roles}
    candidate = {"version":1,"dispatch":nonce,
                 "segments":[{"sourceAlias":nonce+"_v0","inMs":0,"durationMs":duration,
                              "evidenceUses":[{"kind":"frame","ordinal":0}]}],
                 "roles":[{k:v for k,v in role.items() if k!="evidence"} for role in roles]}
    posts, errors, answers = [], [], []
    expected = {"projection":projection,"hash":""}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_): pass

        def do_POST(self):
            raw = self.rfile.read(int(self.headers["Content-Length"]))
            posts.append(raw)
            try:
                body = json.loads(raw)
                assert self.path == "/v1/chat/completions"
                assert self.headers.get("Authorization") == "Bearer fixture-only"
                assert body["model"] == "mixed-fixture-model" and body["stream"] is False
                messages = body["messages"]
                assert len(messages) == 2
                assert "EXACTLY" in messages[0]["content"] and messages[0]["role"] == "system"
                assert messages[1]["role"] == "user" and json.loads(messages[1]["content"]) == expected["projection"]
                assert not any(k in body for k in ("tools","functions","sessionId"))
                forbidden = ("sourceUnderstandingEnvelope","plannerRoute","payloadJson",expected["hash"],
                             "fixture-only","PRIVATE_NATIVE","assetId","projectId","contentId","rawRef")
                assert all(x.encode() not in raw for x in forbidden)
                assert answers, "unexpected retry or double POST"
                text = answers.pop(0)
            except Exception as exc:
                errors.append(repr(exc))
                text = "{}"
            data = compact({"model":"UNTRUSTED_PROVIDER_LABEL","choices":[{"message":{"content":text}}],
                            "usage":{"prompt_tokens":3,"completion_tokens":2}}).encode()
            self.send_response(200)
            self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(data)))
            self.end_headers()
            self.wfile.write(data)
    server = ThreadingHTTPServer(("127.0.0.1",0), Handler)
    threading.Thread(target=server.serve_forever,daemon=True).start()
    cases = 0
    try:
        route = {"version":1,"kind":"api","endpoint":f"http://127.0.0.1:{server.server_port}/v1","model":"mixed-fixture-model"}
        request = {"op":"sourceUnderstandingMultiRolePlan","plannerRoute":route,
                   "connection":{**{k:v for k,v in route.items() if k!="version"},"apiKey":"fixture-only"},
                   "sourceUnderstandingEnvelope":seal(compact(projection))}
        with tempfile.TemporaryDirectory(prefix="antcut-multi-wire-") as tmp:
            env = dict(os.environ, HOME=tmp, TMPDIR=tmp, TMP=tmp, TEMP=tmp,
                       HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                       ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                       http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                       all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")
            def invoke(req):
                p = subprocess.run([str(opt.helper.resolve())], input=compact(req).encode(),
                                   capture_output=True,env=env,timeout=40,check=True)
                return json.loads(p.stdout)
            def valid(req, payload, text, expect_raw=True):
                nonlocal cases
                before=len(posts)
                expected.update(projection=payload,hash=req["sourceUnderstandingEnvelope"]["sha256"])
                answers.append(text)
                r=invoke(req)
                assert not errors and not answers and len(posts)==before+1,(r,errors)
                if expect_raw:
                    assert set(r)=={"rawCandidate","usage"} and r["rawCandidate"]==text,r
                    assert r["usage"]=={"provider":"api","model":"mixed-fixture-model","remoteRequests":1,"input":3,"output":2} or (
                        r["usage"].get("cached")==0 and {k:v for k,v in r["usage"].items() if k!="cached"}==
                        {"provider":"api","model":"mixed-fixture-model","remoteRequests":1,"input":3,"output":2}),r
                else:
                    assert r.get("error") and "rawCandidate" not in r,r
                cases+=1
            def invalid(req):
                nonlocal cases
                before=len(posts)
                r=invoke(req)
                assert r.get("error") and "rawCandidate" not in r and len(posts)==before,(r,errors)
                cases+=1
            valid(request,projection,compact(candidate))
            # Preserve raw duplicate keys and malformed replies exactly; only
            # the host may accept/reject. No retry or helper canonicalization.
            valid(request,projection,'{"version":1,"version":2,"dispatch":"'+nonce+'"}')
            valid(request,projection,' { "unrecognized": true } \n')
            valid(request,projection,"x"*65537,False)
            fixed=copy.deepcopy(projection)
            del fixed["purpose"]["goal"]
            fixed_req=copy.deepcopy(request);fixed_req["sourceUnderstandingEnvelope"]=seal(compact(fixed))
            valid(fixed_req,fixed,compact(candidate))
            bad_requests=[]
            for change in (
                lambda x: x["purpose"].update(goal="/Users/private/secret.mov"),
                lambda x: x.update(projectId="PRIVATE_NATIVE"),
                lambda x: x["videos"][0]["observations"].update(links=[]),
                lambda x: x["roles"][0].update(durationMs=1999),
                lambda x: x["roles"][1]["evidence"]["cues"][0].update(endMs=2001),
                lambda x: x["videos"][0]["observations"]["frames"][0].update(sampleMs=3000),
                lambda x: x.update(writeAuthority=True),
                lambda x: x["purpose"].update(unknown=True),
            ):
                obj=copy.deepcopy(projection);change(obj)
                req=copy.deepcopy(request);req["sourceUnderstandingEnvelope"]=seal(compact(obj));bad_requests.append(req)
            dup=copy.deepcopy(request);dup["sourceUnderstandingEnvelope"]=seal('{"version":1,'+compact(projection)[1:]);bad_requests.append(dup)
            invalid_hash=copy.deepcopy(request);invalid_hash["sourceUnderstandingEnvelope"]["sha256"]="0"*64;bad_requests.append(invalid_hash)
            private_session=copy.deepcopy(request);private_session["connection"]["sessionId"]="PRIVATE_NATIVE";bad_requests.append(private_session)
            old_prompt=copy.deepcopy(request);old_prompt["prompt"]="PRIVATE_NATIVE";bad_requests.append(old_prompt)
            for req in bad_requests: invalid(req)
    finally:
        server.shutdown(); server.server_close()
    print(f"{opt.kind}: {cases} synthetic mixed-role helper wire cases; no native edit or physical media qualification")
if __name__=="__main__":
    main()
