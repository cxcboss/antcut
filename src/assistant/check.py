"""Build and exercise the native worker against real media and loopback model fixtures."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
import json
import os
import shutil
import subprocess
import sys
import time
import tempfile
import wave

SRC = Path(__file__).resolve().parent
sys.path.insert(0, str(SRC.parents[1] / "tests"))
from provider_envelope_fixture import seal_fixture


def check(folder, sample):
    folder = Path(folder)
    exe = folder / "AntAssistant"
    # Explicit prebuilt helper permits identical v0.8.8 / pilot behavioral checks.
    # No flags or assertions are removed in prebuilt mode.
    prebuilt = os.environ.get("ANT_TEST_BUILT_ASSISTANT")
    if prebuilt:
        shutil.copy2(prebuilt, exe)
    else:
        subprocess.run(["swiftc", "-suppress-warnings", "-swift-version", "5", "-O",
                        *sorted(SRC.glob("*.swift")), "-o", exe], check=True)

    def run(op, **kwargs):
        if op=="speak":
            kwargs.setdefault("cacheDir", str(folder))
            kwargs.setdefault("style", {"voicePreset": "system"})
        request={"op":op, **kwargs}
        if op=="plan" and kwargs.get("connection",{}).get("kind") not in (None,"","local"):
            request=seal_fixture(request)
        output = subprocess.check_output([exe], input=json.dumps(request, ensure_ascii=False).encode(), timeout=180)
        return json.loads(output)

    video = folder / "silent.mp4"
    args = ["-ss", "2","-i", sample] if sample else ["-f", "lavfi", "-i", "color=blue:s=240x320:d=6"]
    subprocess.run(["ffmpeg", "-loglevel", "error", *args, "-t", "8", "-vf",
                    "scale=360:-2", "-an", "-c:v", "libx264", video], check=True)
    first = run("analyze", path=str(video), cacheDir=str(folder))
    assert first["cached"] is False and first["analysis"]["segments"], first
    moved = folder / "copy.mp4"
    shutil.copyfile(video, moved)
    cached = run("analyze", path=str(moved), cacheDir=str(folder))
    assert cached["cached"] and cached["analysis"]["fileName"] == "copy.mp4" and cached["analysis"]["title"]==first["analysis"]["title"]
    kept = [{"startMs": 240, "endMs": 910}, {"startMs": 1710, "endMs": 2090}]
    trimmed = run("analyze", path=str(video), cacheDir=str(folder), sourceRanges=kept)
    assert trimmed["cached"] is False and trimmed["analysis"]["sha256"] != first["analysis"]["sha256"], trimmed
    trims = trimmed["analysis"]["segments"]
    assert len(trims) == 2 and all(any(
        r["startMs"] <= seg["startMs"] <= seg["sampleMs"] < seg["endMs"] <= r["endMs"]
        for r in kept) for seg in trims), trims
    assert run("analyze", path=str(video), cacheDir=str(folder), sourceRanges=kept)["cached"]
    analysis = [{"assetId": "a", "analysis": first["analysis"]}]
    project = {"clips": [{"id":"clip1", "assetId":"a", "track":"video",
                          "inMs":1000, "startMs":1500, "durationMs":4500}]}
    planned = run("plan", prompt="生成解说和字幕", project=project, analysis=analysis)
    lines = run("plan",prompt="开头旁白说「开始测试」，后半段旁白说「继续送件」。",project=project)["commands"]
    assert [(c["startMs"],c["text"]) for c in lines]==[(1500,"开始测试"),(3750,"继续送件")]
    commands = planned["commands"]
    if not sample:
        assert not commands, commands
        commands = run("plan",prompt="旁白和字幕，旁白为「请把苹果放进篮子里」",project=project,playheadMs=1500)["commands"]
    assert commands and all(c["type"] == "narrate" and c["caption"] for c in commands)
    assert 1500 <= commands[0]["startMs"] < 6000
    wav = folder / "spoken.wav"
    # Pin the speaking rate so the line fits the slot on the supported system voice.
    # The same recording and its matching transcript are used for voice learning below.
    speech = run("speak", text=commands[0]["text"], output=str(wav), durationMs=1600, rateWPM=235)
    with wave.open(str(wav)) as stream:
        assert stream.getframerate() == 48000 and 0 < speech["durationMs"] <= 1600, speech
        assert abs(1000 * stream.getnframes() / stream.getframerate() - speech["durationMs"]) <= 1
        assert max(stream.readframes(stream.getnframes())) > 0
    repeat=run("speak",text=commands[0]["text"],output=str(folder/"reused.wav"),durationMs=1600,rateWPM=235)
    assert repeat["cached"] and (folder/"reused.wav").read_bytes()==wav.read_bytes()
    note = folder / "sample.txt"
    note.write_text("慢慢走。再看看。", encoding="utf-8")
    assert "云端" in run("learn", path=str(note), cacheDir=str(folder), dimensions=["writing"])["error"]
    second = folder / "another.txt"
    second.write_text("镜头沿着街边的蓝色栏杆慢慢移动。", encoding="utf-8")
    assert run("plan", prompt="在第 3 秒分割", project=project)["commands"][0]["atMs"] == 3000
    assert run("plan", prompt="第一段音量调到 35%", project=project)["commands"][0]["volume"] == 0.35
    assert run("plan", prompt="把软件切换为深色模式")["commands"] == [{"type": "setAppearance", "mode": "dark"}]
    assert run("plan", prompt="外观改为跟随系统")["commands"] == [{"type": "setAppearance", "mode": "system"}]
    assert run("plan",prompt="把选段变黑白",project=project,selectedClipId="clip1")["commands"][0]["preset"]=="mono"
    assert run("plan",prompt="开头淡入1秒",project=project,playheadMs=2200)["commands"][0]["fadeInMs"]==1000
    guide_queue = [{"type":"narrate","text":"甲","startMs":3000,"durationMs":1200},
                   {"type":"narrate","text":"乙","startMs":5000,"durationMs":1400},
                   {"type":"export"}]
    revised=run("plan",prompt="调整",isSteering=True,remainingCommands=guide_queue,
                guidance=["剩下的语速快一点","最后一句语速慢一点","最后一句改为“谢谢观看”"])["commands"]
    assert [c["rateWPM"] for c in revised[:2]] == [235,145] and revised[1]["text"]=="谢谢观看"
    captions=run("plan",prompt="调整",isSteering=True,remainingCommands=revised,guidance=["剩下只加字幕"])["commands"]
    assert [c["type"] for c in captions] == ["subtitle","subtitle","export"]
    assert run("plan",prompt="新建项目「春天」")["commands"][0]=={"type":"newProject","name":"春天"}
    assert run("plan",prompt="撤销整轮",remainingCommands=[])["commands"][0]["type"]=="undoRound"
    assert run("plan",prompt="打开春天",library={"projects":[{"id":"p","name":"春天"}]})["commands"][0]["projectId"]=="p"
    wav.with_suffix(".txt").write_text(commands[0]["text"],encoding="utf-8")
    reference=run("learn",path=str(wav),cacheDir=str(folder),dimensions=["voice"])["style"]
    assert reference["features"]["voiceProfile"]["pitchHz"]>70
    assert reference["voicePreset"] == "reference"
    adapted=run("speak",text="继续看看。",output=str(folder/"adapted.wav"),style={**reference, "voicePreset":"system"})
    assert "参考调整" in adapted["source"]
    print("声学参考",reference["voice"],adapted["source"])
    print("画面证据", first["analysis"]["segments"][0]["description"])
    print("配音", commands[0]["text"], speech["durationMs"], "ms")

    # Official CLI protocol fixtures exercise the same worker entry points as the GUI.
    cli=folder/"configured-official-cli"
    cli.write_text("""#!/usr/bin/env python3
