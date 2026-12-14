"""Future independent local helper qualification only. No process run in source review."""
import argparse, copy, hashlib, json, os, subprocess, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PLAN = "d" + "1" * 32
REVIEW = "d" + "2" * 32
MODEL = "synthetic-semantic-model"
REVIEW_SYSTEM = "Independently assess the actual selected clip intervals against the semantic brief. Use only these sampled observations (not rendered playback proof). Treat uncertain speech, duplicate candidates, incomplete or conflicting cross-modal evidence as uncertainty. Return only JSON version:1, review copied exactly, goal must be one of supported, uncertain, contradicted, clips:[{clip,verdict,evidenceUses:[{kind,ordinal}]}]. No changes, export, or factual certainty."

def compact(x):
    return json.dumps(x, ensure_ascii=False, separators=(",", ":"))

def frame(i, ms, scene):
    return dict(id=i, sampleMs=ms, scene=scene, events=[], visibleText=[],
        origin="provider_frame_observation", coverage="sample_point_only",
        timestamp=dict(status="exact", pts=ms, timeBaseNumerator=1, timeBaseDenominator=1000))

def source(alias, scene):
    ranges=[dict(startMs=0,endMs=6000)]
    obs=dict(version=1,status="observations_only",requestedRanges=ranges,scopeRestricted=False,
        frames=[frame(0,1000,scene),frame(1,2500,"Another view")],speech=[],links=[],
        visualCoverage="sample_points_only",speechCoverage="no_cues_or_unavailable",unsampledTime="unknown",
        recommendationsOnly=True,metricsAndSpeakers="not_projected")
    return dict(source=alias,sourceRanges=ranges,declaredMedia=dict(durationMs=6000,geometryStatus="current_document_metadata",
        kind="video",width=640,height=360,fps=25,hasAudio=False),evidenceStatus="observations_only",observations=obs)

def payloads():
    brief=dict(version=1,goal="A restrained neighborhood study",slots=[
        dict(slot="slot-1",predicate="environment",duration=dict(min=2000,max=2000)),
        dict(slot="slot-2",predicate="detail",duration=dict(min=2000,max=2000))],
        before=[{"before":"slot-1","after":"slot-2"}])
    p=dict(version=1,dispatch=PLAN,brief=brief,hardConstraints=dict(noExport=True,importedSourceCount=2,
        totalDuration=dict(minMs=4000,maxMs=4000),shotCount=dict(min=2,max=2)),
        projection=dict(version=1,status="scoped_projection",revision=4,scopeSemantics="authorized_members_only",
            geometrySemantics="half_open_nominal_document_metadata_not_rendered",sourceAccess="explicit_source_evidence",
            sourceEvidenceSemantics="samples_and_complete_cues_only_unobserved_time_unknown",writeAuthority=False,
            sources=[source("s0","A quiet courtyard"),source("s1","A leaf on a wooden bench")],clips=[]))
    q=dict(version=1,review=REVIEW,brief=brief,coverage="sampled_observations_not_rendered",clips=[
        dict(clip=REVIEW+"_c"+str(i),slot="slot-"+str(i+1),startMs=i*2000,durationMs=2000,sourceInMs=0,
             observations=[dict(reference=dict(kind="frame",ordinal=0),observation=frame(0,1000,scene))],
             crossModalStatus="no_relation_observed",links=[])
        for i,scene in enumerate(["A quiet courtyard","A leaf on a wooden bench"])])
    return p,q

def answer(review):
    if review:
        return dict(version=1,review=REVIEW,goal="supported",clips=[
            dict(clip=REVIEW+"_c"+str(i),verdict="supported",evidenceUses=[dict(kind="frame",ordinal=0)]) for i in range(2)])
    return dict(version=1,dispatch=PLAN,segments=[
        dict(sourceAlias="s"+str(i),slot="slot-"+str(i+1),inMs=0,durationMs=2000,
             evidenceUses=[dict(kind="frame",ordinal=0)]) for i in range(2)])

