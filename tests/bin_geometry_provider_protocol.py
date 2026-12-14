"""Actual helper raw-envelope boundary, synthetic loopback only."""
import argparse
import copy
import json
import os
from pathlib import Path
import subprocess
import tempfile
from provider_completion_protocol import local_provider
from provider_envelope_fixture import seal_fixture

GEOMETRY={"width":180,"height":320,"fps":20,"fit":True}
SEG={"assetId":"A1","inMs":0,"durationMs":1600}
VALID={"reply":"主画面编排","commands":[{"type":"assembleVideo","segments":[SEG]}]}

def invoke(helper,reply,geometry=GEOMETRY,marker=True,raw_marker=None):
    project={"id":"synthetic","revision":1,"width":320,"height":180,"fps":25,"clips":[],
             "assets":[{"id":"A1","editRef":"A1","kind":"video","durationMs":2000}]}
    payload={"prompt":"制作一部小电影，尺寸180×320，不裁剪画面，帧率20fps","executionMode":"plan",
             "project":project,"requiresTimelineEdit":True,"sourceStudy":False,
             "editingTargets":{"draftOnly":True}}
    if marker: payload["editingTargets"]["outputGeometry"]=geometry
    raw=copy.deepcopy(payload)
    # Only the sealed projection supplies the geometry marker in actual host.
    raw["editingTargets"].pop("outputGeometry",None)
    if raw_marker is not None:raw["editingTargets"]["outputGeometry"]=raw_marker
    raw["op"]="plan"
    with tempfile.TemporaryDirectory(prefix="geometry-raw-") as d:
        with local_provider([reply,reply]) as (endpoint,seen,event):
            raw["connection"]={"kind":"api","model":"model-alpha","endpoint":endpoint}
            request=seal_fixture(raw,payload)
            env=dict(os.environ,HOME=d,TMPDIR=d,TMP=d,TEMP=d)
            p=subprocess.run([str(helper)],input=json.dumps(request,ensure_ascii=False).encode(),capture_output=True,env=env,timeout=35)
            assert p.returncode==0,(p.returncode,p.stderr)
            result=json.loads(p.stdout)
            return result,len(seen)

def changed(path,value):
    x=copy.deepcopy(VALID);current=x
    for key in path[:-1]:current=current[key]
    current[path[-1]]=value
    return x

def main():
    p=argparse.ArgumentParser();p.add_argument("--helper",type=Path,required=True);p.add_argument("--baseline-swift",action="store_true");a=p.parse_args()
    extra=changed(["commands",0,"geometry"],{"width":640,"height":480})
    result,n=invoke(a.helper,extra)
    if a.baseline_swift:
        assert n==1 and not result.get("error") and result.get("commands")==VALID["commands"] and not result.get("geometryRawVerified"),result
        print("BASELINE RED: actual raw command geometry silently removed before host; returned",json.dumps(result.get("commands"),ensure_ascii=False))
        return
    assert result.get("error") and not result.get("commands") and n==2,result
    result,n=invoke(a.helper,VALID)
    assert n==1 and result.get("geometryRawVerified") is True and result.get("commands")==VALID["commands"],result
    negatives=[
        changed(["geometryRawVerified"],True),
        changed(["other"],True),
        changed(["commands",0,"segments",0,"geometry"],GEOMETRY),
        changed(["commands",0,"segments",0,"volume"],1),
        changed(["commands",0,"segments",0,"durationMs"],True),
        changed(["commands"],[{"type":"resize","width":180,"height":320}]),
        changed(["commands"],[{"type":"framePicture","clipId":"C1","mode":"fit"}]),
        changed(["commands"],VALID["commands"]+[{"type":"resize","width":180,"height":320}]),
        changed(["managerLookups"],[{"type":"history"}]),
        changed(["completionCheck"],{"status":"passed"}),
    ]
    for i,case in enumerate(negatives):
        r,n=invoke(a.helper,case)
        assert r.get("error") and not r.get("commands") and not r.get("geometryRawVerified") and n==2,(i,n,r)
    for g in [None,{"width":181,"height":320,"fit":True},{"width":180,"height":320,"fit":False},
              dict(GEOMETRY,fps=True),dict(GEOMETRY,fps=20.5),dict(GEOMETRY,ratio="9:16")]:
        r,n=invoke(a.helper,VALID,geometry=g)
        assert r.get("error") and n==0,(g,n,r)
    r,n=invoke(a.helper,VALID,marker=False,raw_marker=GEOMETRY)
    assert r.get("error") and n==0,(n,r)
    r,n=invoke(a.helper,changed(["geometryRawVerified"],True),marker=False)
    assert not r.get("geometryRawVerified") and n==1,(n,r)
    print("PASS actual helper raw: positive one POST; 11 invalid envelopes bounded; 7 invalid host markers zero POST; ordinary response cannot spoof witness")

if __name__=="__main__":main()
