"""Actual compiled helper / local HTTP fixture; no online AI or native edit."""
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

def compact(obj):
    return json.dumps(obj,ensure_ascii=False,separators=(",",":")).encode("utf-8")

def alias(prefix,n):
    return prefix+f"{n:032X}"

def fixture():
    rows=[{"source":alias("S",i),"kind":k,"durationMs":d} for i,k,d in [(1,"video",5000),(2,"audio",4000),(3,"subtitle",None)]]
    slots=[{"ref":alias("R",i*3+j),"source":row["source"]} for i,row in enumerate(rows) for j in range(3)]
    return {"version":1,"mode":"selection_only","turn":alias("T",999),"writeAuthority":False,
            "sourceEvidence":"not_qualified","intentText":"帮我把画面、声音和字幕安排得自然些","sources":rows,"slots":slots}

def candidate(p):
    first=p["slots"][0]; return {"version":1,"turn":p["turn"],"kind":"proposed","occurrences":[
        {"ref":first["ref"],"source":first["source"],"role":"video","sourceStartMs":0,"sourceEndMs":1000,"timelineMs":0,"eventRef":None}],"unknowns":[]}

def wrap(p,endpoint):
    body=compact(p)
    return {"op":"readonlyIntentProposal","providerEnvelope":{"version":1,"payloadJson":body.decode(),"sha256":hashlib.sha256(body).hexdigest()},
            "plannerRoute":{"version":1,"kind":"api","endpoint":endpoint,"model":"local-fixture"},
            "connection":{"kind":"api","endpoint":endpoint,"model":"local-fixture"}}

class Endpoint(ThreadingHTTPServer):
    daemon_threads=True
    def __init__(self):
        super().__init__(("127.0.0.1",0),Handler)
        self.posts=[];self.mode="ok";self.expected=None;self.reply=None

class ProxyTrap(ThreadingHTTPServer):
    daemon_threads=True
    def __init__(self):
        super().__init__(("127.0.0.1",0),ProxyTrapHandler)
        self.requests=[]

