"""Private Mac actual-speech fixture builder; run only in authorized scratch.

Fixture conversion is independent of the AntCut producer. The producer itself
does not use FFmpeg audio decoding/resample; Python writes a canonical RIFF
from offline-generated speech and establishes independent expected byte hashes.
No user recording, model output, network, or checked-in golden media is used.
"""
import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import tempfile
import wave

PHRASE = "The quick brown fox jumps over the lazy dog"
RATE = 16000
START_MS = 1500

def sha(b):
    return hashlib.sha256(b).hexdigest()

def run():
    parser = argparse.ArgumentParser()
    parser.add_argument("scratch", type=pathlib.Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(dir=scratch) as td:
        aiff = pathlib.Path(td) / "utterance.aiff"
        if not shutil.which("/usr/bin/say"):
            raise RuntimeError("Mac local say required; do not download dependencies")
        subprocess.run(["/usr/bin/say", "-v", "Samantha", "-r", "155", "-o", str(aiff), PHRASE], check=True)
        speech = subprocess.check_output([args.ffmpeg, "-nostdin", "-v", "error", "-i", str(aiff),
                                          "-map", "0:a:0", "-ac", "1", "-ar", str(RATE),
                                          "-c:a", "pcm_s16le", "-f", "s16le", "pipe:1"])
    if not speech or len(speech) % 2:
        raise RuntimeError("invalid independently generated speech")
    # Keep selected range nonzero; pad only the independently authored source
    # fixture, not a producer's extraction. Add trailing source context outside it.
    selected = (b"\0" * (RATE // 5 * 2)) + speech + (b"\0" * (RATE // 2 * 2))
    selected += b"\0" * ((-len(selected)) % 32)
    entire = b"\0" * (START_MS * 32) + selected + b"\0" * (RATE * 2)
    path = scratch / "private-synthetic-speech.wav"
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(entire)
    with wave.open(str(path), "rb") as incoming:
        assert incoming.getnframes() == len(entire) // 2
        incoming.setpos(START_MS * 16)
        oracle = incoming.readframes(len(selected) // 2)
        assert oracle == selected
    manifest = {
        "ANTCUT_NATIVE_AUDIO_SYNTH_WAV": str(path),
        "ANTCUT_NATIVE_AUDIO_SYNTH_SHA": sha(path.read_bytes()),
        "ANTCUT_NATIVE_AUDIO_SYNTH_PHRASE": PHRASE,
        "ANTCUT_NATIVE_AUDIO_SYNTH_START_MS": str(START_MS),
        "ANTCUT_NATIVE_AUDIO_SYNTH_END_MS": str(START_MS + len(selected) // 32),
        "ANTCUT_NATIVE_AUDIO_SYNTH_PCM_SHA": sha(oracle),
    }
    (scratch / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest))

if __name__ == "__main__":
    run()
