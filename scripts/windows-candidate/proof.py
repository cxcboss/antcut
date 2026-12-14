"""Disposable Windows runner only. No publishing, credentials, or user projects.
Subcommands never synthesize a Windows pass from metadata; package tests require both actual PEs.
"""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import sqlite3
import stat
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
BASELINE = "https://github.com/cxcboss/antcut/releases/download/v0.8.8/AntCut_0.8.8_Windows-x64.zip"
BASE_SHA = "bc865b318d891d3f700278cf169150871b75947d9191eb2ac1db6e808aae6413"
BASE_BYTES = 752440018
SYMBOLS = {"AntCut": ("antcut_new_overlap_v1", "antcut_gap_kernel"),
           "AntAssistant": ("antcut_resolve_target_v1", "antcut_target")}
JOURNEY = ("JOURNEY_POINTER_MOVE_CAPTION", "JOURNEY_MANUAL_KEYBOARD_TRIM", "JOURNEY_LATE_A_ONLY",
           "JOURNEY_IME_MENU_AND_STANDARD_TEXT_KEYS", "JOURNEY_SCOPE_DRAFT_ISOLATION",
           "JOURNEY_STOP_LATE_REPLY_RETRY", "JOURNEY_FOREIGN_CLIP_ID_NO_WRITE", "JOURNEY_REAL_EXPORT")


def need(check, why):
    if not check:
        raise ValueError(why)


def digest(reader):
    h = hashlib.sha256()
    while part := reader.read(1 << 20):
        h.update(part)
    return h.hexdigest()


def sha(path):
    with path.open("rb") as f:
        return digest(f)


def evidence(name, data):
    (state() / "evidence").mkdir(exist_ok=True)
    (state() / "evidence" / name).write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def state():
    p = Path(os.environ["ANTCUT_GATE_STATE"]).resolve(strict=True)
    need(p.is_relative_to(Path(os.environ["RUNNER_TEMP"]).resolve()) and p.name.startswith("antcut-gate-"),
         "Use a newly created runner temporary directory")
    return p


def clean_env():
    # Allowlist: no developer Qt install, CLI auth, cloud provider keys or helper overrides.
    keep = {"SYSTEMROOT", "WINDIR", "SYSTEMDRIVE", "USERPROFILE", "APPDATA", "LOCALAPPDATA",
            "TEMP", "TMP", "COMSPEC", "PUBLIC", "PROGRAMDATA", "PROGRAMFILES", "PROGRAMFILES(X86)",
            "PROCESSOR_ARCHITECTURE", "NUMBER_OF_PROCESSORS", "ALLUSERSPROFILE", "USERNAME", "HOMEDRIVE", "HOMEPATH"}
    env = {k: v for k, v in os.environ.items() if k.upper() in keep}
    root = os.environ["SystemRoot"]
    env["PATH"] = os.pathsep.join([str(Path(root) / "System32"), root])
    return env