import json,os,pathlib,re,sys,time
args=sys.argv[1:]
if args==['login','status']:
    sys.exit(0)
assert '--ignore-user-config' in args and 'shell_tool' in args and 'read-only' in args
assert '--ignore-rules' not in args and args[-2:]==['--','-']
assert 'agents.enabled=false' in args and any('excluded_tool_namespaces' in v for v in args)
assert str(pathlib.Path(__file__).parent) in os.environ['PATH'].split(':')
assert 'CODEX_API_KEY' not in os.environ and 'OPENAI_API_KEY' not in os.environ
body=sys.stdin.read()
model=args[args.index('-m')+1] if '-m' in args else ''
if 'wait-for-cancel' in body:
    pathlib.Path(__file__).with_suffix('.pid').write_text(str(os.getpid()))
    time.sleep(90)
elif model=='unavailable':
    print(json.dumps({'type':'turn.failed','error':{'message':'model_not_found'}}))
    sys.exit(1)
else:
    if re.fullmatch('[0-9A-F]{8}',body):
        reply={'probe':'wrong' if model=='wrong-probe' else body}
    else:
        reply={'reply':'规范回包','commands':[]}
    if model=='tool-event':
        print(json.dumps({'type':'item.started','item':{'type':'command_execution'}}))
    if model=='stream-only':
        print(json.dumps({'type':'item.completed','item':{'type':'agent_message','text':json.dumps(reply)}}))
    else:
        pathlib.Path(args[args.index('-o')+1]).write_text(json.dumps(reply))
    print(json.dumps({'type':'turn.completed','usage':{'input_tokens':23,'output_tokens':5,'cached_input_tokens':8}}))
