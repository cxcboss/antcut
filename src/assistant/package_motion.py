"""Stage the pinned HyperFrames renderer in the Apple Silicon application."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from package_media import download


CHROME_VERSION = "158.0.8127.107"
CHROME_NAME = "chrome-headless-shell-mac-arm64"
CHROME_SHA = "9ab7c86e4bee7ad5d0d6ae4eb7f23ebf82392cb404ed1e92664095bd152265e7"
CHROME_URL = f"https://storage.googleapis.com/chrome-for-testing-public/{CHROME_VERSION}/mac-arm64/{CHROME_NAME}.zip"


def main():
    app = Path(sys.argv[1]).resolve()
    source = Path(__file__).resolve().parents[2] / "motion"
    runtime = app / "Contents/Resources/Motion"
    runtime.mkdir(exist_ok=True)
    for name in ("package.json", "package-lock.json", "composition.mjs", "render.mjs", "HyperFrames-LICENSE.txt"):
        shutil.copyfile(source / name, runtime / name)
    subprocess.run(["npm", "ci", "--omit=dev", "--ignore-scripts", "--no-audit", "--no-fund"], cwd=runtime, check=True)
    cache = Path.home() / "Library/Caches/AntCutSDK/chrome-headless-shell"
    cache.mkdir(parents=True, exist_ok=True)
    archive = download(cache, CHROME_URL, CHROME_SHA)
    with tempfile.TemporaryDirectory(dir=runtime) as work:
        scratch = Path(work)
        zip_path = scratch / f"{CHROME_NAME}.zip"
        zip_path.write_bytes(archive)
        subprocess.run(["/usr/bin/ditto", "-x", "-k", zip_path, scratch], check=True)
        (scratch / CHROME_NAME).rename(runtime / "browser")
    (runtime / "source.txt").write_text(f"https://github.com/heygen-com/hyperframes\n{CHROME_URL}\n")


if __name__ == "__main__":
    main()