def check_pe_map(binary, link_map, symbol, archive):
    """Static Rust functions aren't DLL exports. Check named public RVA in the FINAL EXE link map
    resolves to executable file-backed bytes of that AMD64 PE with matching preferred base."""
    pe = binary.read_bytes()
    need(pe[:2] == b"MZ", "Not DOS/PE")
    pos, = struct.unpack_from("<I", pe, 0x3c)
    need(pe[pos:pos+4] == b"PE\0\0", "Missing PE signature")
    machine, n = struct.unpack_from("<HH", pe, pos+4)
    opt_len, = struct.unpack_from("<H", pe, pos+20)
    opt = pos + 24
    need(machine == 0x8664 and struct.unpack_from("<H", pe, opt)[0] == 0x20b, "Not AMD64 PE32+")
    base, = struct.unpack_from("<Q", pe, opt+24)
    m = link_map.read_text(encoding="utf-8", errors="replace")
    pref = re.search(r"(?im)^\s*Preferred load address is\s+([a-f\d]+)\s*$", m)
    need(pref and int(pref[1], 16) == base, "Wrong map preferred address")
    timestamp = re.search(r"(?im)^\s*Timestamp is\s+([a-f\d]+)\b", m)
    need(timestamp and int(timestamp[1],16) == struct.unpack_from("<I",pe,pos+8)[0], "Mismatch between PE timestamp and link map")
    need(m.lstrip().splitlines()[0].strip().lower() in (binary.stem.lower(), binary.name.lower()), "Wrong map module")
    matches = re.findall(r"(?im)^\s*[a-f\d]{4}:[a-f\d]{8,16}\s+" + re.escape(symbol) +
                         r"\s+([a-f\d]{8,16})[ \t]+(?:f[ \t]+)?([^\r\n]+)$", m)
    need(len(matches) == 1, f"Missing/ambiguous Rust definition: {symbol}")
    libobject = matches[0][1].strip().replace("\\","/")
    need(re.search(r"(?:^|/)" + re.escape(archive) + r"(?:\.lib)?[:(][^:()]+\.(?:obj|o)[)]?$", libobject, re.I),
         f"Symbol not contributed by expected Rust archive: {symbol}")
    rva = int(matches[0][0], 16) - base
    hits = []
    for i in range(n):
        off = opt + opt_len + 40*i
        _, addr, rawsize, fileoff = struct.unpack_from("<IIII", pe, off+8)
        flags, = struct.unpack_from("<I", pe, off+36)
        if flags & 0x20000000 and addr <= rva < addr+rawsize:
            start = fileoff + rva-addr
            need(start + 8 <= len(pe) and any(pe[start:start+8]), "RVA not file-backed code")
            hits.append(start)
    need(len(hits) == 1, "Expected exactly one executable section for the Rust symbol")
    return {"architecture": "AMD64", "symbol": symbol, "rva": hex(rva), "sha256": hashlib.sha256(pe).hexdigest(),
            "mapSha256": sha(link_map)}


def win_handle(pid):
    from ctypes import wintypes as w
    user = ctypes.WinDLL("user32", use_last_error=True)
    callback = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    user.EnumWindows.argtypes = [callback, w.LPARAM]
    user.IsWindowVisible.argtypes = [w.HWND]
    user.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
    user.GetWindowTextLengthW.argtypes = [w.HWND]
    result = []
    @callback
    def visit(hwnd, _):
        owner = w.DWORD()
        user.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user.IsWindowVisible(hwnd) and user.GetWindowTextLengthW(hwnd) > 0:
            result.append(hwnd)
        return True
    user.EnumWindows(visit, 0)
    return result[0] if result else None


def check_loaded_runtime(pid, package):
    from ctypes import wintypes as w
    api = ctypes.WinDLL("kernel32",use_last_error=True)
    class Mod(ctypes.Structure):
        _fields_=[("size",w.DWORD),("moduleID",w.DWORD),("pid",w.DWORD),("globalUsage",w.DWORD),
                  ("processUsage",w.DWORD),("base",ctypes.c_void_p),("bytes",w.DWORD),("module",w.HMODULE),
                  ("name",w.WCHAR*256),("path",w.WCHAR*260)]
    api.CreateToolhelp32Snapshot.argtypes=[w.DWORD,w.DWORD]
    api.CreateToolhelp32Snapshot.restype=w.HANDLE
    api.Module32FirstW.argtypes=api.Module32NextW.argtypes=[w.HANDLE,ctypes.POINTER(Mod)]
    api.CloseHandle.argtypes=[w.HANDLE]
    handle=None
    for _ in range(10):
        handle=api.CreateToolhelp32Snapshot(0x8|0x10,pid)
        if handle != ctypes.c_void_p(-1).value: break
        if ctypes.get_last_error()!=24: break  # ERROR_BAD_LENGTH, loader list changed
        time.sleep(.03)
    need(handle not in (None,ctypes.c_void_p(-1).value),"Cannot inspect the product's loaded modules")
    required={"qt6core.dll","qt6gui.dll","qt6qml.dll","qt6quick.dll","qt6multimedia.dll","qwindows.dll"}
    seen=set()
    try:
        row=Mod();row.size=ctypes.sizeof(row)
        ok=api.Module32FirstW(handle,ctypes.byref(row))
        while ok:
            name=row.name.lower()
            if name.startswith("qt6") or name in required:
                need(Path(row.path).resolve().is_relative_to(package.resolve()), "Loaded an SDK DLL outside the package: "+name)
                seen.add(name)
            ok=api.Module32NextW(handle,ctypes.byref(row))
    finally:
        api.CloseHandle(handle)
    need(required.issubset(seen),"Missing actually loaded package runtime: "+str(sorted(required-seen)))


