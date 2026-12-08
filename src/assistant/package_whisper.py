"""Bundle offline timed speech recognition in the arm64 application."""
from io import BytesIO
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

from package_media import download

source_url = "https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/refs/tags/v1.8.3"
source_hash = "870ba21409cdf66697dc4db15ebdb13bc67037d76c7cc63756c81471d8f1731a"
model_url = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/ggml-tiny.bin"
license_url = "https://raw.githubusercontent.com/openai/whisper/v20250625/LICENSE"
license_hash = "b5d65a59060e68c4ff940e1eddfa6f94b2d68fdf58ed7f4dd57721c997e35e9d"
model_hash = "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21"
source_study_model_url = "https://huggingface.co/ggerganov/whisper.cpp/resolve/f281eb45af861ab5e5297d23694b7d46e090c02c/ggml-small-q5_1.bin"
source_study_model_hash = "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"


def main():
    app, deployment = Path(sys.argv[1]), sys.argv[2]
    cache = Path.home() / "Library/Caches/AntCutSDK/whisper.cpp-1.8.3"
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        with tarfile.open(fileobj=BytesIO(download(cache, source_url, source_hash))) as archive:
            archive.extractall(tmp, filter="data")
        root = Path(tmp) / "whisper.cpp-1.8.3"
        build = Path(tmp) / "build"
        subprocess.run(["cmake", "-G", "Ninja", "-S", root, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                        "-DBUILD_SHARED_LIBS=OFF", "-DWHISPER_BUILD_TESTS=OFF", "-DWHISPER_BUILD_SERVER=OFF",
                        "-DGGML_NATIVE=OFF", "-DGGML_METAL=OFF", "-DGGML_BLAS=OFF", "-DGGML_OPENMP=OFF",
                        "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=" + deployment], check=True)
        subprocess.run(["cmake", "--build", build, "--target", "whisper-cli", "--parallel", "6"], check=True)
        shutil.copy2(build / "bin/whisper-cli", app / "Contents/Helpers/whisper-cli")
        notices = app / "Contents/Resources/ThirdParty/Whisper"
        notices.mkdir(parents=True, exist_ok=True)
        shutil.copy2(root / "LICENSE", notices / "LICENSE.txt")
        (notices / "model-LICENSE.txt").write_bytes(download(cache, license_url, license_hash))
        (notices / "source.txt").write_text(source_url + "\n" + model_url + "\n" + source_study_model_url + "\nhttps://github.com/openai/whisper/blob/main/LICENSE\n")
    models = app / "Contents/Resources/models"
    models.mkdir(parents=True, exist_ok=True)
    (models / "ggml-tiny.bin").write_bytes(download(cache, model_url, model_hash))
    (models / "ggml-small-q5_1.bin").write_bytes(download(cache, source_study_model_url, source_study_model_hash))


if __name__ == "__main__":
    main()
