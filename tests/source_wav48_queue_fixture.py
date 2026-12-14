#!/usr/bin/env python3
"""Independent native WAV48 fixture. Run only in an authorized media slot.

Caller supplies a pre-existing synthetic (non-user) spoken source and its SHA,
exact local FFmpeg and independently pre-approved runtime manifest SHA. This
script does not select/pin its own trust root or use online services.
"""
import argparse
import hashlib
import json
import pathlib
import struct
import subprocess
import wave

def sha(data):
    return hashlib.sha256(data).hexdigest()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--voice", required=True, type=pathlib.Path)
    ap.add_argument("--voice-sha", required=True)
    ap.add_argument("--phrase", required=True)
    ap.add_argument("--ffmpeg", required=True, type=pathlib.Path)
    ap.add_argument("--manifest", required=True, type=pathlib.Path)
    ap.add_argument("--manifest-sha", required=True)
    ap.add_argument("--output", required=True, type=pathlib.Path)
    a = ap.parse_args()
    manifest_bytes = a.manifest.read_bytes()
    assert sha(manifest_bytes) == a.manifest_sha
    manifest = json.loads(manifest_bytes)
    assert str(a.ffmpeg.resolve(strict=True)) == manifest["ffmpeg"]
    assert sha(a.ffmpeg.read_bytes()) == manifest["ffmpegSha256"]
    assert sha(a.voice.read_bytes()) == a.voice_sha
    assert a.phrase.strip()
    a.output.mkdir(parents=True, exist_ok=False)
    wav = (a.output / "native-voice48.wav").resolve()
    # Independently create a physical PCM16 mono RIFF, with two impulse
    # sentinel values in leading/trailing silence, actual speech between.
    spoken = subprocess.run(
        [str(a.ffmpeg), "-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe",
         "-i", str(a.voice.resolve()), "-map", "0:a:0", "-ac", "1", "-ar", "48000",
         "-f", "s16le", "-c:a", "pcm_s16le", "pipe:1"],
        check=True, stdout=subprocess.PIPE, timeout=60).stdout
    assert 96000 <= len(spoken) <= 96000 * 50 and len(spoken) % 2 == 0
    pad = (-len(spoken)) % 96
    pcm = bytearray(96000) + bytearray(spoken) + bytearray(pad + 96000)
    frames = len(pcm)//2
    assert frames % 48 == 0
    sentinels = [12000, frames-12000]
    struct.pack_into("<h", pcm, sentinels[0]*2, 26000)
    struct.pack_into("<h", pcm, sentinels[1]*2, -27000)
    with wave.open(str(wav), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(48000)
        f.writeframes(pcm)
    # Independent actual whole-source reference: no seeking/async/padding.
    filter_ = "aresample=16000:resampler=swr:filter_size=32:phase_shift=10:linear_interp=1:exact_rational=1:cutoff=0.97:dither_method=0"
    derived = subprocess.run(
        [str(a.ffmpeg), "-nostdin", "-v", "error", "-protocol_whitelist", "file,pipe",
         "-f", "s16le", "-ar", "48000", "-ac", "1", "-i", "pipe:0",
         "-map", "0:a:0", "-af", filter_, "-ac", "1", "-ar", "16000",
         "-c:a", "pcm_s16le", "-f", "s16le", "pipe:1"],
        input=pcm, check=True, stdout=subprocess.PIPE, timeout=60).stdout
    assert len(derived) == frames//3*2
    assert sha(a.ffmpeg.read_bytes()) == manifest["ffmpegSha256"]
    (a.output / "native.pcm").write_bytes(pcm)
    (a.output / "derived.pcm").write_bytes(derived)
    env = {
        "ANTCUT_WAV48_QUEUE_VOICE_WAV": str(wav),
        "ANTCUT_WAV48_QUEUE_VOICE_SHA": sha(wav.read_bytes()),
        "ANTCUT_WAV48_QUEUE_VOICE_PHRASE": a.phrase,
        "ANTCUT_WAV48_QUEUE_NATIVE_PCM_SHA": sha(pcm),
        "ANTCUT_WAV48_QUEUE_ASR_PCM_SHA": sha(derived),
        "ANTCUT_WAV48_QUEUE_DURATION_MS": str(frames//48),
        "ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST": str(a.manifest.resolve(strict=True)),
        "ANTCUT_SOURCE_WAV48_RUNTIME_MANIFEST_SHA256": a.manifest_sha,
    }
    (a.output / "fixture.json").write_text(json.dumps({"environment": env, "impulseNativeFrames": sentinels,
        "nativeFrames": frames, "derivedFrames": frames//3, "fixtureVersion": 1}, indent=2))
    print(json.dumps(env))

if __name__ == "__main__":
    main()