def close_window(hwnd):
    from ctypes import wintypes as w
    post = ctypes.WinDLL("user32", use_last_error=True).PostMessageW
    post.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
    need(post(hwnd, 0x10, 0, 0), "WM_CLOSE failed")


def snapshot(library):
    # Only this function's fresh synthetic library. No fallback to any real user data directory.
    db = library / "library.sqlite3"
    with sqlite3.connect(db.as_uri()+"?mode=ro", uri=True, timeout=1) as con:
        need(con.execute("PRAGMA quick_check").fetchone() == ("ok",), "Legacy DB integrity failure")
        docs = {}
        for pid, body in con.execute("SELECT id,body FROM items WHERE space='documents' ORDER BY id"):
            doc = json.loads(body)
            keys = ("id", "revision", "clips", "assets", "width", "height", "fps")
            docs[pid] = {k: doc.get(k) for k in keys}
        exports = list(con.execute("SELECT id, hex(body) FROM items WHERE space='exports' ORDER BY id"))
        edits = list(con.execute("SELECT seq,project,actor,label,roundid,hex(patch),undone,retired,undoOrder FROM edits ORDER BY seq"))
        return dict(docs=docs, exports=exports, edits=edits)


def run_app(package, library, version, target, item):
    library.mkdir(exist_ok=True)
    logs = library / "logs"
    before = set(logs.glob("AntCut-*.log"))
    exe = package / "AntCut.exe"
    with tempfile.TemporaryFile() as err:
        p = subprocess.Popen([exe, "--data-dir", library, "--open-"+target, item], cwd=package,
                             env=clean_env(), stdout=err, stderr=err)
        try:
            end = time.monotonic()+60
            pid = None
            while time.monotonic() < end and p.poll() is None:
                sessions = set(logs.glob("AntCut-*.log"))-before
                if len(sessions) != 1:
                    time.sleep(.2); continue
                data = []
                for line in next(iter(sessions)).read_bytes().splitlines():
                    try: data.append(json.loads(line))
                    except (ValueError, UnicodeError): pass  # writer may still be appending
                started = [e.get("data", {}) for e in data if e.get("event") == "app.started"]
                ready = any(e.get("event") == "app.ready" for e in data)
                frames = {e.get("data", {}).get("projectId") for e in data if e.get("event") == "project.first_frame_submitted"}
                handle = win_handle(p.pid)
                if handle and ready and started:
                    need(started[0].get("version") == version and started[0].get("qt") == "6.9.3" and
                         started[0].get("arch", "").lower() in ("x86_64", "amd64"), "Running EXE/version/Qt/arch mismatch")
                    try:
                        snap = snapshot(library)
                    except sqlite3.OperationalError:
                        time.sleep(.1); continue
                    if target == "project":
                        pid = item if item in snap["docs"] else None
                    else:
                        ids = [k for k, doc in snap["docs"].items() if doc["clips"] and any(
                               Path(a["path"]).resolve() == Path(item).resolve() for a in doc["assets"])]
                        pid = ids[0] if len(ids) == 1 else None
                    if pid and pid in frames:
                        check_loaded_runtime(p.pid,package)
                        close_window(handle)
                        need(p.wait(timeout=20) == 0, "AntCut did not close normally")
                        return pid
                time.sleep(.2)
            raise RuntimeError(f"Real app did not import/open/submit a project frame; process exit={p.poll()}")
        finally:
            if p.poll() is None:
                p.kill(); p.wait(timeout=10)