class ProxyTrapHandler(BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def deny(self):
        # Never relay. A contacted proxy is a failure even if the intended
        # loopback server also eventually receives the request.
        self.server.requests.append((self.command,self.path))
        self.send_response(502)
        self.send_header("Content-Length","0")
        self.end_headers()
    do_POST=do_CONNECT=do_GET=do_HEAD=deny

class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def do_POST(self):
        server=self.server
        body=self.rfile.read(int(self.headers.get("Content-Length","0")))
        raw={"path":self.path,"body":json.loads(body),"auth":bool(self.headers.get("Authorization"))}
        server.posts.append(raw)
        if server.mode=="disconnect":
            self.close_connection=True
            return
        if server.mode=="redirect" and self.path!="/trap":
            self.send_response(307)
            self.send_header("Location",f"http://127.0.0.1:{server.server_port}/trap")
            self.send_header("Content-Length","0");self.end_headers();return
        if server.mode=="http":
            self.send_response(503);self.send_header("Content-Length","0");self.end_headers();return
        result=compact({"choices":[{"message":{"content":server.reply},"finish_reason":"stop"}],"model":"local-fixture"})
        self.send_response(200);self.send_header("Content-Type","application/json")
        self.send_header("Content-Length",str(len(result)));self.end_headers();self.wfile.write(result)

def main():
    ap=argparse.ArgumentParser();ap.add_argument("--helper",required=True);ap.add_argument("--kind",required=True,choices=["swift","windows"])
    args=ap.parse_args();helper=Path(args.helper).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="antcut-selection-intent-protocol-") as tmp:
        server=Endpoint();thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
        trap=ProxyTrap();trap_thread=threading.Thread(target=trap.serve_forever,daemon=True);trap_thread.start()
        root=Path(tmp);endpoint=f"http://127.0.0.1:{server.server_port}/v1/chat/completions"
        p=fixture();valid=candidate(p)
        env={**os.environ,"HOME":tmp,"TMPDIR":tmp,"TEMP":tmp,"TMP":tmp,"ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE":"1"}
        # The helper itself is constrained to literal credential-free local
        # transport. A failure or redirect must not create any second POST.
        for key in list(env):
            if key.lower() in {"http_proxy","https_proxy","all_proxy","no_proxy"}: env.pop(key,None)
        env["NO_PROXY"]="127.0.0.1"
        observed=0
        def run(name,req,expected_posts,ok,mode="ok",reply=None,enabled=True,proxy_environment=False):
            nonlocal observed
            server.mode=mode;server.reply=compact(valid if reply is None else reply).decode() if not isinstance(reply,str) else reply
            start=len(server.posts);actual_env=dict(env)
            if not enabled:actual_env.pop("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE",None)
            if proxy_environment:
                proxy_url=f"http://127.0.0.1:{trap.server_port}"
                actual_env.update({"HTTP_PROXY":proxy_url,"http_proxy":proxy_url,"HTTPS_PROXY":proxy_url,
                    "https_proxy":proxy_url,"ALL_PROXY":proxy_url,"all_proxy":proxy_url,"NO_PROXY":"","no_proxy":""})
            trap_before=len(trap.requests)
            proc=subprocess.run([str(helper)],input=req if isinstance(req,bytes)else compact(req),stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                                timeout=25,env=actual_env,cwd=tmp)
            delta=server.posts[start:];observed+=len(delta)
            print(json.dumps({"case":name,"posts":delta,"exit":proc.returncode,"stdout":proc.stdout.decode(errors="replace")},ensure_ascii=False),flush=True)
            assert len(trap.requests)==trap_before,(name,"synthetic proxy trap contacted",trap.requests)
            assert len(delta)==expected_posts,(name,len(delta),expected_posts)
            result=json.loads(proc.stdout)
            assert ("rawCandidate" in result and "error" not in result)==ok,(name,result)
            for one in delta:
                body=one["body"];msgs=body["messages"]
                assert one["path"]=="/v1/chat/completions" and not one["auth"] and body["stream"] is False
                assert len(msgs)==2 and msgs[0]["role"]=="system" and msgs[1]["role"]=="user" and isinstance(msgs[1]["content"],str)
                assert json.loads(msgs[1]["content"])==p,(name,"payload altered")
                assert "未识别" in msgs[0]["content"] and "只输出" in msgs[0]["content"]
                assert not any(x in msgs[1]["content"] for x in ("commands","history","image_url","path","apiKey"))
            if ok:assert json.loads(result["rawCandidate"])==json.loads(server.reply)
        try:
            run("affirmative",wrap(p,endpoint),1,True)
            run("literal-direct-with-proxy-env",wrap(p,endpoint),1,True,proxy_environment=True)
            clarification=copy.deepcopy(valid);clarification["kind"]="clarify";clarification["occurrences"]=[];clarification["unknowns"]=[{"ref":None,"field":"selection"}]
            run("honest-unknown",wrap(p,endpoint),1,True,reply=clarification)
            run("flag-off",wrap(p,endpoint),0,False,enabled=False)
            for name,field,value in [("named-mode","mode","named_span"),("write","writeAuthority",True),("private","intentText","/tmp/private.wav"),("extra","projectId","secret-id")]:
                invalid=copy.deepcopy(p);invalid[field]=value;run(name,wrap(invalid,endpoint),0,False)
            invalid=wrap(p,endpoint);invalid["connection"]["apiKey"]="synthetic-no-real-token";run("credential-deny",invalid,0,False)
            for alias_host in ("localhost","127.1","2130706433","0x7f000001","%31%32%37.0.0.1","127.0.0.1."):
                invalid=wrap(p,endpoint.replace("127.0.0.1",alias_host))
                run("not-literal-loopback-"+alias_host,invalid,0,False)
            run("uppercase-scheme",wrap(p,endpoint.replace("http:","HTTP:")),0,False)
            run("unexpected-userinfo",wrap(p,endpoint.replace("127.0.0.1","fixture:password@127.0.0.1")),0,False)
            run("query-deny",wrap(p,endpoint+"?synthetic=1"),0,False)
            run("fragment-deny",wrap(p,endpoint+"#synthetic"),0,False)
            run("unapproved-path",wrap(p,endpoint.replace("/v1/chat/completions","/trap")),0,False)
            invalid=wrap(p,endpoint);invalid["providerEnvelope"]["sha256"]="0"*64;run("bad-seal",invalid,0,False)
            outer=compact(wrap(p,endpoint));run("outer-duplicate",b'{"op":"readonlyIntentProposal",'+outer[1:],0,False)
            duplicate=wrap(p,endpoint);raw=b'{"version":1,'+compact(p)[1:];duplicate["providerEnvelope"]["payloadJson"]=raw.decode();duplicate["providerEnvelope"]["sha256"]=hashlib.sha256(raw).hexdigest()
            run("payload-duplicate",duplicate,0,False)
            malicious=copy.deepcopy(valid);malicious["commands"]=[{"type":"export"}];run("candidate-command",wrap(p,endpoint),1,False,reply=malicious)
            foreign=copy.deepcopy(valid);foreign["occurrences"][0]["source"]=alias("S",99);run("candidate-foreign",wrap(p,endpoint),1,False,reply=foreign)
            run("candidate-duplicate",wrap(p,endpoint),1,False,reply='{"version":1,'+compact(valid).decode()[1:])
            run("non2xx",wrap(p,endpoint),1,False,mode="http")
            run("held-disconnect",wrap(p,endpoint),1,False,mode="disconnect")
            run("redirect-no-retry",wrap(p,endpoint),1,False,mode="redirect")
            print(f"SELECTION_INTENT_HELPER_PROTOCOL {args.kind} native helper actual posts={observed} no write authority")
        finally:
            server.shutdown();server.server_close();thread.join()
            trap.shutdown();trap.server_close();trap_thread.join()

if __name__=="__main__":main()
