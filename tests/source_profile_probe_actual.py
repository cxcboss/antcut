"""Opt-in tiny, local-only actual fixture runner; do not run with user media.

Build source_profile_probe_pilot.cpp plus src/core/sourceprofileprobe.cpp
against the exact approved Qt SDK in an isolated test target first. Supply the
absolute executable and pinned FFmpeg/FFprobe paths. Every file generated under
a new temporary directory. No remote calls, credentials, or product edits.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import shutil
import tempfile
from fractions import Fraction


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--test", type=Path, required=True)
    p.add_argument("--ffmpeg", type=Path, required=True)
    p.add_argument("--ffprobe", type=Path, required=True)
    args = p.parse_args()
    # In the packaged Windows/fixture runner the pinned tools may be staged
    # on PATH only at test execution. Resolve once and bind actual bytes;
    # missing components are a failure, never a skipped test.
    for key in ("ffmpeg", "ffprobe"):
        path = getattr(args, key)
        if not path.is_absolute():
            found = shutil.which(str(path))
            assert found, f"required local {key} unavailable"
            setattr(args, key, Path(found).resolve())
    for path in (args.test, args.ffmpeg, args.ffprobe):
        assert path.is_absolute() and path.is_file(), "supply exact local binaries"
    tools = {"ffmpeg": sha(args.ffmpeg), "ffprobe": sha(args.ffprobe), "test": sha(args.test)}

    def run(argv):
        return subprocess.run([str(x) for x in argv], check=True, capture_output=True, timeout=40).stdout

    def produce(dst, argv):
        run([args.ffmpeg, "-nostdin", "-loglevel", "error", "-threads", "1",
             "-filter_threads", "1", "-filter_complex_threads", "1", *argv,
             "-y", dst])
        assert dst.stat().st_size > 0

    def inspect_actual(path, v, a):
        before = sha(path)
        result = json.loads(run([args.test, "--actual", args.ffprobe, tools["ffprobe"],
                                 path, before, v, a]))
        assert sha(path) == before
        return result

    def stream_info(path):
        return json.loads(run([args.ffprobe, "-v", "error", "-show_streams",
                               "-show_format", "-of", "json", path]))

    def compare_selected(result, oracle, v, a):
        profile = result["profile"]
        real_origin = Fraction(oracle["format"]["start_time"])
        for kind, index in (("video", v), ("audio", a)):
            if index < 0:
                assert profile[kind + "Stream"] is None
                continue
            stream = next(s for s in oracle["streams"] if s["index"] == index)
            tb = Fraction(stream["time_base"])
            expected_offset = (int(stream["start_pts"]) * tb - real_origin) * 1000
            assert profile[kind + "Stream"] == index
            assert (profile[kind + "TimebaseNumerator"], profile[kind + "TimebaseDenominator"]) == (tb.numerator, tb.denominator)
            assert profile[kind + "StartOffsetMs"] == expected_offset.numerator // expected_offset.denominator
        assert len(profile) == 17

    with tempfile.TemporaryDirectory(prefix="antcut-source-profile-fixture-") as directory:
        d = Path(directory)
        movie = d / "actual-vfr-offset.mp4"
        produce(movie, [
            "-f", "lavfi", "-i", "testsrc2=size=80x64:rate=30:duration=2",
            "-itsoffset", "0.25", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=1.5",
            "-map", "0:v:0", "-map", "1:a:0",
            "-vf", "select='eq(mod(n,3),0)+eq(mod(n,7),1)'",
            "-fps_mode", "vfr", "-c:v", "mpeg4", "-c:a", "aac",
            "-t", "2"
        ])
        oracle = stream_info(movie)
        v = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "video")
        a = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "audio")
        actual = inspect_actual(movie, v, a)
        compare_selected(actual, oracle, v, a)
        # Independent real decoded-frame PTS oracle, not a nominal FPS mismatch.
        frames = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0",
                                 "-show_frames", "-show_entries", "frame=best_effort_timestamp",
                                 "-of", "json", movie]))["frames"]
        points = sorted(int(f["best_effort_timestamp"]) for f in frames)
        assert len({b - a for a, b in zip(points, points[1:])}) >= 2, "fixture must actually be VFR"
        assert 180 <= actual["profile"]["audioStartOffsetMs"] <= 300
        assert actual["inventory"]["video"]["stream"]["frameRateMode"] == "unknown_without_frame_pts"

        cover = d / "cover.jpg"
        produce(cover, ["-f", "lavfi", "-i", "color=red:size=64x64", "-frames:v", "1", "-c:v", "mjpeg"])
        with_cover = d / "carrier.mp4"
        produce(with_cover, ["-i", movie, "-i", cover, "-map", "0:v:0", "-map", "0:a:0",
                             "-map", "1:v:0", "-c", "copy", "-disposition:v:1", "attached_pic"])
        oracle = stream_info(with_cover)
        primary = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "video" and not s["disposition"]["attached_pic"])
        audio = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "audio")
        c = inspect_actual(with_cover, primary, audio)
        compare_selected(c, oracle, primary, audio)
        assert sum(s.get("attachedPicture") is True for s in c["inventory"]["streams"]) == 1

        silent = d / "video-no-audio.mp4"
        produce(silent, ["-f", "lavfi", "-i", "testsrc2=size=80x64:rate=25:duration=0.5",
                         "-map", "0:v:0", "-an", "-c:v", "mpeg4"])
        oracle = stream_info(silent)
        v = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "video")
        no_audio = inspect_actual(silent, v, -1)
        compare_selected(no_audio, oracle, v, -1)
        assert no_audio["inventory"]["audio"]["status"] == "confirmed_absent"

        wav = d / "audio-only.wav"
        produce(wav, ["-f", "lavfi", "-i", "sine=frequency=330:sample_rate=48000:duration=0.4", "-c:a", "pcm_s16le"])
        oracle = stream_info(wav)
        a = next(s["index"] for s in oracle["streams"] if s["codec_type"] == "audio")
        audio_only = inspect_actual(wav, -1, a)
        # Missing demux time origin is allowed as observed metadata, but must
        # not produce a fictional zero-offset strict persistent profile.
        if "start_time" not in oracle["format"] or "start_pts" not in oracle["streams"][0]:
            assert audio_only["profile"] == {}
            assert audio_only["inventory"]["audio"]["stream"]["startOffsetMs"] is None
        assert audio_only["inventory"]["video"]["status"] == "confirmed_absent"
        assert tools == {"ffmpeg": sha(args.ffmpeg), "ffprobe": sha(args.ffprobe), "test": sha(args.test)}
        print(json.dumps({"status": "actual_synthetic_pass", "toolSHA256": tools,
                          "vfrActualIntervals": sorted({b - a for a, b in zip(points, points[1:])}),
                          "audioOffsetMs": actual["profile"]["audioStartOffsetMs"],
                          "carrierPrimaryAbsoluteIndex": primary, "noAudio": True,
                          "wavProfileQualified": bool(audio_only["profile"])}, ensure_ascii=False))
if __name__ == "__main__":
    main()