def seed():
    base = state()
    lib = base / "旧版临时资料库"
    need(not lib.exists(), "Not a new legacy workspace")
    with tempfile.TemporaryDirectory(dir=base) as t:
        t = Path(t)
        path = t / "baseline.zip"
        with urllib.request.urlopen(urllib.request.Request(BASELINE, headers={"User-Agent": "AntCut-candidate-gate"}), timeout=180) as r, path.open("xb") as f:
            shutil.copyfileobj(r, f, length=1024*1024)
        need(path.stat().st_size == BASE_BYTES and sha(path) == BASE_SHA, "Official old release ZIP mismatch")
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                name = info.filename.replace("\\", "/")
                parts = PurePosixPath(name)
                need(not parts.is_absolute() and ".." not in parts.parts and ":" not in name and
                     not stat.S_ISLNK(info.external_attr >> 16) and parts.parts[0] == "AntCut",
                     "Malformed old release member")
            z.extractall(t)
        path.unlink()
        package = t / "AntCut"
        ids = []
        source_hash = {}
        for i, color in enumerate(("red", "blue")):
            src = base / f"旧版 素材 {i}.mp4"
            subprocess.run([package/"Helpers/ffmpeg.exe", "-nostdin","-v","error","-f","lavfi","-i",
                            f"color={color}:s=320x180:r=25:d=2","-f","lavfi","-i",
                            f"sine=frequency={440+i*220}:duration=2","-c:v","libopenh264","-pix_fmt","yuv420p",
                            "-c:a","aac","-shortest",src], check=True, env=clean_env(), timeout=40)
            source_hash[src.name] = sha(src)
            ids.append(run_app(package, lib, "0.8.8", "media", str(src)))
    need(len(set(ids)) == 2, "Old binary must create two distinct projects")
    snap = snapshot(lib)
    need(set(snap["docs"]) == set(ids) and all(len(d["clips"]) == 1 for d in snap["docs"].values()), "Bad old project fixture")
    (base/"legacy.json").write_text(json.dumps({"snapshot":snap,"sources":source_hash,"ids":ids}, ensure_ascii=False), encoding="utf-8")
    evidence("legacy-seed.json", {"version":"0.8.8","sourceReleaseSha256":BASE_SHA,"realWindowsApps":2,"projects":2})


def package_check(archive, package):
    base = state()
    build = ROOT/"build-windows"
    cache = (build/"CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    for f in ("ANTCUT_RUST_TIMELINE:BOOL=ON","ANTCUT_TARGET_PILOT:BOOL=ON","BUILD_TESTING:BOOL=ON",
              "CMAKE_GENERATOR_PLATFORM:INTERNAL=x64","VCPKG_TARGET_TRIPLET:STRING=x64-windows-static-md"):
        if f.startswith("VCPKG_"):
            need(any(re.fullmatch(r"VCPKG_TARGET_TRIPLET:(?:STRING|UNINITIALIZED)=x64-windows-static-md", l) for l in cache), f)
        else: need(f in cache, f)
    version = re.search(r"^project\(AntCut VERSION ([\d.]+)\b", (ROOT/"CMakeLists.txt").read_text(), re.M)[1]
    byname={}
    with zipfile.ZipFile(archive) as z:
        for name, (symbol, crate) in SYMBOLS.items():
            exe = name+".exe"; built = build/"Release"/exe
            info = check_pe_map(built, built.with_suffix(".map"), symbol, crate)
            # Exact bytes at each boundary: compiled EXE -> archive member -> independently unpacked.
            member = "AntCut/"+exe
            matches = [entry for entry in z.infolist() if entry.filename.replace("\\","/").lower() == member.lower()]
            need(len(matches) == 1, "Missing/duplicate archive executable")
            with z.open(matches[0]) as f: packed = digest(f)
            need(info["sha256"] == packed == sha(package/exe), "Archive or staged executable substitution")
            byname[name]=info
    evidence("package-link.json", {"version":version,"zipSha256":sha(archive),"executables":byname})
    old = json.loads((base/"legacy.json").read_text(encoding="utf-8"))
    lib = base / "旧版临时资料库"
    for pid in [*old["ids"], old["ids"][0]]:
        need(run_app(package, lib, version, "project", pid) == pid, "Wrong project on re-open")
        now = json.loads(json.dumps(snapshot(lib)))  # normalize SQLite tuples to JSON lists
        need(now == old["snapshot"], "Project clips, assets, revisions, edit history or export ledger changed at reopen")
    need(all(sha(base/name)==h for name,h in old["sources"].items()), "Source mutated")
    evidence("migration.json", {"projects":2,"candidateRealExeOpens":3,"nativeFramePerOpen":True,
             "legacySourceAndTimelineAndLedgerPreserved":True,"paths":"Unicode and spaces"})


