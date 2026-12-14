"""Independent actual helper stable-identity egress control, synthetic local only.
No host authority or actual native writes are inferred from this wire test.
"""
import argparse,copy,os
from pathlib import Path
from provider_completion_protocol import BASE,completion,execute

FLAG="ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE"
RAW="4a241674-0b7e-496e-88e8-5fd97d189d61"
DIGEST="af"*32
def run(helper,kind):
    safe=copy.deepcopy(BASE["project"])
    safe["id"]="P1"
    safe["assets"][0]["id"]="A1"
    safe["clips"][0]["id"]="C1"
    safe["clips"][0]["assetId"]="A1"
    baseline=copy.deepcopy(safe);baseline["id"]=RAW
    # Confirm the actual preexisting helper accepted the old synthetic stable
    # ID before enabling the reject-only experiment. No outside destination.
    old=os.environ.get(FLAG)
    try:
        os.environ[FLAG]="0"
        result,seen=execute(helper,kind,[completion("passed",[])],extra={"project":baseline})
        assert len(seen)==1 and seen[0]["input"]["project"]["id"]==RAW,"actual old raw control not reproduced"
        os.environ[FLAG]="1"
        for name,extra in [
            ("current UUID",{"project":baseline}),
            ("nested UUID",{"project":dict(safe,clips=[dict(safe["clips"][0],text="当前说明"+RAW)])}),
            ("foreign hash",{"project":safe,"technicalReview":{"pictureContinuous":True,"note":DIGEST}}),
            ("stable key",{"project":safe,"technicalReview":{"pictureContinuous":True,RAW:"fixture"}}),
        ]:
            result,seen=execute(helper,kind,[completion("passed",[])],extra=extra)
            assert len(seen)==0 and isinstance(result.get("error"),str) and result["error"],(name,result,seen)
            print(name,"zero model POST")
        result,seen=execute(helper,kind,[completion("passed",[])],extra={"project":safe})
        assert len(seen)==1 and seen[0]["input"]["project"]["id"]=="P1","valid aliased verification blocked"
        assert not result.get("error"),result
        print("actual helper final boundary: one old synthetic raw control, four strict zero-POST rejects, one legal alias")
    finally:
        if old is None:os.environ.pop(FLAG,None)
        else:os.environ[FLAG]=old
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--helper",required=True);p.add_argument("--kind",choices=["swift","windows"],required=True)
    a=p.parse_args();run(Path(a.helper).resolve(),a.kind)
