"""Source-only deterministic synthetic technical fixture generator.
No product, provider or user files. Execute only in separately authorized fresh Mac QA slot.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

RATE_MS = {"A": (16000, 2400), "B": (48000, 7400)}
def sha(data):
    return hashlib.sha256(data).hexdigest()
def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for b in iter(lambda: f.read(262144), b""):
            h.update(b)
    return h.hexdigest()
def check(ok, what):
    if not ok:
        raise RuntimeError(what)
def write(path, data):
    with path.open("xb") as f:
        f.write(data)
def jbytes(obj):
    return json.dumps(obj, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode()
def verify_runtime(manifest, identity):
    check(manifest.is_absolute() and manifest.resolve() == manifest and manifest.is_file() and not manifest.is_symlink(), "canonical manifest")
    data = manifest.read_bytes()
    check(len(data) <= 262144 and sha(data) == identity, "fixed runtime manifest SHA")
    m = json.loads(data)
    check(set(m) == {"version","policy","dependencies","ffmpeg","ffmpegSha256","ffprobe","ffprobeSha256"} and m["version"] == 1 and
          m["policy"] == "explicit_non_system_loader_inventory_v1" and 0 < len(m["dependencies"]) <= 256, "exact existing manifest schema")
    paths = {Path(k): v for k, v in m["dependencies"].items()}
    for n in ["ffmpeg","ffprobe"]:
        p = Path(m[n])
        check(p not in paths and p != manifest, "distinct runtime identity")
        paths[p] = m[n+"Sha256"]
    for p, h in paths.items():
        check(p.is_absolute() and p.resolve() == p and p.is_file() and not p.is_symlink() and digest(p) == h, "pinned runtime bytes")
    return Path(m["ffmpeg"]), Path(m["ffprobe"])
def run(tool, args, directory, label, cap=8*1024*1024):
    tool = str(tool)
    env = {"HOME": str(directory), "TMPDIR": str(directory), "PATH": str(Path(tool).parent), "LC_ALL": "C", "LANG": "C"}
    out = directory/(label+".stdout")
    err = directory/(label+".stderr")
    # Fresh files, bounded generated small inputs; hard timeout prevents hung process.
    with out.open("xb") as o, err.open("xb") as e:
        p = subprocess.run([tool, *args], cwd=directory, env=env, stdin=subprocess.DEVNULL, stdout=o, stderr=e, timeout=25, check=False)
    check(out.stat().st_size <= cap and err.stat().st_size <= cap and p.returncode == 0, label+" failed or oversized")
    return out.read_bytes()
def fixture(mode, root, manifest, identity):
    rate, ms = RATE_MS[mode]
    n = ms*rate//1000
    frames = ms//40
    # Deliberately distinct integer values, explicitly real zero samples; no
    # floating point sine, time rounding or post-product-derived truth.
    def val(i):
        if i < rate//5 or rate <= i < rate+rate//10:
            return 0
        amp = (11000 if mode == "A" else 17300) if i < 2*n//3 else 3400
        return amp if (i//(13 if mode == "A" else 29)) % 2 == 0 else -amp
    pcm = bytearray(2*n)
    squares = peak = 0
    for i in range(n):
        x = val(i)
        struct.pack_into("<h", pcm, 2*i, x)
        squares += x*x
        peak = max(peak, abs(x))
    # Fixed expected clock derived from original integer sequence BEFORE mux.
    spans = [{"startSample":0,"endSampleExclusive":n}]
    chunks = [{"startSample":0,"endSampleExclusive":n,"decodedSamples":n,"status":"decoded_interval_complete",
               "intervals":spans,"exactSumSquares":squares,"absolutePeak":peak}]
    gold = {"mode":mode,"rate":rate,"durationMs":ms,"expectedSamples":n,"pcmSha256":sha(pcm),"chunks":chunks}
    recipe = {"mode":mode,"rate":rate,"durationMs":ms,"videoFrames":frames,"frameRate":25,"videoSize":[160,90],
              "videoCodec":"h264/libx264","audioCodec":"pcm_s16le","timebase":"1/"+str(rate),
              "colorRegions":"red,green,blue uniform 1/3 frame-count groups", "pcmRule":"integer square/silence v1"}
    write(root/"predeclared-recipe-and-truth.json",jbytes({"recipe":recipe,"truth":gold}))
    write(root/"native-input.pcm",pcm)
    # Raw RGB independent truth; 60 or185 frames, <8MB.
    colors = [bytes([255,0,0])*160*90,bytes([0,255,0])*160*90,bytes([0,0,255])*160*90]
    with (root/"native-input.rgb").open("xb") as f:
        for i in range(frames):
            f.write(colors[min(2,3*i//frames)])
    ff,probe = verify_runtime(manifest,identity)
    source = root/"source.mov"
    run(ff,["-hide_banner","-nostdin","-v","error","-n","-protocol_whitelist","file,pipe",
            "-f","rawvideo","-pix_fmt","rgb24","-video_size","160x90","-framerate","25","-i","native-input.rgb",
            "-f","s16le","-ar",str(rate),"-ac","1","-i","native-input.pcm",
            "-map","0:v:0","-map","1:a:0","-c:v","libx264","-pix_fmt","yuv420p","-preset","ultrafast","-tune","zerolatency",
            "-threads:v","1","-video_track_timescale","25000","-c:a","pcm_s16le","-f","mov","source.mov"],root,"generate")
    source_sha=digest(source)
    inventory=json.loads(run(probe,["-v","error","-protocol_whitelist","file,pipe","-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2","-show_streams","-show_format","-of","json","-i","source.mov"],root,"source-inventory"))
    stream=inventory["streams"]
    check(len(stream)==2 and stream[0]["index"]==0 and stream[0]["codec_name"]=="h264" and stream[1]["index"]==1 and
          stream[1]["codec_name"]=="pcm_s16le" and stream[1]["channels"]==1 and stream[1]["sample_rate"]==str(rate) and
          stream[0]["time_base"]=="1/25000" and stream[1]["time_base"]=="1/"+str(rate) and stream[1]["start_pts"]==0 and stream[0]["start_pts"]==0,"actual native stream metadata; reject unknown")
    video_frames=json.loads(run(probe,["-v","error","-protocol_whitelist","file,pipe","-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2",
        "-select_streams","0","-show_frames","-show_entries","frame=media_type,stream_index,pts,best_effort_timestamp","-of","json","-i","source.mov"],root,"video-frames"))["frames"]
    check(len(video_frames)==frames and all(f["media_type"]=="video" and f["stream_index"]==0 and f["pts"]==i*1000 and f.get("best_effort_timestamp",i*1000)==i*1000 for i,f in enumerate(video_frames)), "actual independently decoded video PTS")
    source_frames=json.loads(run(probe,["-v","error","-protocol_whitelist","file,pipe","-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2",
        "-select_streams","1","-show_frames","-show_entries","frame=media_type,stream_index,pts,best_effort_timestamp,nb_samples,sample_fmt,channels","-of","json","-i","source.mov"],root,"audio-frames"))["frames"]
    at=0
    for f in source_frames:
        check(f["media_type"]=="audio" and f["stream_index"]==1 and f["pts"]==at and f.get("best_effort_timestamp",at)==at and
              f["sample_fmt"]=="s16" and f["channels"]==1 and f["nb_samples"]>0,"actual source sample PTS contiguous")
        at += f["nb_samples"]
    check(at==n,"actual audio sample count")
    # This raw native decode is independent from the product's ledger path.
    actual=run(ff,["-hide_banner","-nostdin","-v","error","-protocol_whitelist","file,pipe","-format_whitelist","mov,mp4,m4a,3gp,3g2,mj2","-copyts","-i","source.mov","-map","0:1","-c:a","pcm_s16le","-threads","1","-f","s16le","pipe:1"],root,"independent-decode")
    check(actual==pcm and digest(source)==source_sha,"independent selected PCM equality")
    verify_runtime(manifest,identity)
    gold["sourceSha256"]=source_sha
    encoded=jbytes(gold)
    write(root/"gold.json",encoded)
    write(root/"sealed-technical-receipt.json",jbytes({"sourceSha256":source_sha,"goldSha256":sha(encoded),
          "predeclaredTruthSha256":digest(root/"predeclared-recipe-and-truth.json"),"independentPcmSha256":sha(actual),
          "actualAudioFrames":len(source_frames),"actualVideoFrames":len(video_frames),"runtimeManifestSha256":identity,"classification":"standalone synthetic FFmpeg only; no AVFoundation/product yet"}))
    print(mode,source_sha,sha(encoded),flush=True)
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--runtime-manifest",type=Path,required=True)
    p.add_argument("--runtime-sha",required=True)
    a=p.parse_args()
    # Outer invocation must choose exact isolated QA scratch; no cleanup or
    # overwrite. Reject symlink or alias parent; no external paths passed.
    root=a.output
    check(root.is_absolute() and root.parent.is_dir() and root.parent.resolve()==root.parent and not root.exists() and not root.is_symlink() and
          root.name.startswith("antcut-mov-feasibility-"),"fresh explicit QA output")
    root.mkdir(mode=0o700)
    for mode in RATE_MS:
        child=root/mode
        child.mkdir(mode=0o700)
        fixture(mode,child,a.runtime_manifest,a.runtime_sha)
if __name__=="__main__":
    try:
        main()
    except Exception as e:
        # Do not print arbitrary external paths or argument strings.
        print("MOV_FIXTURE_HOLD",type(e).__name__,file=sys.stderr)
        raise SystemExit(1)