def journey(suite,mode):
    package = Path(os.environ["ANTCUT_PACKAGED_ROOT"]).resolve(strict=True)
    required = {"ux_target": ("REAL_TIMELINE_REMOVED_ORDINAL 3","UNDO_RESTORED_3_IDS","STALE_SNAPSHOT_NO_WRITE plan","STALE_SNAPSHOT_NO_WRITE execute"),
                "ux_adaptive": ("ADAPTIVE_MODAL_NESTED_ESCAPE_FOCUS","ADAPTIVE_BOTTOM_LONG_CHOOSER_FLIP",
                                "ADAPTIVE_FULLSCREEN_AND_DOUYIN","PHASE_BACKGROUND_PROJECT_SHORTCUT_ISOLATION",
                                "PHASE_NO_READABLE_MEDIA_LOCK"),
                "ux_journeys": JOURNEY,
                "windows_candidate": ("ONE_EXPORT_JOB_AFTER_RETRY_AND_REOPEN",),
                "windows_candidate_management": ("WINDOWS_LOCAL_PROJECT_ROUND_TRIP_SAFE","PROJECT_ADVICE_AND_NEGATION_NO_WRITE",
                    "AMBIGUOUS_PROJECTS_UNTOUCHED","QUEUED_SAME_NAME_REPLACEMENT_NO_WRITE","NO_TARGET_AT_SEND_NO_LATE_GRANT","BOUND_QUEUED_PROJECT unchanged","BOUND_QUEUED_PROJECT originEdit",
                    "LATE_PROJECT_REVISION_NO_WRITE plan","LATE_PROJECT_REVISION_NO_WRITE execute",
                    "PROJECT_RECEIPT_BOUNDARY oldAck","PROJECT_RECEIPT_BOUNDARY rewindIndex",
                    "PROJECT_RECEIPT_BOUNDARY laterRestore","PROJECT_RECEIPT_BOUNDARY cancel"),
                "windows_candidate_faults": tuple("REFUSED_LOCAL_MANAGEMENT_PLAN "+s for s in ("错对象","多命令","多字段","切换后迟到"))}[suite]
    need(mode in ("offscreen","windows"), "Unsupported Qt platform")
    env = dict(os.environ)
    env["PATH"] = str(package/"Helpers")+os.pathsep+env["PATH"]
    env.pop("ANTCUT_INSPECTOR_SCREENSHOTS", None)
    run_env = dict(env, QT_QPA_PLATFORM=mode)
    if mode == "windows":
        run_env.pop("QT_QUICK_BACKEND", None)
        run_env.pop("QSG_RHI_BACKEND", None)
    fname = f"{suite}-{mode}.txt"
    report = state() / fname
    exe=package/"inspector_ui.exe"
    if suite == "windows_candidate_faults":
        # Exercise the real Studio host with a deliberately wrong *separate* helper.
        from shutil import copy2
        fault_dir=state()/("test-fault-helper-"+mode)
        fault_dir.mkdir(exist_ok=False)
        exe=Path(copy2(exe,fault_dir/"inspector_ui.exe"))
        copy2(Path(os.environ["ANTCUT_GATE_FAULT_HELPER"]).resolve(strict=True),fault_dir/"AntAssistant.exe")
        run_env["PATH"]=str(package)+os.pathsep+run_env["PATH"]
        run_env["QT_PLUGIN_PATH"]=str(package)
    p = subprocess.run([exe,"-input",ROOT/"tests"/suite,"-o",str(report)+",txt"],
                       cwd=package,env=run_env,timeout=300)
    log = report.read_text(encoding="utf-8",errors="replace")
    matched = [x for x in required if x in log]
    summary = re.search(r"Totals:\s*\d+ passed, (\d+) failed, (\d+) skipped",log)
    ok = bool(p.returncode==0 and summary and summary.groups()==("0","0") and len(matched)==len(required)
              and re.search(r"PASS\s*:.*::test_",log))
    evidence(fname+".json", {"platform":mode,"passed":ok,"code":p.returncode,
             "totals":summary.group(0) if summary else None,"observed":matched})
    if not ok:
        # No raw dumps (local paths, SDK/host inventory or project data) in uploaded evidence.
        print("\n".join(s for s in log.splitlines() if "FAIL!" in s or "Totals:" in s)[-3500:])
        raise RuntimeError("Windows journey gate failed: "+fname)


