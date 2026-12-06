"""Verify local preset selection, a learned voice, and audio-only speaker conditioning."""
from difflib import SequenceMatcher
from pathlib import Path
import argparse
import json
import subprocess
import tempfile
import time
import wave
from array import array

parser = argparse.ArgumentParser()
parser.add_argument("helper", type=Path)
parser.add_argument("--install", action="store_true")
parser.add_argument("--output-dir",type=Path)
args = parser.parse_args()
exe = args.helper.resolve()

def call(op, **kwargs):
    raw = subprocess.check_output([exe], input=json.dumps(dict(op=op,**kwargs)).encode())
    value = json.loads(raw)
    if "error" in value:
        raise RuntimeError(value["error"])
    return value

runtime = call("installVoiceModel" if args.install else "voiceModelStatus")
if not runtime["installed"]:
    raise SystemExit("请先在风格设置安装 Qwen3-TTS，或使用 --install。")
ref = "今天阳光很好，我们慢慢往前走。路边的小花开了，你看见了吗？"
target = "请把桌上的苹果放进篮子里。"
temp = tempfile.TemporaryDirectory(prefix="ant-voice-test-") if args.output_dir is None else None
out = Path(temp.name) if temp else args.output_dir
out.mkdir(parents=True, exist_ok=True)
try:
    reference_path = out/"reference.wav"
    call("speak",text=ref,cacheDir=str(out),output=str(reference_path),style={"systemVoice":"Tingting"})
    reference_path.with_suffix(".txt").write_text(ref)
    learned = call("learn",path=str(reference_path),cacheDir=str(out),dimensions=["voice"])
    style = learned["style"]
    assert style["voicePreset"] == "reference"
    start = time.perf_counter()
    target_path=out/"clone.wav"
    clone=call("speak",text=target,style=style,cacheDir=str(out),output=str(target_path))
    elapsed=time.perf_counter()-start
    assert clone["source"]=="本地 Qwen3-TTS 参考音色"
    assert target_path.read_bytes()!=reference_path.read_bytes()
    with wave.open(str(target_path)) as track:
        assert track.getnchannels()==1 and track.getframerate()==48000 and clone["durationMs"]>500
    # No sidecar here. Independently recognize the generated voice.
    recognized=call("learn",path=str(target_path),cacheDir=str(out),dimensions=["voice"])
    transcript=recognized["style"]["features"]["referenceText"]
    normalize=lambda s:"".join(c for c in s if c.isalpha())
    score=SequenceMatcher(None,normalize(target),normalize(transcript)).ratio()
    print(json.dumps({"clone":clone,"reference":ref,"target":target,"asr":transcript,
                      "asrSimilarity":round(score,3),"elapsedSeconds":round(elapsed,2)},
                     ensure_ascii=False,indent=2))
    assert recognized["learnedVoice"] and score>=0.45, "独立转写与目标文案不够接近，请复核听感"
    recordings = {}
    for preset in ("antbot:xiaojiejie", "antbot:narrator-shuai", "antbot:tvb-girl"):
        path = out / (preset.split(":")[1] + ".wav")
        take = call("speak", text=target, style={"voicePreset": preset},
                    cacheDir=str(out), output=str(path))
        with wave.open(str(path)) as audio:
            assert audio.getframerate() == 48000 and audio.getnchannels() == 1
            assert max(map(abs, array("h", audio.readframes(audio.getnframes())))) > 100
        assert take["voicePreset"] == preset
        recordings[preset] = path.read_bytes()
    assert len(set(recordings.values())) == len(recordings)
    # A selected preset must ignore an old recording even if that file was moved.
    repeated = out / "repeated.wav"
    selected = {"voicePreset": "antbot:xiaojiejie", "features": {"referenceAudio": "/unavailable.wav"}}
    hit = call("speak", text=target, style=selected, cacheDir=str(out), output=str(repeated))
    assert hit["cached"] and repeated.read_bytes() == recordings["antbot:xiaojiejie"]
    audio_only = dict(style, features={**style["features"], "referenceText": ""})
    speaker_take = call("speak", text=target, style=audio_only, cacheDir=str(out),
                        output=str(out/"speaker-only.wav"))
    assert speaker_take["source"] == clone["source"] and (out/"speaker-only.wav").read_bytes() != target_path.read_bytes()
finally:
    if temp:
        temp.cleanup()
