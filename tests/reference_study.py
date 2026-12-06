"""Check a built assistant's style learning with synthetic media and a loopback API."""

import base64
from array import array
import hashlib
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import math
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread
import wave


def long_sample(folder):
    audio = folder / "long.wav"
    hz = 16000
    seconds = 240
    signal = array("h", [0]) * (hz * seconds)
    for i in range(12):
        center = (10 + i * 20) * hz
        frequency = 250 + 50 * i
        signal[center - hz // 2:center + hz // 2] = array(
            "h", (int(9000 * math.sin(2 * math.pi * frequency * n / hz)) for n in range(hz)))
    with wave.open(str(audio), "wb") as dest:
        dest.setparams((1, 2, hz, 0, "NONE", ""))
        dest.writeframes(signal.tobytes())
    video = folder / "long.mp4"
    subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=blue:s=96x64:r=5:d=240",
        "-i", str(audio), "-c:v", "libx264", "-c:a", "aac", str(video),
    ], check=True)
    model = folder / "fake-whisper.bin"
    model.touch()
    cli = folder / "whisper-cli"
    cli.write_text("#!" + sys.executable + "\n" + r'''
import array
import json
import os
from pathlib import Path
import sys
import wave

def argument(flag):
    return sys.argv[sys.argv.index(flag) + 1]

with wave.open(argument('-f'), 'rb') as source:
    hz = source.getframerate()
    samples = array.array('h', source.readframes(source.getnframes()))
active = [i for i, sample in enumerate(samples) if abs(sample) > 2500]
transcription = []
hint = -1
if active:
    start = active[0]
    stop = start + hz // 2
    frequency = 2 * sum(a <= 0 < b for a, b in zip(samples[start:stop - 1], samples[start + 1:stop]))
    hint = round((frequency - 250) / 50)
    transcription.append({'offsets': {'from': start * 1000 // hz, 'to': (start + hz) * 1000 // hz},
                          'text': '(upbeat music)' if hint == 11 else f'Tone {hint}'})
with Path(os.environ['ANT_TEST_WHISPER_LOG']).open('a') as log:
    log.write(f'{hint} {len(samples) * 1000 // hz}\n')
if hint == 5 and Path(os.environ['ANT_TEST_FAIL_WINDOW']).exists():
    sys.exit(2)
Path(argument('-of') + '.json').write_text(json.dumps({'transcription': transcription}))
''', encoding="utf-8")
    cli.chmod(0o700)
    old = folder / "reference-v3" / hashlib.sha256(video.read_bytes()).hexdigest()
    old.mkdir(parents=True)
    (old / "timed-transcript-v1.json").write_text(json.dumps({"cues": [
        {"startMs": 9600, "endMs": 10400, "text": "Old unrelated cue"}]}))
    return video, dict(os.environ, PATH=str(folder) + os.pathsep + os.environ["PATH"],
                       ANT_WHISPER_CLI=str(cli), ANT_WHISPER_MODEL=str(model),
                       ANT_TEST_WHISPER_LOG=str(folder / "windows.log"), ANT_TEST_FAIL_WINDOW=str(folder / "fail-on-purpose"))