# CTest's own status is authoritative. A Qt QuickTest can exit successfully
# while skipping an inner case, so the two presentation checks must be present
# as actual PASS lines. This does not stand in for the separate visible journey.
REQUIRED_OUTPUTS = {
    "native_export_location_actual": (r"^Location regression: source control, previews, full/range AV and caption passed\s*$",),
    "fullscreen_shared_chrome_ui": (
        r"^PASS\s*:\s*[^\r\n]+::test_editorPausedTimecodeContract\(\)\s*$",
        r"^PASS\s*:\s*[^\r\n]+::test_fullscreenActualInputAndSharedStates\(\)\s*$",
    ),
    "native_douyin_pixels_ui": (r"^PASS\s*:\s*[^\r\n]+::test_actualPortraitAndLandscapeGrid\(\)\s*$",),
}


def junit(path):
    root = ET.parse(path).getroot()
    cases = root.findall(".//testcase")
    core = {"replay_store_test","replay_batch_test","timeline_gap_parity","diagnostics_test","release_update_test",
            "windows_media","home_workflow","beat_draft","request_intent","transcription_test",
            "finish_tools","source_analysis","audio_library_test","mimo_style_plan","mimo_style_verify","motion_flow"}
    core.update(REQUIRED_OUTPUTS)
    names=[c.get("name") for c in cases]
    need(core.issubset(names) and len(names)==len(set(names)), "Missing/duplicate CTest gate")
    skipped=[]
    for c in cases:
        if c.find("skipped") is not None or c.get("status") in ("notrun","disabled"):
            skipped.append(c.get("name"))
        need(c.find("failure") is None and c.find("error") is None, "CTest error: "+str(c.get("name")))
        name = c.get("name")
        if name in REQUIRED_OUTPUTS:
            need(c.get("status") == "run", "Missing executed CTest status: "+name)
            output = c.findtext("system-out", "")
            for marker in REQUIRED_OUTPUTS[name]:
                need(re.search(marker, output, re.MULTILINE) is not None, "Missing native success evidence: "+name)
    # motion_flow has a mandatory direct runtime-enabled re-run inside existing Test-Package.
    need(set(skipped).issubset({"motion_flow"}), "Unexpected skipped Windows test(s): "+str(skipped))
    return {"passed":len(names)-len(skipped),"deferredToPackage":skipped}


