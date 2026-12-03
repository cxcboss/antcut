"""Stage the pinned arm64 FFmpeg executable and its license in a macOS application."""
from pathlib import Path
from io import BytesIO
from zipfile import ZipFile
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

WHEEL_URL = ("https://files.pythonhosted.org/packages/dc/4d/6dd3d55215c69761ffcdd5042ac761cc8b70f2777f363e0e7850336523d0/"
             "imageio_ffmpeg-0.8.2-py3-none-macosx_12_0_arm64.whl")
WHEEL_HASH = "113f7c0b6ea4bbc67005ddb0d8b63ed27a35b01c13c79ea9c459442f627aa4f3"
BINARY_HASH = "591260c945d0eef150e3bf82b0ef988bd36a9cecc18ff05d6679617159f0a95e"
GPL_URL = "https://raw.githubusercontent.com/FFmpeg/FFmpeg/n9.0/COPYING.GPLv2"
GPL_HASH = "8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643"

def download(cache, url, checksum):
    target=cache/checksum
    if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest()==checksum:
        return target.read_bytes()
    with tempfile.NamedTemporaryFile(dir=cache) as f:
        subprocess.run(["/usr/bin/curl","--proto","=https","--proto-redir","=https",
                        "--retry","2","--fail","--silent","--show-error","--location",
                        "--output",f.name,url],check=True)
        data=Path(f.name).read_bytes()
    if hashlib.sha256(data).hexdigest()!=checksum:
        raise ValueError("发布文件 SHA-256 校验失败 "+url)
    target.write_bytes(data)
    return data

def main():
    app=Path(sys.argv[1]).resolve()
    if not (app/"Contents/Info.plist").is_file():
        raise ValueError("需要现有 macOS 应用目录")
    cache=Path.home()/"Library/Caches/AntCutSDK/ffmpeg-9.0"
    cache.mkdir(parents=True,exist_ok=True)
    wheel=ZipFile(BytesIO(download(cache,WHEEL_URL,WHEEL_HASH)))
    binary=wheel.read("imageio_ffmpeg/binaries/ffmpeg-macos-aarch64-v9.0")
    if hashlib.sha256(binary).hexdigest()!=BINARY_HASH:
        raise ValueError("FFmpeg 文件校验失败")
    exe=app/"Contents/Helpers/ffmpeg"
    notice=app/"Contents/Resources/ThirdParty/FFmpeg"
    exe.parent.mkdir(parents=True,exist_ok=True)
    notice.mkdir(parents=True,exist_ok=True)
    exe.write_bytes(binary)
    exe.chmod(0o755)
    (notice/"COPYING.GPLv2").write_bytes(download(cache,GPL_URL,GPL_HASH))
    (notice/"imageio-license.txt").write_bytes(wheel.read("imageio_ffmpeg-0.8.2.dist-info/licenses/LICENSE"))
    (notice/"source.txt").write_text(
        "FFmpeg 9.0, Apple Silicon. GPL version 2 or later.\n"
        "FFmpeg source: https://github.com/FFmpeg/FFmpeg/tree/n9.0\n"
        "Binary distribution: https://pypi.org/project/imageio-ffmpeg/0.8.2/\n"
        "Packaging source: https://github.com/imageio/imageio-ffmpeg\n"
        "Upstream binary distribution and build provenance: https://github.com/imageio/imageio-binaries\n"
        "Build configuration:\n"+subprocess.check_output([exe,"-hide_banner","-buildconf"],stderr=subprocess.STDOUT,text=True))
    print(exe)

if __name__=="__main__":
    main()
