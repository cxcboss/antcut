"""Check the published update using actual source from each release tag."""

import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile
import urllib.request


ROOT = Path(__file__).resolve().parents[1]
TAG = re.compile(r"v(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}")
REPOSITORY = "https://api.github.com/repos/cxcboss/antcut"


def source(tag, path):
    return subprocess.check_output(["git", "show", f"refs/tags/{tag}:{path}"], cwd=ROOT)


def extract_client(tag, destination):
    version = tag[1:]
    project = source(tag, "CMakeLists.txt").decode()
    if not re.search(r"^project\(AntCut VERSION " + re.escape(version) + r"\s", project, re.M):
        raise ValueError(f"Project version at {tag} disagrees with its tag")
    destination.mkdir()
    updater = source(tag, "src/update.cpp")
    (destination / "update.cpp").write_bytes(updater)
    (destination / "update.h").write_bytes(source(tag, "src/update.h"))
    (destination / "version.txt").write_text(version, encoding="ascii")
    if b'#include "core/diagnostics.h"' in updater:
        (destination / "core").mkdir()
        for name in ("diagnostics.cpp", "diagnostics.h"):
            (destination / "core" / name).write_bytes(source(tag, "src/core/" + name))


def published_asset(tag, platform_name):
    request = urllib.request.Request(REPOSITORY + "/releases/latest", headers={"User-Agent": "AntCut-Release-Check"})
    with urllib.request.urlopen(request, timeout=30) as response:
        release = json.load(response)
    if release["tag_name"] != tag or release["draft"] or release["prerelease"]:
        raise ValueError(f"{tag} is not the latest public stable release")
    name = f"AntCut_{tag[1:]}_{platform_name}.zip"
    matches = [a for a in release["assets"] if a["name"] == name and a["state"] == "uploaded"]
    if len(matches) != 1:
        raise ValueError(f"Expected a single published asset named {name}")
    asset = matches[0]
    digest = re.fullmatch(r"sha256:([0-9a-f]{64})", asset.get("digest") or "")
    if not digest or not 0 < asset["size"] <= 2 * 1024**3:
        raise ValueError(f"Invalid size or SHA-256 for {name}")
    print(f"Checking {name}, {asset['size']} bytes, SHA-256 {digest[1]}", flush=True)
    return str(asset["size"]), digest[1]


def main(previous, current):
    if not all(TAG.fullmatch(tag) for tag in (previous, current)):
        raise ValueError("Both tags must be in vX.Y.Z format")
    if tuple(map(int, previous[1:].split("."))) >= tuple(map(int, current[1:].split("."))):
        raise ValueError("The previous tag must be older than the current tag")
    target_platform = {("Windows", "amd64"): "Windows-x64", ("Darwin", "arm64"): "macOS-arm64"}.get(
        (platform.system(), platform.machine().lower()))
    if not target_platform:
        raise ValueError("Use a Windows x64 or macOS arm64 host")
    size, digest = published_asset(current, target_platform)
    with tempfile.TemporaryDirectory(prefix="antcut-update-") as tmp:
        work = Path(tmp)
        build = work / "build"
        for name, tag in (("previous", previous), ("current", current)):
            extract_client(tag, work / name)
        configure = ["cmake", "-S", str(ROOT / "tests/live_update"), "-B", str(build), "-G", "Ninja",
                     "-DCMAKE_BUILD_TYPE=Release", f"-DCLIENT_DIR:PATH={work.as_posix()}"]
        sdk = os.environ.get("QT_ROOT_DIR") or os.environ.get("ANT_QT_PREFIX")
        if not sdk and not os.environ.get("CMAKE_PREFIX_PATH") and platform.system() == "Darwin":
            cached = Path.home() / "Library/Caches/AntCutSDK/6.9.3/macos"
            if cached.is_dir():
                sdk = str(cached)
        if sdk:
            configure.append(f"-DCMAKE_PREFIX_PATH={Path(sdk).as_posix()}")
        subprocess.run(configure, check=True)
        subprocess.run(["cmake", "--build", str(build), "--config", "Release"], check=True)
        ext = ".exe" if platform.system() == "Windows" else ""
        for name, tag in (("previous", previous), ("current", current)):
            subprocess.run([str(build / "bin" / (name + ext)), "--verify-release", tag[1:], current[1:], size, digest],
                           check=True, timeout=510)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("Usage: python3 scripts/verify-release-update.py PREVIOUS_TAG CURRENT_TAG")
    main(*sys.argv[1:])