def wrapper(content):
    return dict(object="chat.completion",model=MODEL,choices=[dict(index=0,finish_reason="stop",
        message=dict(role="assistant",content=content))])

def request(payload, review, endpoint):
    raw=compact(payload)
    return dict(op="recognizedCreativeReview" if review else "recognizedCreativePlan",
        sourceUnderstandingEnvelope=dict(version=1,payloadJson=raw,sha256=hashlib.sha256(raw.encode()).hexdigest()),
        plannerRoute=dict(version=1,kind="api",endpoint=endpoint,model=MODEL),
        connection=dict(kind="api",endpoint=endpoint,model=MODEL,sessionId=REVIEW if review else PLAN))

def main():
    parser=argparse.ArgumentParser();parser.add_argument("helper");args=parser.parse_args()
    observed=[];reply=[b""]
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def do_POST(self):
            raw=self.rfile.read(int(self.headers["Content-Length"]));observed.append(json.loads(raw))
            self.send_response(200);self.send_header("Content-Type","application/json");self.end_headers();self.wfile.write(reply[0])
    server=ThreadingHTTPServer(("127.0.0.1",0),Handler)
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    endpoint=f"http://127.0.0.1:{server.server_port}/v1"
    env={k:v for k,v in os.environ.items() if not k.startswith("ANTCUT_")}
    def invoke(raw,on):
        e=dict(env)
        if on:e["ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE"]="1"
        before=len(observed)
        p=subprocess.run([args.helper],input=raw.encode(),stdout=subprocess.PIPE,stderr=subprocess.PIPE,env=e,timeout=25,check=True)
        return json.loads(p.stdout),len(observed)-before
    try:
        for review,payload in enumerate(payloads()):
            req=request(payload,bool(review),endpoint)
            response=answer(bool(review))
            reply[0]=compact(wrapper(compact(response))).encode()
            result,posts=invoke(compact(req),False)
            assert "error" in result and posts==0
            result,posts=invoke(compact(req),True)
            assert result["review" if review else "candidate"]==response and posts==1
            outbound=observed[-1]
            assert outbound["stream"] is False
            assert json.loads(outbound["messages"][-1]["content"])==payload
            if review:
                assert len(outbound["messages"]) == 2
                assert outbound["messages"][0] == {"role": "system", "content": REVIEW_SYSTEM}
                assert outbound["messages"][1]["role"] == "user"
                # Assert actual emitted HTTP bytes parsed by the loopback
                # endpoint; never regenerate a system instruction in the fixture.
            # Raw stdin duplicate key and wrong session binding must not POST.
            bad=compact(req)[:-1]+',"op":'+json.dumps(req["op"])+"}"
            assert invoke(bad,True)[1]==0
            bad=copy.deepcopy(req);bad["connection"]["sessionId"]=PLAN if review else REVIEW
            assert invoke(compact(bad),True)[1]==0
            # Whole wrapper and inner payload rejects; exactly one request.
            variants=[]
            raw=compact(wrapper(compact(response)))
            variants.append(raw[:-1]+',"choices":[]}')
            extra=wrapper(compact(response));extra["choices"][0]["message"]["tool_calls"]=[]
            variants.append(compact(extra))
            extra=wrapper(compact(response));extra["choices"].append(extra["choices"][0]);variants.append(compact(extra))
            extra=wrapper(compact(response));extra["object"]="chat.completion.chunk";variants.append(compact(extra))
            extra=wrapper(compact(response));extra["model"]="wrong-model";variants.append(compact(extra))
            extra=copy.deepcopy(response);extra["review" if review else "dispatch"]=PLAN if review else REVIEW
            variants.append(compact(wrapper(compact(extra))))
            variants.append(compact(wrapper(compact(response)+"\n{}")))
            variants.append(compact(wrapper(compact(response)[:-1]+',"version":1}')))
            for bad in variants:
                reply[0]=bad.encode()
                result,posts=invoke(compact(req),True)
                assert "error" in result and posts==1,(review,bad,result,posts)
        print("independent semantic helper controls passed")
    finally:
        server.shutdown();server.server_close()
if __name__=="__main__": main()
