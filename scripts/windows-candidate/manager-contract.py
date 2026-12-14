"""Synthetic, offline contract for the reviewed Windows management handler and parity baseline."""
import json
import subprocess
import sys
from copy import deepcopy
from pathlib import Path
import argparse


def run(exe):
    base = {"op":"plan","connection":{"kind":"local"},"selectedClipId":"v",
            "project":{"id":"p","clips":[{"id":"v","track":"video","startMs":0,"durationMs":1500,
                        "inMs":0,"assetId":"s"}],"assets":[{"id":"s","kind":"video","hasAudio":True}]},
            "library":{"projects":[{"id":"p","name":"春天"}],"trashedProjects":[{"id":"t","name":"冬日"}]}}
    cmd=lambda typ,pid:[{"type":typ,"projectId":pid}]
    cases=[]
    def case(prompt, want, mutate=None):
        request=deepcopy(base); request["prompt"]=prompt
        if mutate: mutate(request)
        cases.append((prompt,request,want))
    for noun in ("当前项目","当前草稿","这个项目","这个草稿","本项目"):
        for action in ("移至","移到","移入","移动到"):
            case("请把"+noun+action+"最近删除！",cmd("trashProject","p"))
    for name in ("冬日","项目冬日","草稿冬日","「冬日」","“冬日”","《冬日》"):
        case("从最近删除恢复"+name,cmd("restoreProject","t"))
    for prompt in ("从最近删除恢复雨天","从最近删除恢复冬日之外","如何把当前项目移至最近删除？",
                   "不要把当前项目移至最近删除","把当前项目移至最近删除，然后删除第3个视频",
                   "永久删除当前项目","彻底删除当前项目","清空最近删除","不要恢复项目冬日",
                   "从最近删除恢复冬日并导出视频","从最近删除恢复冬日，然后删除视频"):
        case(prompt,[])
    case("从最近删除恢复冬日",[],lambda r:r["library"]["trashedProjects"].append({"id":"x","name":"冬日"}))
    case("从最近删除恢复项目冬日",[],lambda r:r["library"]["trashedProjects"].append({"id":"x","name":"项目冬日"}))
    case("把当前项目移至最近删除",[],lambda r:r["project"].pop("id"))
    case("把当前项目移至最近删除",[],lambda r:r["library"]["trashedProjects"].append({"id":"p","name":"春天"}))
    case("从最近删除恢复冬日",[],lambda r:r["library"]["projects"].append({"id":"t","name":"另一个"}))
    case("从最近删除恢复冬日",[],lambda r:r["library"]["trashedProjects"].append({"id":"t","name":"另一个"}))
    for prompt, request, want in cases:
        result=subprocess.run([exe],input=json.dumps(request,ensure_ascii=False).encode("utf-8"),
                              stdout=subprocess.PIPE,check=True,timeout=12)
        got=json.loads(result.stdout)
        if got.get("commands")!=want or got.get("usage",{}).get("remoteRequests")!=0:
            raise RuntimeError(f"{prompt}: expected {want}; observed {got.get('commands')}")
    print(json.dumps({"fixedPrerecordedRequests":len(cases),"providerRequests":0,"allMatched":True}))


if __name__=="__main__":
    parser=argparse.ArgumentParser();parser.add_argument("executable",type=Path)
    run(parser.parse_args().executable)
