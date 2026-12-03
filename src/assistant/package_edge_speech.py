"""Stage the pinned Node.js runtime and the Microsoft speech adapter."""
from pathlib import Path
import io
import shutil
import subprocess
import sys
import tarfile

from package_media import download

BASE = "node-v24.23.0-darwin-arm64"
URL = "https://nodejs.org/dist/v24.23.0/" + BASE + ".tar.xz"
SHA256 = "4826b81554389e505b393282725544a0dbf3604701d6a1f3701810632200c017"

app = Path(sys.argv[1])
source = Path(__file__).resolve().parents[2] / "mac/EdgeSpeech"
target = app / "Contents/Resources/EdgeSpeech"
target.mkdir(parents=True, exist_ok=True)
for name in ("package.json", "package-lock.json", "speak.cjs"):
    shutil.copyfile(source / name, target / name)
subprocess.run(["npm", "--prefix", str(target), "ci", "--omit=dev", "--ignore-scripts", "--no-audit", "--no-fund"],
               check=True)
cache = Path.home() / "Library/Caches/AntCutSDK/node-v24.23.0"
cache.mkdir(parents=True, exist_ok=True)
with tarfile.open(fileobj=io.BytesIO(download(cache, URL, SHA256))) as archive:
    executable = app / "Contents/Helpers/node"
    executable.write_bytes(archive.extractfile(BASE + "/bin/node").read())
    executable.chmod(0o755)
    (target / "node-license.txt").write_bytes(archive.extractfile(BASE + "/LICENSE").read())
