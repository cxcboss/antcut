"""Synthetic direct helper review privacy. No real media or service."""
import argparse
import base64
import json
import os
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--helper", type=Path, required=True)
    ap.add_argument("--kind", choices=("swift","windows"), required=True)
    ap.add_argument("--ffmpeg", required=True)
    args = ap.parse_args()
    jpeg = subprocess.check_output([args.ffmpeg, "-v", "error", "-f", "lavfi", "-i",
        "color=blue:s=32x32:d=0.1", "-threads", "1", "-frames:v", "1", "-f", "image2pipe", "-vcodec", "mjpeg", "-"])
    assert jpeg[:2] == b"\xff\xd8" and jpeg[-2:] == b"\xff\xd9"
    seen = []
    slot_reply = []
    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            raw = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            user = next(m["content"] for m in raw["messages"] if m["role"] == "user")
            system = next(m["content"] for m in raw["messages"] if m["role"] == "system")
            if isinstance(user, list):
                context = json.loads(next(x["text"] for x in user if x["type"] == "text"))
                image_count = sum(x.get("type") == "image_url" for x in user)
            else:
                context = json.loads(user)
                image_count = 0
            seen.append({"context": context, "system": system, "images": image_count})
            answer={"approved":True,"summary":"当前合成样本通过","fix":""}
            if context.get("wholeSlotReview") and slot_reply:
                answer["slotAssignments"]=slot_reply[0]
            data = json.dumps({"choices":[{"message":{"content":json.dumps(answer, ensure_ascii=False)}}],
                "usage":{"prompt_tokens":3,"completion_tokens":2}}).encode()
            self.send_response(200); self.send_header("Content-Length",str(len(data)))
            self.send_header("Content-Type","application/json");self.end_headers();self.wfile.write(data)
        def log_message(self,*_): pass
    server = ThreadingHTTPServer(("127.0.0.1",0), Handler)
    thread = threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    try:
        with tempfile.TemporaryDirectory(prefix="antcut-review-privacy-") as folder:
            env = dict(os.environ, HOME=folder, TMPDIR=folder, TMP=folder, TEMP=folder,
                       HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9",
                       ALL_PROXY="http://127.0.0.1:9", NO_PROXY="127.0.0.1,localhost",
                       http_proxy="http://127.0.0.1:9", https_proxy="http://127.0.0.1:9",
                       all_proxy="http://127.0.0.1:9", no_proxy="127.0.0.1,localhost")
            request = {"op":"reviewEditor","connection":{"kind":"api","model":"synthetic-model",
                "endpoint":f"http://127.0.0.1:{server.server_port}/v1"},
                "intent":"检查本轮授权草稿","timeline":{"timeline":[{"id":"fixture-c1",
                    "asset":"fixture-a1","startMs":0,"durationMs":1000}]},
                "technicalReview":{"warning":False},"frameSheet":base64.b64encode(jpeg).decode(),
                "frameTimesMs":[0],"earlierUserInstructions":["PRIVATE_PRIOR_OWNER"],
                "history":[{"text":"PRIVATE_OTHER_HISTORY"}],"conversation":["PRIVATE_OTHER_CHAT"],
                "project":{"secret":"PRIVATE_FOREIGN_PROJECT"}}
            def invoke(value):
                return json.loads(subprocess.check_output([str(args.helper.resolve())],
                    input=json.dumps(value,ensure_ascii=False).encode(),env=env,timeout=30))
            result = invoke(request)
            assert result.get("approved") is True and result.get("visual") is True and len(seen)==1, result
            capture=seen[0]
            assert capture["images"]==1 and capture["context"]["intent"]==request["intent"]
            assert capture["context"]["timeline"]["timeline"][0]["asset"]=="fixture-a1"
            assert "PRIVATE_" not in json.dumps(capture) and "earlierUserInstructions" not in capture["context"]
            request["timeline"]["timeline"][0]["asset"]="/synthetic/private-source.mov"
            result=invoke(request)
            assert "error" in result and len(seen)==1, "private review field reached provider"
            request["timeline"]["timeline"][0]["asset"]="fixture-a1"
            request["intent"]="字幕核对 api_key=a"
            result=invoke(request)
            assert "error" in result and len(seen)==1, "private review credential reached provider"
            # A versioned factual route is distinct from ordinary no-image
            # review: no picture claim and no semantic approval from mere timing.
            request["intent"]="核对选中片段内容与顺序"
            request.pop("frameSheet"); request.pop("frameTimesMs")
            request["timeline"]["timeline"][0].update({"track":"video","inMs":400,
                "sourceDurationMs":1000,"sourceDescription":"合成素材中实际观察为蓝色",
                "sourceSampleTimesMs":[450,1200]})
            request["factReview"]={"version":1,"kind":"currentSelectedSourceFacts",
                                   "selectedClipIds":["fixture-c1"]}
            result=invoke(request)
            assert result.get("approved") is True and result.get("visual") is False and len(seen)==2,result
            facts=seen[-1]
            assert facts["images"]==0 and facts["context"]["factReview"]==request["factReview"]
            assert facts["context"]["timeline"]["timeline"][0]["sourceSampleTimesMs"]==[450,1200]
            assert "事实不足" in facts["system"] and "approved=false" in facts["system"]
            assert "PRIVATE_" not in json.dumps(facts)
            for wrong in ([10],[1400],[]):
                request["timeline"]["timeline"][0]["sourceSampleTimesMs"]=wrong
                assert "error" in invoke(request) and len(seen)==2,"unbound fact sample reached provider"
            request["timeline"]["timeline"][0]["sourceSampleTimesMs"]=[450]
            request["factReview"]["selectedClipIds"]=["foreign"]
            assert "error" in invoke(request) and len(seen)==2,"unbound fact row reached provider"
            request["factReview"]["selectedClipIds"]=["fixture-c1"]
            request["frameSheet"]=base64.b64encode(jpeg).decode()
            assert "error" in invoke(request) and len(seen)==2,"fact review sent visual data"
            request.pop("frameSheet");request.pop("factReview")
            result=invoke(request)
            assert result.get("approved") is True and result.get("visual") is False and len(seen)==3,result
            assert "factReview" not in seen[-1]["context"] and "事实不足" not in seen[-1]["system"]
            request["timeline"]["timeline"][0]["sourceDescription"]="真实观察 ALPHA"
            request["timeline"]["timeline"].append({"id":"fixture-c2","asset":"fixture-a2",
                "track":"video","inMs":0,"startMs":1000,"durationMs":1000,"sourceDurationMs":1000,
                "sourceDescription":"真实观察 BRAVO","sourceSampleTimesMs":[200]})
            request["factReview"]={"version":1,"kind":"currentSelectedSourceFacts",
                "selectedClipIds":["fixture-c1","fixture-c2"]}
            b={"minMs":1000,"maxMs":1000,"approximate":False}
            contract={"version":1,"slots":[{"id":"slot-1","label":"ALPHA","domain":"shot","duration":b},
                {"id":"slot-2","label":"BRAVO","domain":"shot","duration":b}],
                "before":[{"before":"slot-1","after":"slot-2"}],
                "selectedClipIds":["fixture-c1","fixture-c2"],
                "hostAssignments":[{"slotId":"slot-1","clipId":"fixture-c1"},{"slotId":"slot-2","clipId":"fixture-c2"}]}
            request["wholeSlotReview"]=contract
            result=invoke(request)
            assert result.get("approved") is True and "slotAssignments" not in result and len(seen)==4,result
            assert seen[-1]["context"]["wholeSlotReview"]==contract and seen[-1]["images"]==0
            assert "逐项" in seen[-1]["system"]
            assignments=contract.pop("hostAssignments")
            assert "error" in invoke(request) and len(seen)==4,"unique graph must have host identity binding"
            contract["hostAssignments"]=[assignments[0],assignments[0]]
            assert "error" in invoke(request) and len(seen)==4,"duplicate assigned rows must fail before remote"
            contract["hostAssignments"]=assignments
            contract["before"].append({"before":"slot-2","after":"slot-1"})
            assert "error" in invoke(request) and len(seen)==4,"cyclic slot graph reached remote"
            contract["before"]=[]
            assert "error" in invoke(request) and len(seen)==4,"ambiguous graph cannot invent host identity"
            contract.pop("hostAssignments")
            assert "error" in invoke(request) and len(seen)==5,"independent reviewer omitted required mapping"
            slot_reply.append(assignments)
            result=invoke(request)
            assert result.get("approved") is True and result.get("slotAssignments")==assignments and len(seen)==6,result
            slot_reply[0]=[assignments[0],assignments[0]]
            assert "error" in invoke(request) and len(seen)==7,"independent review duplicate mapping accepted"
            print(json.dumps({"helperKind":args.kind,"actualAuthorizedImages":capture["images"],
                "normalPosts":1,"privatePathPosts":0,"privateCredentialPosts":0,"priorOrOtherContext":False,
                "factPosts":1,"invalidFactPosts":0,"ordinaryNoImagePosts":1,
                "slotUniquePosts":1,"slotAmbiguousPosts":3,"forgedHostSlotPosts":0,
                "scope":"synthetic direct helper only"},ensure_ascii=False))
    finally:
        server.shutdown();server.server_close();thread.join()

if __name__ == "__main__":
    main()
