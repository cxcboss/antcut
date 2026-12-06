"""Run the packaged Windows assistant's offline detector on synthetic media (also portable on macOS)."""
import json
import subprocess
import sys
from pathlib import Path


def main(worker, check_ollama=False):
    fixtures = Path(__file__).parent / "fixtures"
    movie = fixtures / "local-vision-captions.mp4"
    clock = fixtures / "local-vision-clock.jpg"

    def invoke(op, path, **request):
        proc = subprocess.run([str(worker)], input=json.dumps(dict(op=op, path=str(path), **request)).encode(),
                              capture_output=True, check=True, timeout=120)
        reply = json.loads(proc.stdout)
        assert not reply.get("error"), (reply, proc.stderr.decode(errors="replace"))
        return reply

    def observe(path, kind, start, end):
        interval = dict(startMs=start, endMs=end)
        sampling = dict(samples=[dict(**interval, sampleMs=(start + end) // 2)], maxEdge=640)
        reply = invoke("analyze", path, assetKind=kind, sourceRanges=[interval], sampling=sampling)
        assert reply["usage"]["remoteRequests"] == 0, reply
        segment, = reply["analysis"]["segments"]
        assert start <= segment["sampleMs"] < end and "Tesseract" in segment["visualProvider"], segment
        return segment

    # The clock face is drawn from simple geometric primitives; it contains no name or object label.
    assert "clock" in observe(clock, "image", 0, 1000)["description"].lower()
    caption = observe(movie, "video", 2000, 4000)
    assert "TURNTHEPAGE" in "".join(c for c in " ".join(caption["ocr"]) if c.isalpha()), caption
    # Only two of the three yellow subtitles are inside the enabled source range.
    reply = invoke("learn", movie, sourceRanges=[dict(startMs=0, endMs=4000)],
                   dimensions=["caption", "writing"], style={})
    style = reply["style"]
    look = style["captionStyle"]
    assert .45 < look["captionX"] < .55 and .8 < look["captionY"] < .9, look
    assert .06 < look["fontSizeRatio"] < .13 and look["verticalAlign"] == "bottom", look
    r, g, b = bytes.fromhex(look["color"][1:])
    assert min(r, g) > 200 and b < 50, look
    assert look["outlineEnabled"] and max(bytes.fromhex(look["outlineColor"][1:])) < 55, look
    assert .003 < look["outlineWidthRatio"] < .02, look
    text = style["learnedWritingExample"]
    assert "OPEN THE BOOK" in text and "TURN THE PAGE" in text, text
    assert "CLOSE" not in text and "STUDIO" not in text, text
    print("Offline object classification, timed OCR and scoped caption appearance passed")
    if check_ollama:
        scope = dict(startMs=2000, endMs=4000)
        reply = invoke("analyze", movie, assetKind="video", sourceRanges=[scope],
                       sampling=dict(samples=[dict(**scope, sampleMs=2500)], maxEdge=640),
                       connection=dict(kind="local", vision=True, visionModel="qwen3-vl:2b",
                                       visionEndpoint="http://127.0.0.1:11438/v1"))
        segment, = reply["analysis"]["segments"]
        assert segment["description"] and segment["visualProvider"] == "qwen3-vl:2b", reply
        assert reply["usage"]["output"] > 0 and reply["usage"]["remoteRequests"] == 0, reply
        print("Local Ollama frame inference passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), "--ollama" in sys.argv[2:])