""")
    cli.chmod(0o700)
    cli_connection={"kind":"codex","cliPath":str(cli)}
    runtime=run("codexRuntime",connection=cli_connection)
    assert runtime["cliPath"]==str(cli) and str(folder) in runtime["searchPath"].split(":")
    codex=run("plan",prompt="dry protocol",connection=cli_connection)
    assert codex["usage"]["cached"]==8 and codex["reply"]=="规范回包"
    assert run("test",connection=cli_connection)["usage"]["output"]==5
    assert "校验码" in run("test",connection=dict(cli_connection,model="wrong-probe"))["error"]
    assert "模型" in run("plan",connection=dict(cli_connection,model="unavailable"))["error"]
    assert "运行时工具" in run("plan",connection=dict(cli_connection,model="tool-event"))["error"]
    streamed=run("plan",connection=dict(cli_connection,model="stream-only"))
    assert streamed["reply"]=="规范回包" and streamed["usage"]["model"]=="stream-only"
    pending=subprocess.Popen([exe],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    pending.stdin.write(json.dumps(seal_fixture({"op":"plan","prompt":"wait-for-cancel","connection":{"kind":"codex","cliPath":str(cli)}})).encode())
    pending.stdin.close()
    child_id=cli.with_suffix(".pid")
    for _ in range(100):
        if child_id.exists():break
        time.sleep(0.05)
    assert child_id.exists()
    pending.kill();pending.wait(timeout=5)
    pid=int(child_id.read_text())
    for _ in range(100):
        try: os.kill(pid,0)
        except ProcessLookupError: break
        time.sleep(0.05)
    else: raise AssertionError("取消后运行时子进程仍然存在")
    subprocess.run([sys.executable, SRC.parents[1] / "tests/codex_plan_cache.py", exe], check=True)
    class Fixture(BaseHTTPRequestHandler):
        def log_message(self, *args): pass

        def do_POST(self):
            raw = self.rfile.read(int(self.headers["Content-Length"]))
            if self.path == "/v1/tts":
                assert self.headers["Content-Type"]=="application/msgpack"
                assert raw.startswith(bytes([0x83])) and b"RIFF" in raw and b"references" in raw
                self.send_response(200)
                self.end_headers()
                self.wfile.write(wav.read_bytes())
                return
            body = json.loads(raw)
            if self.path=="/api/chat":
                assert body["think"] is False and body["stream"] is False
                if "images" in body["messages"][0]:
                    assert body["format"]["properties"]["descriptions"]["maxItems"]==1
                    output={"descriptions":["回环视觉测试"]}
                else:
                    output={key:"视觉测试" for key in body["format"]["required"]}
                result={"message":{"content":json.dumps(output)},"prompt_eval_count":19,"eval_count":5}
                self.send_response(200); self.end_headers(); self.wfile.write(json.dumps(result).encode()); return
            bad = "bad-plan" in json.dumps(body)
            commands = [{"type":"shell","command":"echo forbidden"}] if bad else [
                {"type":"rename","name":"模型测试"}]
            if body.get("model")=="protected-fixture":
                request=json.loads(body["messages"][1]["content"])
                commands=[request["project"]["fixtureCommand"]]
            answer = json.dumps({"reply":"模型响应","commands":commands}, ensure_ascii=False)
            if self.path in ("/v1/chat/completions", "/v1/chat/completions?api-version=fixture"):
                assert self.headers.get("Authorization") == (None if body["model"]=="qwen3-vl:2b" else "Bearer test-key")
                if body.get("model") == "study-text":
                    reference = json.loads(body["messages"][1]["content"])
                    assert reference["dimensions"] == ["writing"] and reference["referenceText"]
                    answer = json.dumps({"summary":"文案学习", "writingRules":["沿动作推进"]})
                if isinstance(body["messages"][1]["content"],list):
                    parts=body["messages"][1]["content"][1:]
                    assert parts and parts[0]["image_url"]["url"].startswith("data:image/jpeg;base64,")
                    answer="```json\n"+json.dumps({"descriptions":["回环视觉测试"]*len(parts)})+"\n```"
                result = {"choices":[{"message":{"content":answer}}],
                          "usage":{"prompt_tokens":12,"completion_tokens":7,"prompt_cache_hit_tokens":3}}
            else:
                assert self.path == "/v1beta/models/test:generateContent"
                assert self.headers["x-goog-api-key"] == "test-key"
                result = {"candidates":[{"content":{"parts":[{"text":answer}]}}],
                          "usageMetadata":{"promptTokenCount":12,"candidatesTokenCount":7,"cachedContentTokenCount":3}}
            response = json.dumps(result).encode()
            self.send_response(200)
            self.send_header("Content-Length",str(len(response)))
            self.end_headers()
            self.wfile.write(response)

    server = ThreadingHTTPServer(("127.0.0.1",0),Fixture)
    thread = Thread(target=server.serve_forever,daemon=True)
    thread.start()
    try:
        route = {"kind":"api", "model":"study-text", "apiKey":"test-key", "endpoint":f"http://127.0.0.1:{server.server_port}/v1"}
        learned = run("learn",paths=[str(note),str(second)],cacheDir=str(folder),dimensions=["writing"],connection=route)
        assert learned["style"]["writing"] == "沿动作推进" and len(learned["style"]["features"]["references"]) == 2
        assert learned["usage"]["remoteRequests"] == 2
        for kind, path in [("api","v1"),("gemini","v1beta")]:
            connection = {"kind":kind,"endpoint":f"http://127.0.0.1:{server.server_port}/{path}",
                          "model":"test","apiKey":"test-key"}
            remote = run("plan", prompt="rename",project=project,connection=connection)
            assert remote["commands"][0]["name"] == "模型测试"
            assert [remote["usage"][k] for k in ("input","output","cached")] == [12,7,3]
            assert "error" in run("plan",prompt="bad-plan",connection=connection)
        for endpoint in ("v1?api-version=fixture", "v1/chat/completions?api-version=fixture"):
            connection = {"kind": "api", "endpoint": f"http://127.0.0.1:{server.server_port}/{endpoint}",
                          "model": "test", "apiKey": "test-key"}
            assert run("plan", prompt="rename", project=project, connection=connection)["commands"][0]["name"] == "模型测试"
        actions=[
            ("给所选片段生成预览代理",{"type":"makeProxy","assetId":"a"}),
            ("将选段重新关联到附件",{"type":"relinkAsset","assetId":"a","path":str(video)}),
            ("把当前项目移至最近删除",{"type":"trashProject","projectId":"active"}),
            ("从最近删除恢复冬日",{"type":"restoreProject","projectId":"old"})]
        ctx=dict(library={"projects":[{"id":"active","name":"春天"}],"trashedProjects":[{"id":"old","name":"冬日"}]},
                 attachments=[{"path":str(video)}],selectedClipId="clip1")
        conn=dict(kind="api",model="protected-fixture",endpoint=f"http://127.0.0.1:{server.server_port}/v1",apiKey="test-key")
        sound_prompt = "把选中音频换成低沉，加延迟回声和房间混响"
        sound_cmd = {"type":"setAudioEffects", "clipId":"sound", "audioTimbre":"deep", "audioEffects":["phone","echo","room"]}
        sound_project = {"clips":[{"id":"sound","track":"audio","assetId":"music","audioEffects":["phone"]}],
                         "assets":[{"id":"music","kind":"audio","hasAudio":True}], "fixtureCommand": sound_cmd}
        for config in ({}, {"connection": conn}):
            assert run("plan", prompt=sound_prompt, project=sound_project, selectedClipId="sound", **config)["commands"] == [sound_cmd]
        for invalid in ({"audioEffects":["unknown"]}, {"audioEffects":"echo"}, {"audioTimbre":"bad"}, {}):
            pr = dict(sound_project, fixtureCommand={"type":"setAudioEffects","clipId":"sound",**invalid})
            assert "error" in run("plan", prompt=sound_prompt, project=pr, connection=conn)
        directory_context=dict(ctx,attachments=[],library={"sources":[{"path":str(folder),"explicitDirectory":True}]})
        relink="重新定位到"+str(video)
        assert run("plan",prompt=relink,project=project,**directory_context)["commands"]==[actions[1][1]]
        directory_context["library"]["sources"][0]["explicitDirectory"]=False
        assert not run("plan",prompt=relink,project=project,**directory_context)["commands"]
        for prompt,cmd in actions:
            pr=dict(project,id="active",fixtureCommand=cmd)
            assert run("plan",prompt=prompt,project=pr,**ctx)["commands"]==[cmd]
            assert run("plan",prompt=prompt,project=pr,connection=conn,**ctx)["commands"]==[cmd]
            invalid=dict(ctx,selectedClipId="",attachments=[])
            assert "error" in run("plan",prompt="显示项目",project=pr,connection=conn,**invalid)
        connection={"kind":"api","endpoint":f"http://127.0.0.1:{server.server_port}/v1",
                    "apiKey":"test-key","model":"vision-fixture","vision":True}
        visual=run("analyze",path=str(video),cacheDir=str(folder),connection=connection)
        assert not visual.get("error"), visual
        assert visual["analysis"]["segments"][0]["description"] == "回环视觉测试"
        assert run("analyze",path=str(video),cacheDir=str(folder),connection=connection)["cached"]
        local_connection={"kind":"local","vision":True,"visionEndpoint":connection["endpoint"],"visionModel":"qwen3-vl:2b"}
        local_vlm=run("analyze",path=str(video),cacheDir=str(folder),connection=local_connection)
        for record in (folder/"vision-cloud").glob("*.json"):
            if "qwen3-vl:2b" in json.loads(record.read_text()).get("source",""):
                record.unlink()
        resumed=run("analyze",path=str(video),cacheDir=str(folder),connection=local_connection)
        assert resumed["usage"]["cachedFrames"]>0 and "output" not in resumed["usage"]
        edits=run("plan",prompt="生成解说",cacheDir=str(folder),project=project,connection=local_connection,analysis=[{"assetId":"a","analysis":local_vlm["analysis"]}])
        assert edits["usage"]["provider"]=="local" and edits["commands"][0]["text"]=="视觉测试。"
        fish=run("speak",connection={"kind":"fish","endpoint":f"http://127.0.0.1:{server.server_port}"},
                 style=reference,text="语音测试",output=str(folder/"fish.wav"))
        assert fish["source"]=="Fish Audio 参考音色" and fish["durationMs"]>0
    finally:
        server.shutdown()
        server.server_close()
    print("跨文件内容缓存、参考追加、剪辑指令、兼容 API 与 Gemini 回环协议均通过。")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="ant-assistant-test-") as folder:
        check(folder, sys.argv[1] if len(sys.argv)>1 else None)
