"""Exercise Windows style learning with cloud audio, music, mixed cloning, and failed batches."""
import base64
import json
import os
import subprocess
import sys
import wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Thread


def check(executable, folder):
    sound = folder / "example.wav"
    with wave.open(str(sound), "wb") as f:
        f.setparams((1, 2, 16000, 0, "NONE", ""))
        f.writeframes(b"\x00\x02\x00\xfe" * 24000)
    calls = []

    class Fixture(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            packet = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            model = packet["model"]
            content = packet["messages"][1]["content"]
            if isinstance(content, list):
                audio = content[1]["input_audio"]
                assert audio["format"] == "wav" and base64.b64decode(audio["data"])[:4] == b"RIFF"
                calls.append((model, "audio"))
                answer = {"audioEvidence": "短音均匀重复", "cues": [] if model == "music" else [
                    {"startMs": 100, "endMs": 2200, "text": "合成接口转写"}]}
            else:
                payload = json.loads(content)
                calls.append((model, "study"))
                if payload["referenceText"] == "拒绝这条参考":
                    self.send_error(400)
                    return
                if model == "music":
                    assert not payload["transcriptWithTimeMs"] and payload["audioEvidence"][0]["text"] == "短音均匀重复"
                elif model in {"mixed", "audio-only"}:
                    assert payload["referenceText"] == "合成接口转写"
                answer = {"summary": "先观察再说明", "writingRules": ["先描述动作"], "editingRules": ["按停顿切镜"],
                          "writingExample": "所选模型的示例", "rateWPM": 172}
            response = json.dumps({"choices": [{"message": {"content": json.dumps(answer)}}],
                                   "usage": {"prompt_tokens": 5, "completion_tokens": 3}}).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(response)))
            self.end_headers()
            self.wfile.write(response)

    with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        try:
            def invoke(model, dims, path=sound, **options):
                request = dict(op="learn", path=str(path), dimensions=dims, cacheDir=str(folder), style={},
                               connection=dict(kind="api", endpoint=f"http://127.0.0.1:{server.server_port}/v1",
                                               model=model, vision=False))
                request.update(options)
                env = dict(os.environ, ANT_WHISPER_CLI=str(folder / "forbidden"), ANT_WHISPER_MODEL=str(folder / "missing"))
                result = subprocess.run([executable], input=json.dumps(request).encode(), capture_output=True,
                                        check=True, timeout=90, env=env)
                return json.loads(result.stdout)

            for model, dims in [("mixed", ["voice", "writing", "pace"]), ("audio-only", ["writing"]),
                                ("music", ["pace"])]:
                calls.clear()
                result = invoke(model, dims)
                assert calls == [(model, "audio"), (model, "study")], (calls, result)
                assert result["usage"]["remoteRequests"] == 2 and "style" in result, result
                style = result["style"]
                if "writing" in dims:
                    assert style["writing"] == "先描述动作" and style["learnedWritingExample"] == "所选模型的示例"
                if "pace" in dims:
                    assert style["pace"] == "按停顿切镜"
                if "voice" in dims:
                    assert result["learnedVoice"] and style["features"]["referenceText"] == "合成接口转写"
                    assert Path(style["features"]["referenceAudio"]).is_file()

            first = folder / "first.txt"
            first.write_text("第一条参考", encoding="utf8")
            second = folder / "second.txt"
            second.write_text("拒绝这条参考", encoding="utf8")
            result = invoke("batch", ["writing"], path=first, paths=[str(first), str(second)])
            assert "error" in result and "style" not in result, result

            calls.clear()
            sound.with_suffix(".srt").write_text("1\n00:00:00,100 --> 00:00:02,100\n本地参考人声\n", encoding="utf8")
            result = invoke("unused", ["voice"], connection={})
            assert not calls and result["learnedVoice"] and result["style"]["features"]["referenceText"] == "本地参考人声", result
        finally:
            server.shutdown()
    print("Selected cloud model handled audio, writing, pace and mixed cloning; failed batch returned no style")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="ant-cloud-audio-") as work:
        check(str(Path(sys.argv[1]).resolve()), Path(work))
