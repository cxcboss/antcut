"""Mac native helper: only typed project actions or no-op, never edits to selected media."""
import json, subprocess, sys
p={"id":"p","clips":[{"id":"clip","track":"video","durationMs":1500,"startMs":0,"assetId":"source"}],
   "assets":[{"id":"source","kind":"video","hasAudio":True}]}
ctx={"op":"plan","selectedClipId":"clip","project":p,"connection":{"kind":"local"},
     "library":{"projects":[{"id":"p","name":"春天"}],"trashedProjects":[{"id":"t","name":"冬日"}]}}
cases=[("把当前项目移至最近删除",[{"type":"trashProject","projectId":"p"}]),
       ("从最近删除恢复冬日",[{"type":"restoreProject","projectId":"t"}]),
       ("从最近删除恢复项目冬日",[{"type":"restoreProject","projectId":"t"}]),
       ("从最近删除恢复雨天",[]),("从最近删除恢复冬日之外",[]),
       ("把当前项目移至最近删除，然后删除第三个视频",[])]
proof=[]
for prompt,expected in cases:
    got=json.loads(subprocess.run([sys.argv[1]],input=json.dumps(dict(ctx,prompt=prompt)).encode(),
                    capture_output=True,check=True,timeout=15).stdout).get("commands")
    assert got==expected,(prompt,expected,got)
    proof.append({"prompt":prompt,"expected":expected,"observed":got})
for dup in ({"id":"u","name":"冬日"},{"id":"u","name":"项目冬日"}):
    records=ctx["library"]["trashedProjects"]+[dup]
    duplicate_request=dict(ctx,library=dict(ctx["library"],trashedProjects=records),prompt="从最近删除恢复项目冬日")
    got=json.loads(subprocess.run([sys.argv[1]],input=json.dumps(duplicate_request).encode(),
                    capture_output=True,check=True,timeout=15).stdout).get("commands")
    assert got==[],(dup,got)
    proof.append({"scenario":"duplicate name or project-title alias","names":[r["name"] for r in records],"observed":got})
print(json.dumps(proof,ensure_ascii=False,indent=2))
