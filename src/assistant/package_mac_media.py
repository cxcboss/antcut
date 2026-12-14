"""Stage the exact verified Apple Silicon media pair; never fall back to PATH."""
from pathlib import Path
import hashlib
import os
import sys

# Upstream FFmpeg 9.0.3, Xcode 27.2, macOS 15.0. These pins identify
# pre-signing executable bytes. Verify signed bundles separately.
PINS = {
  "COPYING.LGPLv2.1": [
    26517,
    "246041b6ecf9bc32d718a62c57877c78b5eb397b6467e74ed7ae2626ab189c30"
  ],
  "LICENSE.md": [
    4346,
    "2e1d16c72fd74e12063776371da757322f8b77589386532f4fd8634bde7de1af"
  ],
  "ffmpeg": [
    10894168,
    "2ecd849f020eb60aaf69c7f55dea470ea5265799dfa08ffd621104c9fb491711"
  ],
  "ffmpeg-9.0.3.tar.xz": [
    12088292,
    "ca9648b3add91f598ae8fecdddc18d8e58adc210efff22fd14a3ed39664aa7da"
  ],
  "ffmpeg-9.0.3.tar.xz.asc": [
    520,
    "f3bf04dd2abbc2c2ae6b679eac26164ed44e410da2c6406671003a1b41b19c33"
  ],
  "ffprobe": [
    10675848,
    "8a47b37d312a8fec6b4481db94bf1b39ce3f53116c16a0942ad0d7fd70b175cd"
  ],
  "source.txt": [
    4096,
    "b2b9b9aa4e182d901966a0f986100056039e4c3f9126deba8dc59bae1fe44405"
  ]
}


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def stage(bundle, supply):
    require(bundle.is_absolute() and supply.is_absolute() and bundle.resolve() == bundle and
            supply.resolve() == supply and bundle.is_dir() and supply.is_dir() and
            (bundle / "Contents/Info.plist").is_file(), "需指定应用及媒体目录")
    media = {}
    for name, (size, digest) in PINS.items():
        file = supply / name
        require(file.is_file() and not file.is_symlink() and file.stat().st_nlink == 1 and
                file.stat().st_size == size, "媒体文件不完整")
        blob = file.read_bytes()
        require(len(blob) == size and hashlib.sha256(blob).hexdigest() == digest, "媒体文件校验失败")
        media[name] = blob
    helpers = bundle / "Contents/Helpers"
    notices = bundle / "Contents/Resources/ThirdParty/FFmpeg"
    for folder in (helpers, notices):
        require(folder.resolve() == folder and
                (not folder.exists() or folder.is_dir()), "包内目录无效")
    # A fresh staging bundle may not carry a stale or imported executable.
    require(not notices.exists() and all(not (helpers / k).exists() and
            not (helpers / k).is_symlink() for k in ("ffmpeg", "ffprobe")), "媒体目录已存在")
    helpers.mkdir(exist_ok=True)
    notices.mkdir(parents=True)
    for name, blob in media.items():
        code = name in ("ffmpeg", "ffprobe")
        file = (helpers if code else notices) / name
        with file.open("xb") as stream:
            stream.write(blob)
        file.chmod(0o755 if code else 0o644)
        require(hashlib.sha256(file.read_bytes()).hexdigest() == PINS[name][1], "媒体复制失败")


if __name__ == "__main__":
    require(len(sys.argv) == 2 and os.environ.get("ANTCUT_MAC_MEDIA_RUNTIME"), "缺少已核媒体包")
    stage(Path(sys.argv[1]).resolve(), Path(os.environ["ANTCUT_MAC_MEDIA_RUNTIME"]))
