"""Standalone synthetic actual helper protocol fixture, not registered/run.

Use only on a guarded isolated lane, with physical helper and ffmpeg/ffprobe
seals, private new output and network disabled. No provider or credentials.
"""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import subprocess
import struct
from fractions import Fraction

FLAG = "ANTCUT_SELECTED_REVIEW_FRAMES_ENABLE"


def strict_json(raw):
    def unique(pairs):
        out = {}
        for k, v in pairs:
            assert k not in out, "duplicate JSON key"
            out[k] = v
        return out
    return json.loads(raw, object_pairs_hook=unique,
                      parse_constant=lambda x: (_ for _ in ()).throw(ValueError(x)))


def atomic(path, data):
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("xb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def run(exe, arg, env, root, name, enabled=True, raw=None):
    env = dict(env)
    if enabled:
        env[FLAG] = "1"
    else:
        env.pop(FLAG, None)
    data=raw if raw is not None else json.dumps(arg).encode()
    atomic(root/(name+".stdin"),data)
    try:
        p = subprocess.run([exe], input=data,capture_output=True,env=env,timeout=75,check=False)
    except subprocess.TimeoutExpired as e:
        atomic(root/(name+".stdout"),e.stdout or b"")
        atomic(root/(name+".stderr"),e.stderr or b"")
        raise
    # Preserve actual byte streams and return code before parsing/asserting.
    atomic(root/(name+".stdout"),p.stdout)
    atomic(root/(name+".stderr"),p.stderr)
    atomic(root/(name+".exit"),str(p.returncode).encode())
    assert p.returncode==0 and 0<len(p.stdout)<=6*1024*1024 and len(p.stderr)<=256*1024
    return strict_json(p.stdout),p.stderr


def external_reference_variant(source, dest, peer):
    # Authored synthetic MOV data-reference negative: change the existing
    # self-contained URL entry to an explicit reference to synthetic peer;
    # relabel local mdat as free so there is no local valid media to decode.
    # A guard must separately audit no access to peer or network.
    data=source.read_bytes()
    def boxes(raw):
        out=bytearray()
        at=0
        while at<len(raw):
            size,kind=struct.unpack(">I4s",raw[at:at+8])
            assert 8<=size<=len(raw)-at
            body=raw[at+8:at+size]
            if kind in (b"moov",b"trak",b"mdia",b"minf",b"dinf"):
                body=boxes(body)
            elif kind==b"dref":
                assert len(body)>=8 and int.from_bytes(body[4:8],"big")==1
                entry=body[8:]
                assert entry==struct.pack(">I4sI",12,b"url ",1)
                location=peer.resolve().as_uri().encode()+b"\0"
                body=body[:8]+struct.pack(">I4sI",12+len(location),b"url ",0)+location
            elif kind==b"mdat":
                kind=b"free"
            out+=struct.pack(">I4s",len(body)+8,kind)+body
            at+=size
        return bytes(out)
    rewritten=boxes(data)
    assert peer.resolve().as_uri().encode() in rewritten
    dest.write_bytes(rewritten)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("helper")
    ap.add_argument("ffmpeg")
    ap.add_argument("ffprobe")
    ap.add_argument("fresh_root")
    ap.add_argument("--encoder", default="libx264")
    ap.add_argument("--windows-helper",action="store_true",
                    help="also exercise Windows-source helper on a non-Windows qualification host")
    a = ap.parse_args()
    root = Path(a.fresh_root).resolve()
    root.mkdir()
    source = root / "private-synthetic.mp4"
    subprocess.run([a.ffmpeg, "-nostdin", "-v", "error", "-f", "lavfi",
                    "-i", "testsrc2=size=160x90:rate=25:duration=4",
                    "-an", "-threads", "1", "-c:v", a.encoder, "-pix_fmt", "yuv420p",
                    str(source)], check=True, timeout=30)
    before = hashlib.sha256(source.read_bytes()).hexdigest()
    peer=root/"private-synthetic-peer.mp4"
    peer.write_bytes(source.read_bytes())
    external=root/"external-reference.mp4"
    external_reference_variant(source,external,peer)
    empty=root/"empty.mp4";empty.touch()
    wrong=root/"wrong-container.mp4";wrong.write_bytes(b"not a media container")
    oversized=root/"oversized.mp4"
    with oversized.open("wb") as f: f.truncate(1024**3+1)
    multi=root/"multi-video.mp4"
    subprocess.run([a.ffmpeg,"-nostdin","-v","error","-i",str(source),"-i",str(source),
                    "-map","0:v:0","-map","1:v:0","-c","copy",str(multi)],check=True,timeout=30)
    probe_raw=subprocess.check_output([a.ffprobe, "-v", "error", "-select_streams", "v:0",
        "-show_streams", "-show_frames","-show_format", "-of", "json", str(source)], timeout=30)
    atomic(root/"cfr.probe.json",probe_raw)
    probe = strict_json(probe_raw)
    assert Fraction(probe["format"]["start_time"])==0 and probe["streams"][0]["start_pts"]==0
    tb = Fraction(probe["streams"][0]["time_base"])
    times = {int(f["best_effort_timestamp"]) * tb for f in probe["frames"]}
    req = {"op":"selectedReviewFrames", "version":1, "path":str(source),
           "selectedRange":{"startMs":1000,"endMs":3000},
           "cells":[{"startMs":1000,"endMs":1500,"targetMs":1120},
                    {"startMs":1500,"endMs":2000,"targetMs":1600},
                    {"startMs":2500,"endMs":3000,"targetMs":2720}]}
    env = os.environ.copy()
    # Guard must isolate HOME/TMP and physically deny network before running.
    # This fixture itself never supplies any connection or provider.
    cases = [("default_off",req,False,None),
             ("extra_connection",dict(req,connection={"kind":"api"}),True,None),
             ("bad_version",dict(req,version=True),True,None),
             ("no_cells",dict(req,cells=[]),True,None),
             ("over_budget",dict(req,cells=req["cells"]*3),True,None),
             ("overlap",dict(req,cells=req["cells"][:1]*2),True,None),
             ("outside",dict(req,cells=[{"startMs":0,"endMs":500,"targetMs":40}]),True,None),
             ("end_exclusive",dict(req,cells=[{"startMs":1000,"endMs":1500,"targetMs":1500}]),True,None),
             ("non_integer",dict(req,cells=[{"startMs":1000,"endMs":1500,"targetMs":1400.5}]),True,None),
             ("empty_media",dict(req,path=str(empty)),True,None),
             ("oversized_media",dict(req,path=str(oversized)),True,None),
             ("wrong_container",dict(req,path=str(wrong)),True,None),
             ("multi_video",dict(req,path=str(multi)),True,None),
             ("beyond_actual_duration",dict(req,selectedRange={"startMs":3500,"endMs":4500},
                   cells=[{"startMs":3500,"endMs":4000,"targetMs":3600}]),True,None),
             ("duplicate_nested",req,True,json.dumps(req).replace('"targetMs": 1120','"targetMs": 1120,"targetMs": 1120').encode())]
    records = []
    for name,payload,enabled,raw in cases:
        response,stderr = run(a.helper,payload,env,root,name,enabled,raw)
        records.append({"case":name,"response":response,"stderr":stderr.decode(errors="replace")})
        assert set(response)=={"error"}, (name,response)
    response,stderr = run(a.helper,req,env,root,"exact_selected")
    records.append({"case":"exact_selected","response":response,"stderr":stderr.decode(errors="replace")})
    missing=dict(req,cells=[{"startMs":1001,"endMs":1002,"targetMs":1001}])
    unavailable,missing_stderr=run(a.helper,missing,env,root,"no_actual_frame")
    records.append({"case":"no_actual_frame","response":unavailable,"stderr":missing_stderr.decode(errors="replace")})
    external_response,external_err=run(a.helper,dict(req,path=str(external)),env,root,"external_dref")
    records.append({"case":"external_dref","response":external_response,"stderr":external_err.decode(errors="replace")})
    assert set(external_response)=={"error"} or all(row["status"]=="missing" for row in external_response["frames"])
    (root/"raw-private.json").write_text(json.dumps(records),encoding="utf8")
    assert unavailable=={"version":1,"coverage":"sample_points_only",
                         "frames":[{"index":0,"cell":missing["cells"][0],"status":"missing"}]}, unavailable
    assert set(response)=={"version","coverage","frames"} and response["version"]==1
    assert response["coverage"]=="sample_points_only"
    assert len(response["frames"])==len(req["cells"])
    # Independently decode every actual original video frame in order.
    size=160*90*3
    ordered=[int(f["best_effort_timestamp"])*tb for f in probe["frames"]]
    decoded=subprocess.check_output([a.ffmpeg,"-nostdin","-v","error","-i",str(source),
        "-map","0:v:0","-f","rawvideo","-pix_fmt","rgb24","-"],timeout=30)
    assert len(decoded)==len(ordered)*size
    atomic(root/"source-decoded.rgb",decoded)
    seen=set()
    for i,(row,cell) in enumerate(zip(response["frames"],req["cells"])):
        assert set(row)=={"index","cell","status","sampleMs","timestamp","jpegSha256","jpegBase64"},row
        assert row["index"]==i and row["cell"]==cell and row["status"]=="exact"
        ts=row["timestamp"]
        assert set(ts) in ({"status","pts","timeBaseNumerator","timeBaseDenominator"},
                           {"status","pts","timeBaseNumerator","timeBaseDenominator","epoch"})
        assert ts["status"]=="exact" and ts.get("epoch",0)==0
        assert all(type(ts[k]) is int for k in ("pts","timeBaseNumerator","timeBaseDenominator"))
        assert type(row["sampleMs"]) is int and type(row["index"]) is int
        t=Fraction(ts["pts"]*ts["timeBaseNumerator"],ts["timeBaseDenominator"])
        assert t in times and t not in seen and row["sampleMs"]==int(t*1000)
        assert cell["startMs"]<=t*1000<cell["endMs"]
        seen.add(t)
        jpeg=base64.b64decode(row["jpegBase64"],validate=True)
        assert 0<len(jpeg)<=512*1024 and hashlib.sha256(jpeg).hexdigest()==row["jpegSha256"]
        jpg=root/f"sample-{i}.jpg";atomic(jpg,jpeg)
        jpeg_probe_raw=subprocess.check_output([a.ffprobe,"-v","error","-show_streams","-of","json",str(jpg)],timeout=10)
        atomic(root/f"sample-{i}.probe.json",jpeg_probe_raw)
        jp=strict_json(jpeg_probe_raw)
        assert len(jp["streams"])==1
        assert (jp["streams"][0]["width"],jp["streams"][0]["height"])==(160,90)
        pix=subprocess.check_output([a.ffmpeg,"-nostdin","-v","error","-i",str(jpg),
             "-frames:v","1","-f","rawvideo","-pix_fmt","rgb24","-"],timeout=10)
        assert len(pix)==size
        atomic(root/f"sample-{i}.rgb",pix)
        k=ordered.index(t);ref=decoded[k*size:(k+1)*size]
        mae=sum(abs(x-y) for x,y in zip(pix,ref))/size
        atomic(root/f"sample-{i}.measurement.json",json.dumps({"pts":str(t),"jpegRgbMae":mae}).encode())
        assert mae<25,"actual decoded JPEG does not match source frame at its reported PTS"
    assert hashlib.sha256(source.read_bytes()).hexdigest()==before
    assert str(source) not in json.dumps(response)
    # Real VFR long-GOP synthetic source. Keep exact original rational
    # timestamps and actual encoded/decoded evidence, no fps-derived clock.
    vfr=root/"vfr-long-gop.mp4"
    subprocess.run([a.ffmpeg,"-nostdin","-v","error","-f","lavfi",
        "-i","testsrc2=size=160x90:rate=25:duration=4",
        "-vf","select='not(mod(n,3))+not(mod(n,7))'","-fps_mode","vfr",
        "-an","-threads","1","-c:v",a.encoder,"-g","100","-pix_fmt","yuv420p",str(vfr)],check=True,timeout=30)
    vfr_hash=hashlib.sha256(vfr.read_bytes()).hexdigest()
    vprobe_raw=subprocess.check_output([a.ffprobe,"-v","error","-select_streams","v:0",
        "-show_streams","-show_frames","-of","json",str(vfr)],timeout=30)
    atomic(root/"vfr.probe.json",vprobe_raw)
    vp=strict_json(vprobe_raw);vtb=Fraction(vp["streams"][0]["time_base"])
    vt=[int(f["best_effort_timestamp"])*vtb for f in vp["frames"]]
    assert len(set(y-x for x,y in zip(vt,vt[1:])))>1,"fixture actually VFR"
    # Select real interior targets from independent source clock, then helper
    # must return actual PTS (not necessarily the target), all within cells.
    vcells=[]
    for cell in req["cells"]:
        candidates=[t*1000 for t in vt if cell["startMs"]<=t*1000<cell["endMs"] and (t*1000).denominator==1]
        assert candidates,"actual VFR cell has integer seek target"
        vcells.append(dict(cell,targetMs=int(min(candidates,key=lambda t:abs(t-cell["targetMs"])))))
    vreq=dict(req,path=str(vfr),cells=vcells)
    vresp,_=run(a.helper,vreq,env,root,"vfr_selected")
    assert set(vresp)=={"version","coverage","frames"} and vresp["version"]==1 and vresp["coverage"]=="sample_points_only"
    assert len(vresp["frames"])==len(vreq["cells"])
    vdecoded=subprocess.check_output([a.ffmpeg,"-nostdin","-v","error","-i",str(vfr),
        "-map","0:v:0","-fps_mode","passthrough","-f","rawvideo","-pix_fmt","rgb24","-"],timeout=30)
    assert len(vdecoded)==len(vt)*size
    atomic(root/"vfr-source-decoded.rgb",vdecoded)
    seen=set()
    for i,(row,cell) in enumerate(zip(vresp["frames"],vreq["cells"])):
        assert set(row)=={"index","cell","status","sampleMs","timestamp","jpegSha256","jpegBase64"},row
        assert row["index"]==i and row["cell"]==cell and row["status"]=="exact"
        ts=row["timestamp"]
        assert set(ts) in ({"status","pts","timeBaseNumerator","timeBaseDenominator"},
                           {"status","pts","timeBaseNumerator","timeBaseDenominator","epoch"})
        assert ts["status"]=="exact" and ts.get("epoch",0)==0
        assert all(type(ts[k]) is int for k in ("pts","timeBaseNumerator","timeBaseDenominator"))
        assert type(row["sampleMs"]) is int and type(row["index"]) is int
        t=Fraction(ts["pts"]*ts["timeBaseNumerator"],ts["timeBaseDenominator"])
        assert t in vt and t not in seen and row["sampleMs"]==int(t*1000) and cell["startMs"]<=t*1000<cell["endMs"]
        seen.add(t)
        jpeg=base64.b64decode(row["jpegBase64"],validate=True)
        assert 0<len(jpeg)<=512*1024 and hashlib.sha256(jpeg).hexdigest()==row["jpegSha256"]
        jpg=root/f"vfr-sample-{i}.jpg";atomic(jpg,jpeg)
        jpeg_probe_raw=subprocess.check_output([a.ffprobe,"-v","error","-show_streams","-of","json",str(jpg)],timeout=10)
        atomic(root/f"vfr-sample-{i}.probe.json",jpeg_probe_raw)
        jp=strict_json(jpeg_probe_raw)
        assert len(jp["streams"])==1 and (jp["streams"][0]["width"],jp["streams"][0]["height"])==(160,90)
        pix=subprocess.check_output([a.ffmpeg,"-nostdin","-v","error","-i",str(jpg),"-frames:v","1",
            "-f","rawvideo","-pix_fmt","rgb24","-"],timeout=10)
        assert len(pix)==size;atomic(root/f"vfr-sample-{i}.rgb",pix)
        k=vt.index(t);ref=vdecoded[k*size:(k+1)*size]
        mae=sum(abs(x-y) for x,y in zip(pix,ref))/size
        atomic(root/f"vfr-sample-{i}.measurement.json",json.dumps({"pts":str(t),"jpegRgbMae":mae}).encode())
        assert mae<25
    assert hashlib.sha256(vfr.read_bytes()).hexdigest()==vfr_hash
    if os.name=="nt" or a.windows_helper:
        # A real negative must exhibit zero video PTS but a nonzero aggregate
        # container origin. Muxer behavior differs; retain every actual probe
        # and fail qualification if no variant demonstrates the condition.
        # Never substitute a nonzero video origin or fabricated probe.
        chosen=None
        for i,(offset,editlist) in enumerate((("-0.5","1"),("-1","1"),("-0.5","0"),("-1","0"))):
            variant=root/f"container-offset-{i}.mp4"
            mux=subprocess.run([a.ffmpeg,"-nostdin","-v","error","-copyts","-i",str(source),
                "-itsoffset",offset,"-f","lavfi","-i","sine=frequency=440:sample_rate=48000:duration=4",
                "-map","0:v:0","-map","1:a:0","-c:v","copy","-c:a","aac",
                "-avoid_negative_ts","disabled","-use_editlist",editlist,str(variant)],
                capture_output=True,timeout=30)
            atomic(root/f"container-offset-{i}.mux.stdout",mux.stdout)
            atomic(root/f"container-offset-{i}.mux.stderr",mux.stderr)
            if mux.returncode!=0: continue
            raw_probe=subprocess.check_output([a.ffprobe,"-v","error","-show_streams","-show_format",
                "-of","json",str(variant)],timeout=30)
            atomic(root/f"container-offset-{i}.probe.json",raw_probe)
            data=strict_json(raw_probe)
            video=[s for s in data["streams"] if s["codec_type"]=="video"]
            if (len(video)==1 and video[0].get("start_pts")==0 and
                    data["format"].get("start_time") is not None and Fraction(data["format"]["start_time"])!=0):
                chosen=variant
                break
        assert chosen is not None,"actual zero-video/nonzero-container-origin fixture not established"
        before_offset=hashlib.sha256(chosen.read_bytes()).hexdigest()
        denied,stderr=run(a.helper,dict(req,path=str(chosen)),env,root,"nonzero_container_origin")
        assert set(denied)=={"error"},denied
        assert hashlib.sha256(chosen.read_bytes()).hexdigest()==before_offset
        atomic(root/"nonzero-container-origin-result.json",json.dumps({"case":"nonzero_container_origin","response":denied,"stderr":stderr.decode(errors="replace")}).encode())
    # Cancellation/timeout is a separate physical host guard test: use
    # actual process-tree monitor and kill while decoder child is live.
    # A tiny fixture can finish before cancellation; never fake that pass.
    print("actual selected source point protocol only; no semantic verification")


if __name__ == "__main__":
    main()
