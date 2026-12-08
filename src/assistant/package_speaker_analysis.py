"""Bundle offline speaker analysis and verified weights with the Mac application."""
from io import BytesIO
from pathlib import Path
import sys
import tarfile

from package_media import download


ROOT = "https://github.com/k2-fsa/sherpa-onnx/releases/download/"
RUNTIME = "sherpa-onnx-v2.0.3-osx-arm64-shared-no-tts"
SEGMENTATION = "sherpa-onnx-pyannote-segmentation-3-0"
RUNTIME_URL = ROOT + "v2.0.3/" + RUNTIME + ".tar.bz2"
SEGMENTATION_URL = ROOT + "speaker-segmentation-models/" + SEGMENTATION + ".tar.bz2"
EMBEDDING_URL = ROOT + "speaker-recongition-models/3dspeaker_speech_eres2net_base_sv_zh-cn_3dspeaker_16k.onnx"
EMBEDDING_LICENSE = "https://raw.githubusercontent.com/modelscope/3D-Speaker/b6ea24f428a178c02b7ef9d6900569050448c8a1/LICENSE"
SHERPA_LICENSE = "https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v2.0.3/LICENSE"


def asset(archive, member, target):
    with archive.extractfile(member) as payload:
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(payload.read())


def main():
    contents = Path(sys.argv[1]) / "Contents"
    cache = Path.home() / "Library/Caches/AntCutSDK/speaker-analysis"
    cache.mkdir(parents=True, exist_ok=True)
    helper = contents / "Helpers/SpeakerDiarization"
    models = contents / "Resources/models"
    models.mkdir(parents=True, exist_ok=True)
    notices = contents / "Resources/ThirdParty/SpeakerAnalysis"

    runtime = download(cache, RUNTIME_URL, "611aee84500fbc8a1295c05c15afeefa74380602ddc1a212e8a703cfe76981fd")
    with tarfile.open(fileobj=BytesIO(runtime)) as archive:
        for name in ("bin/sherpa-onnx-offline-speaker-diarization", "lib/libonnxruntime.dylib"):
            asset(archive, RUNTIME + "/" + name, helper / name)
            (helper / name).chmod(0o755)
    segmentation = download(cache, SEGMENTATION_URL, "24615ee884c897d9d2ba09bb4d30da6bb1b15e685065962db5b02e76e4996488")
    with tarfile.open(fileobj=BytesIO(segmentation)) as archive:
        asset(archive, SEGMENTATION + "/model.int8.onnx", models / "pyannote-speakers.onnx")
        asset(archive, SEGMENTATION + "/LICENSE", notices / "pyannote-LICENSE.txt")
    (models / "3dspeaker.onnx").write_bytes(download(cache, EMBEDDING_URL, "f1ee61be04000b50392a63442e5dd9feaea7e81dddd494d3647cf1c3d88a1498"))
    (notices / "3dspeaker-LICENSE.txt").write_bytes(download(cache, EMBEDDING_LICENSE, "c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4"))
    (notices / "sherpa-LICENSE.txt").write_bytes(download(cache, SHERPA_LICENSE, "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"))
    (notices / "source.txt").write_text("\n".join((RUNTIME_URL, SEGMENTATION_URL, EMBEDDING_URL, EMBEDDING_LICENSE,
        SHERPA_LICENSE, "https://github.com/microsoft/onnxruntime/blob/main/LICENSE")) + "\n")


if __name__ == "__main__":
    main()
