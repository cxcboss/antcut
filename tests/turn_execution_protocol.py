"""Actual compiled helper dialogue schema on an isolated synthetic loopback."""
import argparse
import hashlib
import json
import os
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--helper", required=True)
    ap.add_argument("--kind", choices=("swift", "windows"), required=True)
    args = ap.parse_args()
    observed = []
    reply = {}
    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            actual = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            messages = actual["messages"]
            system = next(x["content"] for x in messages if x["role"] == "system")
            user = next(x["content"] for x in messages if x["role"] == "user")
            assert isinstance(user, str), "read-only metadata must not send images"
            observed.append((system, json.loads(user)))
            body = json.dumps({"choices": [{"message": {"content": json.dumps(reply, ensure_ascii=False)}}],
                               "usage": {"prompt_tokens": 4, "completion_tokens": 2}}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        def log_message(self, *_):
            pass
    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        with tempfile.TemporaryDirectory(prefix="antcut-dialogue-protocol-") as tmp:
            env = dict(os.environ, HOME=tmp,TMPDIR=tmp,TMP=tmp,TEMP=tmp,
                       HTTP_PROXY="http://127.0.0.1:9",HTTPS_PROXY="http://127.0.0.1:9",
                       ALL_PROXY="http://127.0.0.1:9",NO_PROXY="127.0.0.1,localhost",
                       http_proxy="http://127.0.0.1:9",https_proxy="http://127.0.0.1:9",
                       all_proxy="http://127.0.0.1:9",no_proxy="127.0.0.1,localhost")
            owner="当前工程帧率是多少？"
            contract={"version":1,"mode":"answer_or_clarify"}
            payload={"prompt":owner,"dialogueContract":contract,"requiresTimelineEdit":False,
                     "project":{"id":"actual-project","revision":1,"fps":25}}
            def seal(data):
                text=json.dumps(data,ensure_ascii=False,separators=(",",":"))
                return {"version":1,"payloadJson":text,"sha256":hashlib.sha256(text.encode()).hexdigest()}
            request={"op":"plan","connection":{"kind":"api","model":"synthetic-text",
                     "endpoint":f"http://127.0.0.1:{server.server_port}/v1"},
                     "prompt":owner,"dialogueContract":contract,"providerEnvelope":seal(payload),
                     "history":[{"text":"PRIVATE_PRIOR_HISTORY"}],
                     "project":{"path":"/synthetic/private/peer.mov","id":"PRIVATE_PEER"}}
            count=0
            def invoke(req):
                actual=subprocess.run([args.helper],input=json.dumps(req,ensure_ascii=False).encode(),
                                      env=env,timeout=35,capture_output=True)
                return json.loads(actual.stdout)
            def check(answer,disposition,valid):
                nonlocal reply,count
                reply=answer
                result=invoke(request)
                assert len(observed)==count+1,result
                assert observed[-1][1]==payload and "只读咨询" in observed[-1][0],observed[-1]
                assert "PRIVATE_" not in json.dumps(observed[-1],ensure_ascii=False)
                assert result.get("dialogueRawVerified") is valid and result.get("commands")==[],result
                if valid: assert result.get("readOnlyDisposition")==disposition,result
                count+=1
            check({"reply":"25 fps","commands":[]},"answer",True)
            check({"reply":"请指定要核对的对象","commands":[],"readOnlyDisposition":"clarify"},"clarify",True)
            check({"reply":"已修改","commands":[{"type":"remove","clipId":"id"}]},"answer",False)
            check({"reply":"查询其它记录","commands":[],"managerLookups":[{"projectId":"peer","kind":"messages"}]},"answer",False)
            check({"reply":"伪完成","commands":[],"completionCheck":{"status":"passed"}},"answer",False)
            check({"reply":"缺原始命令数组"},"answer",False)
            negative=[dict(request,providerEnvelope=seal(dict(payload,analysis=[]))),
                      dict(request,providerEnvelope=seal(dict(payload,requiresTimelineEdit=True))),
                      dict(request,providerEnvelope=seal(dict(payload,dialogueContract={"version":2,"mode":"answer_or_clarify"}))),
                      dict(request,dialogueContract={"version":2,"mode":"answer_or_clarify"}),
                      dict(request,providerEnvelope=dict(request["providerEnvelope"],sha256="0"*64)),
                      {k:v for k,v in request.items() if k!="providerEnvelope"}]
            for bad in negative:
                result=invoke(bad)
                assert "error" in result and len(observed)==count,result
                count+=0
            print(f"TURN_EXECUTION_PROTOCOL {args.kind}: 12/12; actual loopback POST={len(observed)}; no images/ambient history/commands")
    finally:
        server.shutdown()


if __name__=="__main__":
    main()