def cold_project(exe):
    proc=subprocess.run([str(Path(exe).resolve(strict=True))],capture_output=True,timeout=100)
    needed=["COLD_PROJECT_RECEIPT "+s for s in ("oldAck","committed","legacyAck","legacyNoAck")]
    rows=proc.stdout.decode("utf-8",errors="replace").splitlines()
    need(proc.returncode==0 and all(rows.count(r)==1 for r in needed),
         "Cold project recovery did not prove refusal of old ACK and no duplicate write")
    evidence("cold-project.json",{"passed":True,"observed":needed,"reopens":len(needed)})


def seal():
    e = state()/"evidence"
    result = junit(e/"ctest.xml")
    files = ["legacy-seed.json","package-link.json","migration.json","cold-project.json"]
    need(json.loads((e/"cold-project.json").read_text(encoding="utf-8"))["passed"],"Cold project recovery missing")
    for s in ("ux_target","ux_journeys","ux_adaptive","windows_candidate","windows_candidate_management","windows_candidate_faults"):
        for p in ("offscreen","windows"):
            f = s+"-"+p+".txt.json"
            need(json.loads((e/f).read_text(encoding="utf-8"))["passed"], "Unpassed native journey")
            files.append(f)
    g = lambda *args:subprocess.check_output(["git",*args],cwd=ROOT,text=True).strip()
    head = g("rev-parse","HEAD")
    need(head == os.environ["ANTCUT_EXPECT_SHA"] and head == os.environ["GITHUB_SHA"], "Candidate SHA mismatch")
    need(not g("diff","--name-only","HEAD","--"), "Tracked source changed during tests")
    zips=list((ROOT/"dist").glob("AntCut_*_Windows-x64.zip"))
    need(len(zips)==1, "Missing or ambiguous candidate")
    h=sha(zips[0])
    need((zips[0].with_suffix(".zip.sha256")).read_text(encoding="ascii").strip() == h+"  "+zips[0].name and
         json.loads((e/"package-link.json").read_text(encoding="utf-8"))["zipSha256"] == h,"Final ZIP hash changed")
    evidence("gate.json", {"sourceSha":head,"sourceTree":g("rev-parse","HEAD^{tree}"),
             "run":os.environ["GITHUB_RUN_ID"],"attempt":os.environ["GITHUB_RUN_ATTEMPT"],
             "os":platform.platform(),"rust":subprocess.check_output(["rustc","-vV"],text=True).strip(),
             "qt":"6.9.3","flags":{"ANTCUT_RUST_TIMELINE":"ON","ANTCUT_TARGET_PILOT":"ON"},
             "zip":{"name":zips[0].name,"size":zips[0].stat().st_size,"sha256":h},
             "evidenceHashes":{f:sha(e/f) for f in files},"ctest":result,"historicalVersion":"0.8.8",
             "coverage":"Hosted Windows x64 software/OS paths only; physical GPU, audio and IME not attested."})


def main():
    need(sys.platform == "win32" and os.environ.get("GITHUB_ACTIONS") == "true" and os.environ.get("RUNNER_OS")=="Windows",
         "Requires an ephemeral Windows GitHub runner (not a user's normal desktop)")
    need(os.environ.get("RUNNER_ENVIRONMENT")=="github-hosted", "Do not seed/download/test on a self-hosted desktop")
    parser=argparse.ArgumentParser()
    parser.add_argument("action",choices=("legacy-seed","verify-package","journey","cold-project","seal"))
    parser.add_argument("paths",nargs="*")
    a=parser.parse_args()
    if a.action == "verify-package":
        package_check(*(Path(p).resolve(strict=True) for p in a.paths))
    else: {"legacy-seed":seed,"journey":journey,"cold-project":cold_project,"seal":seal}[a.action](*a.paths)


if __name__=="__main__": main()