def check(executables, folder):
    video = folder / "samples.mp4"
    subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=red:s=320x240:r=25:d=3",
        "-f", "lavfi", "-i", "color=green:s=320x240:r=25:d=3",
        "-filter_complex", "[0:v][1:v]concat=n=2:v=1:a=0[out]", "-map", "[out]",
        "-c:v", "libx264", "-pix_fmt", "yuv420p", str(video),
    ], check=True)
    video.with_suffix(".srt").write_text(
        "1\n00:00:00,020 --> 00:00:02,900\n先观察这片红色。\n\n"
        "2\n00:00:03,050 --> 00:00:05,900\n啪，颜色变成绿色了。\n", encoding="utf-8",
    )
    long_video, long_env = long_sample(folder)

    class Fixture(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            packet = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            content = packet["messages"][1]["content"]
            if isinstance(content, list):
                payload = json.loads(content[0]["text"])
                frames = payload["frames"]
                assert len(frames) == len(content) - 1 and str(video) not in content[0]["text"]
                for part in content[1:]:
                    assert base64.b64decode(part["image_url"]["url"].split(",", 1)[1]).startswith(b"\xff\xd8")
                if packet["model"] == "fixture-study":
                    assert any("红色" in cue["text"] for frame in frames for cue in frame["spokenCues"])
                    assert any("绿色" in cue["text"] for frame in frames for cue in frame["spokenCues"])
                elif packet["model"] == "fixture-scoped":
                    assert all(3900 <= frame["atMs"] < 5400 for frame in frames)
                answer = {"summary": "先引导观察，再配合画面变化", "writingRules": ["动作出现后再解说"],
                          "editingRules": ["保留颜色变化瞬间"], "voiceName": "轻快观察",
                          "examples": [{"frame": 0, "scene": "色块", "line": "编造的台词",
                                        "reason": "先设观察目标", "edit": "保留揭晓"}]}
                if packet["model"].startswith("fixture-long"):
                    answer["examples"] = [{"frame": frame["frame"], "scene": "色块", "reason": "观察"}
                                          for frame in frames]
            else:
                assert packet["model"] == "fixture-plan"
                style = json.loads(content)["style"]
                assert style["referenceStudy"]["editingRules"] == ["保留颜色变化瞬间"]
                answer = {"reply": "先观察当前素材再决定切点。", "commands": []}
            response = json.dumps({"choices": [{"message": {"content": json.dumps(answer)}}],
                                   "usage": {"prompt_tokens": 15, "completion_tokens": 8}}).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(response)))
            self.end_headers()
            self.wfile.write(response)

    def run(executable, env=None, **payload):
        result = subprocess.run([executable], input=json.dumps(payload).encode(), capture_output=True,
                                timeout=60, check=True, env=env)
        output = json.loads(result.stdout)
        assert not output.get("error"), output.get("error")
        return output

    with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        route = {"kind": "api", "endpoint": f"http://127.0.0.1:{server.server_port}/v1", "vision": True}
        learning = {"op": "learn", "path": str(video), "paths": [str(video)], "cacheDir": str(folder),
                    "dimensions": ["scene", "writing"], "requireOnlineStudy": True,
                    "style": {"writing": "长句，参考片平均每句约 76 字。"}}
        try:
            for executable in executables:
                result = run(executable, **learning, connection=dict(route, model="fixture-study"))
                style = result["style"]
                profile = style["referenceStudy"]
                refs = [ref for ref in style.get("features", {}).get("references", []) if ref.get("sentences")]
                if refs:
                    average = sum(ref["characters"] for ref in refs) // sum(ref["sentences"] for ref in refs)
                    assert f"每句约 {average} 字" in style["writing"], style["writing"]
                assert profile["timedSpeech"] and profile["sampledFrames"] >= 2
                assert profile["speechSource"] == "timedSubtitle" and profile["matchedFrames"] >= 2
                assert profile["examples"][0]["line"] == "先观察这片红色。"
                assert profile["examples"][0]["reason"] == "先设观察目标"
                assert result["usage"]["remoteRequests"] == 1
                scoped = run(executable, **learning, connection=dict(route, model="fixture-scoped"),
                             sourceRangesByPath={str(video): [{"startMs": 3900, "endMs": 5400}]})
                assert 3900 <= scoped["style"]["referenceStudy"]["examples"][0]["atMs"] < 5400
                run(executable, op="plan", connection=dict(route, model="fixture-plan"),
                    prompt="按这个风格处理当前素材", project={"clips": [], "assets": []}, style=style)
                request = dict(learning, path=str(long_video), paths=[str(long_video)],
                               connection=dict(route, model="fixture-long"))
                # Without a transcript, a visual study may only claim evidence from its frames.
                # The old fake local Whisper must never supply captions to this cloud request.
                subtitle = long_video.with_suffix(".srt")
                subtitle.unlink(missing_ok=True)
                log = Path(long_env["ANT_TEST_WHISPER_LOG"])
                log.unlink(missing_ok=True)
                visual = run(executable, env=long_env, **request)["style"]["referenceStudy"]
                assert visual["sampledFrames"] == 12 and visual["matchedFrames"] == 0, visual
                assert not visual["timedSpeech"] and visual["speechSource"] != "localAsr", visual
                assert all(not row.get("line") for row in visual["examples"]), visual
                assert not log.exists(), "Cloud learning invoked local ASR"

                def stamp(ms):
                    return f"00:{ms // 60000:02}:{ms // 1000 % 60:02},{ms % 1000:03}"

                subtitle.write_text("\n\n".join(
                    f"{i + 1}\n{stamp(9500 + i * 20000)} --> {stamp(10500 + i * 20000)}\n" +
                    ("(upbeat music)" if i == 11 else f"Tone {i}") for i in range(12)), encoding="utf8")
                complete = run(executable, env=long_env, **request)["style"]["referenceStudy"]
                assert complete["matchedFrames"] == 11 and complete["sampledFrames"] == 12, complete
                assert complete["matchedExamples"] == 6 and complete["speechSource"] == "timedSubtitle", complete
                assert [item["line"] for item in complete["examples"]] == [f"Tone {i}" for i in range(6)], complete
                clipped = run(executable, env=long_env, **request, sourceRangesByPath={str(long_video): [
                    {"startMs": 189000, "endMs": 191000}, {"startMs": 29000, "endMs": 31000},
                ]})["style"]["referenceStudy"]
                assert clipped["matchedFrames"] == 2 and clipped["sampledFrames"] == 2, clipped
                assert [item["line"] for item in clipped["examples"]] == ["Tone 1", "Tone 9"], clipped
                assert not log.exists(), "Scoped cloud learning invoked local ASR"
                print(f"{Path(executable).name}: cloud visual/script evidence, scoped sampling and editor handoff passed")
        finally:
            server.shutdown()


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("Usage: python3 tests/reference_study.py path/to/AntAssistant [path/to/portable-worker]")
    with TemporaryDirectory(prefix="ant-reference-study-") as tmp:
        check([str(Path(path).resolve()) for path in sys.argv[1:]], Path(tmp))
