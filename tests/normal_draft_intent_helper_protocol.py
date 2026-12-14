"""Actual compiled native helper/local loopback fixture, NOT AI editing quality."""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading

from selection_intent_helper_protocol import compact, alias, Endpoint, ProxyTrap, Handler

class V2Handler(Handler):
    def do_POST(self):
        if self.server.mode not in {"truncated","unfinished"}:
            return super().do_POST()
        body=self.rfile.read(int(self.headers.get("Content-Length","0")))
        self.server.posts.append({"path":self.path,"body":json.loads(body),"auth":bool(self.headers.get("Authorization"))})
        raw=compact({"choices":[{"message":{"content":self.server.reply},
            "finish_reason":"length" if self.server.mode=="unfinished" else "stop"}],"model":"local-fixture"})
        self.send_response(200);self.send_header("Content-Type","application/json")
        self.send_header("Content-Length",str(len(raw)));self.end_headers()
        self.wfile.write(raw[:len(raw)//2] if self.server.mode=="truncated" else raw)
        self.close_connection=True

def digest(data):
    return hashlib.sha256(data).hexdigest()

def fixture(text):
    return {"version":2,"mode":"normal_draft_intent","turn":alias("T",901),"writeAuthority":False,
            "sourceEvidence":"not_qualified","intentText":text,"sources":[
                {"source":alias("S",1),"kind":"video","durationMs":6000},
                {"source":alias("S",2),"kind":"audio","durationMs":4000},
                {"source":alias("S",3),"kind":"audio","durationMs":4000},
                {"source":alias("S",4),"kind":"subtitle","durationMs":None}]}

def candidate(p):
    return {"version":2,"turn":p["turn"],"kind":"draft",
            "goal":{"purpose":"coherent_sequence","pace":"delegated","visualPriority":"coherence"},
            "picture":{"policy":"delegate_bounded","sources":[alias("S",1)]},
            "duration":{"mode":"fixed","minMs":5000,"maxMs":5000},
            "voice":{"state":"use","source":alias("S",2),"placement":"whole_at_zero","gainBp":10000},
            "music":{"state":"use","source":alias("S",3),"placement":"whole_at_zero","gainBp":2500},
            "captions":{"state":"use","source":alias("S",4),"placement":"authored_clock_at_zero"},
            "protections":{"preserveVideoAudio":True,"currentCanvas":True,"noGenerated":True,"noExport":True},"unknowns":[]}

def wrap(p,endpoint):
    body=compact(p); h=digest(body)
    return {"op":"normalDraftIntentProposal","providerEnvelope":{"version":1,"payloadJson":body.decode(),"sha256":h},
            "plannerRoute":{"version":1,"kind":"api","endpoint":endpoint,"model":"local-fixture"},
            "connection":{"kind":"api","endpoint":endpoint,"model":"local-fixture"},
            "projectionApproval":{"version":1,"turn":p["turn"],"payloadSha256":h,
                 "projectedTextSha256":digest(p["intentText"].encode()),"writeAuthority":False}}

def main():
    parser=argparse.ArgumentParser();parser.add_argument("--helper",required=True);parser.add_argument("--kind",required=True,choices=["swift","windows"])
    args=parser.parse_args();helper=Path(args.helper).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="antcut-normal-intent-v2-") as tmp:
        server=Endpoint();server.RequestHandlerClass=V2Handler;thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
        trap=ProxyTrap();trap_thread=threading.Thread(target=trap.serve_forever,daemon=True);trap_thread.start()
        endpoint=f"http://127.0.0.1:{server.server_port}/v1/chat/completions"
        p=fixture("帮我把画面和声音整理得自然、有节奏");valid=candidate(p)
        env={**os.environ,"HOME":tmp,"TMPDIR":tmp,"TEMP":tmp,"TMP":tmp,"ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE":"1"}
        for key in list(env):
            if key.lower() in {"http_proxy","https_proxy","all_proxy","no_proxy"}:env.pop(key,None)
        env["NO_PROXY"]="127.0.0.1"
        observed=0
        def run(name,req,posts,ok,reply=None,mode="ok",enabled=True,proxy=False,expected=None):
            nonlocal observed
            server.mode=mode;server.reply=compact(valid if reply is None else reply).decode() if not isinstance(reply,str) else reply
            start=len(server.posts);trap_start=len(trap.requests);actual_env=dict(env)
            if not enabled:actual_env.pop("ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE",None)
            if proxy:
                address=f"http://127.0.0.1:{trap.server_port}"
                actual_env.update({k:address for k in ["HTTP_PROXY","http_proxy","HTTPS_PROXY","https_proxy","ALL_PROXY","all_proxy"]})
                actual_env.update(NO_PROXY="",no_proxy="")
            proc=subprocess.run([str(helper)],input=req if isinstance(req,bytes) else compact(req),stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE,timeout=25,env=actual_env,cwd=tmp)
            delta=server.posts[start:];observed+=len(delta);result=json.loads(proc.stdout)
            print(json.dumps({"case":name,"posts":delta,"exit":proc.returncode,"stdout":result},ensure_ascii=False),flush=True)
            assert len(trap.requests)==trap_start,(name,"proxy contacted")
            assert len(delta)==posts,(name,len(delta),posts)
            assert ("rawCandidate" in result and "error" not in result)==ok,(name,result)
            expected=p if expected is None else expected
            for one in delta:
                msgs=one["body"]["messages"]
                assert one["path"]=="/v1/chat/completions" and not one["auth"] and one["body"]["stream"] is False
                assert len(msgs)==2 and msgs[0]["role"]=="system" and msgs[1]["role"]=="user"
                assert isinstance(msgs[1]["content"],str) and msgs[1]["content"].encode()==compact(expected)
                assert not any(k in msgs[1]["content"] for k in ("projectionApproval","payloadSha256","projectedTextSha256","projectId","history","image_url","apiKey"))
            if ok:assert json.loads(result["rawCandidate"])==json.loads(server.reply)
        try:
            for label,text in [("chinese",p["intentText"]),("english","Make a coherent editable sequence with the imported audio."),
                               ("vague","剪一个舒服一点的短片")]:
                use=fixture(text);run(label,wrap(use,endpoint),1,True,reply=candidate(use),expected=use)
            run("proxy-isolation",wrap(p,endpoint),1,True,proxy=True)
            c=copy.deepcopy(valid);c["kind"]="clarify";c["goal"]["purpose"]=None;c["unknowns"]=["purpose"]
            run("honest-unknown",wrap(p,endpoint),1,True,reply=c)
            run("flag-off",wrap(p,endpoint),0,False,enabled=False)
            for field,value in [("writeAuthority",True),("sourceEvidence","verified"),("intentText","/tmp/private.wav"),
                               ("mode","selection_only"),("projectId","private-id"),("slots",[])]:
                invalid=copy.deepcopy(p);invalid[field]=value;run("request-"+field,wrap(invalid,endpoint),0,False)
            invalid=copy.deepcopy(p);invalid["sources"][3]["durationMs"]=1000;run("fake-caption-duration",wrap(invalid,endpoint),0,False)
            invalid=copy.deepcopy(p);invalid["sources"][1]["source"]=invalid["sources"][0]["source"];run("duplicate-source",wrap(invalid,endpoint),0,False)
            invalid=copy.deepcopy(p);invalid["intentText"]="deadbeef-1234-4321-8765-123456789abc";run("stable-private-identity",wrap(invalid,endpoint),0,False)
            for field in ("projectedTextSha256","payloadSha256","turn","writeAuthority"):
                invalid=wrap(p,endpoint); invalid["projectionApproval"][field]=True if field=="writeAuthority" else "wrong"
                run("approval-"+field,invalid,0,False)
            invalid=wrap(p,endpoint);del invalid["projectionApproval"];run("approval-missing",invalid,0,False)
            invalid=wrap(p,endpoint);invalid["connection"]["apiKey"]="synthetic-token";run("credential",invalid,0,False)
            invalid=wrap(p,endpoint);invalid["plannerRoute"]["model"]="other";run("route-drift",invalid,0,False)
            for host in ("localhost","127.1","2130706433","0x7f000001","%31%32%37.0.0.1","127.0.0.1."):
                run("not-literal-"+host,wrap(p,endpoint.replace("127.0.0.1",host)),0,False)
            run("query",wrap(p,endpoint+"?x=1"),0,False);run("fragment",wrap(p,endpoint+"#x"),0,False)
            run("userinfo",wrap(p,endpoint.replace("127.0.0.1","test:password@127.0.0.1")),0,False)
            outer=compact(wrap(p,endpoint));run("outer-duplicate",b'{"op":"normalDraftIntentProposal",'+outer[1:],0,False)
            invalid=wrap(p,endpoint);raw=b'{"version":2,'+compact(p)[1:];h=digest(raw)
            invalid["providerEnvelope"].update(payloadJson=raw.decode(),sha256=h);invalid["projectionApproval"]["payloadSha256"]=h
            run("payload-duplicate",invalid,0,False)
            for name,change in [
                ("commands",lambda c:c.update(commands=[{"type":"export"}])),
                ("authority",lambda c:c.update(writeAuthority=True)),
                ("foreign",lambda c:c["music"].update(source=alias("S",99))),
                ("duplicate-role",lambda c:c["music"].update(source=alias("S",2))),
                ("caption-guess",lambda c:c["captions"].update(durationMs=1000)),
                ("protection",lambda c:c["protections"].update(noExport=False)),
                ("fake-evidence",lambda c:c.update(sourceEvidence="complete")),
                ("fractional-gain",lambda c:c["voice"].update(gainBp=3.5)),
                ("unmentioned-unknown",lambda c:c["goal"].update(purpose=None))]:
                bad=copy.deepcopy(valid);change(bad);run("candidate-"+name,wrap(p,endpoint),1,False,reply=bad)
            run("candidate-duplicate",wrap(p,endpoint),1,False,reply='{"version":2,'+compact(valid).decode()[1:])
            run("non2xx",wrap(p,endpoint),1,False,mode="http")
            run("disconnect",wrap(p,endpoint),1,False,mode="disconnect")
            run("redirect",wrap(p,endpoint),1,False,mode="redirect")
            run("truncated-response",wrap(p,endpoint),1,False,mode="truncated")
            run("unfinished-response",wrap(p,endpoint),1,False,mode="unfinished")
            print(f"NORMAL_DRAFT_INTENT_V2_HELPER_ACTUAL {args.kind} posts={observed} no_write_authority")
        finally:
            server.shutdown();server.server_close();thread.join();trap.shutdown();trap.server_close();trap_thread.join()
if __name__=="__main__":main()
