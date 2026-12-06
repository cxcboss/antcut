"""Exercise the portable worker against synthetic caption candidates over loopback."""

import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread


def check(executable, folder):
    video = folder / "subtitle-lanes.mp4"
    filters = []
    for y, color in [(58, "lime"), (390, "yellow")]:
        # Localized glyph-like strokes, including a dark border, on a blue background.
        for x in range(83, 240, 23):
            filters += [f"drawbox={x}:{y}:17:16:0x101010:t=fill",
                        f"drawbox={x + 3}:{y + 3}:11:10:{color}:t=fill"]
    filters += ["drawbox=249:220:55:40:white:t=fill", "drawbox=253:224:47:32:red:t=fill"]
    subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=0x30537c:s=320x480:r=10:d=5",
        "-vf", ",".join(filters), "-c:v", "libx264", "-pix_fmt", "yuv420p", str(video),
    ], check=True)

    def caption(frame, text, box, color, stroke):
        return {"frame": frame, "text": text, "lineCount": 1,
                "box": dict(zip(("left", "top", "right", "bottom"), box)),
                "color": color, "outlineEnabled": True, "outlineColor": stroke, "outlineWidthRatio": 0.008}

    class Fixture(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            packet = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            parts = packet["messages"][1]["content"]
            if "referenceText" in parts[0]["text"]:
                answer = {"summary": "合成回归素材", "writingRules": ["使用观察式旁白"],
                          "examples": [{"frame": 0, "scene": "合成画面", "reason": "保持节奏"}]}
                observed = json.loads(parts[0]["text"])["referenceText"]
                if observed:
                    answer["writingExample"] = observed
            else:
                self.server.caption_requests += 1
                rows = []
                for index in range(len(parts) - 1):
                    # The historical bug chose this first, repeated badge in every frame.
                    name = ("合成角标", "合成 角标！", "合成角标。")[index % 3]
                    rows.append(caption(index, name, (.77, .45, .96, .55), "#FF0000", "#FFFFFF"))
                    rows.append(caption(index, f"竖排花字{index}", (.04, .40, .10, .66), "#FFFFFF", "#101010"))
                    hud = caption(index, f"界面提示{index}", (.04, .24, .56, .28), "#FF0000", "#FFFFFF")
                    rows.append(dict(hud, role="overlay"))
                    if packet["model"] in {"bottom", "ambiguous", "background-color"} and index not in {0, 4}:
                        # Some samples have no dialogue; the badge remains visible.
                        fill = "#30537C" if packet["model"] == "background-color" else "#FFFF00"
                        rows.append(caption(index, f"请观察物体 {index}", (.25, .81, .77, .85), fill, "#101010"))
                    if packet["model"] in {"top", "ambiguous"} and index not in {0, 4}:
                        rows.append(caption(index, f"颜色发生变化 {index}", (.25, .12, .77, .16), "#00FF00", "#101010"))
                answer = {"captions": rows}
            response = json.dumps({"choices": [{"message": {"content": json.dumps(answer)}}]}).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(response)))
            self.end_headers()
            self.wfile.write(response)

    starting_look = {"captionX": .38, "captionY": .49, "color": "#123456", "outlineEnabled": False}
    with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        server.caption_requests = 0
        Thread(target=server.serve_forever, daemon=True).start()
        route = {"kind": "api", "endpoint": f"http://127.0.0.1:{server.server_port}/v1", "vision": True}

        def learn(model):
            request = {"op": "learn", "path": str(video), "dimensions": ["caption", "writing"],
                       "style": {"captionStyle": starting_look, "learnedWritingExample": "保留原文案"},
                       "connection": dict(route, model=model), "cacheDir": str(folder)}
            result = subprocess.run([executable], input=json.dumps(request).encode(), capture_output=True,
                                    timeout=45, check=True)
            output = json.loads(result.stdout)
            assert not output.get("error"), output
            return output

        try:
            for model, y, fill, line in [("bottom", .83, "#ffff00", "请观察物体"),
                                         ("top", .14, "#00ff00", "颜色发生变化")]:
                style = learn(model)["style"]
                look = style["captionStyle"]
                assert abs(look["captionX"] - .51) < .02 and abs(look["captionY"] - y) < .02, look
                measured = bytes.fromhex(look["color"][1:])
                assert all(abs(a - b) < 35 for a, b in zip(measured, bytes.fromhex(fill[1:]))), look
                assert look["outlineEnabled"] and max(bytes.fromhex(look["outlineColor"][1:])) < 50, look
                assert line in style["learnedWritingExample"] and "合成角标" not in style["learnedWritingExample"], style
            look = learn("background-color")["style"]["captionStyle"]
            assert abs(look["captionY"] - .83) < .02, look
            assert look["color"] == starting_look["color"] and not look["outlineEnabled"], look
            for model in ("ambiguous", "decorations-only"):
                result = learn(model)
                assert result["style"]["captionStyle"] == starting_look, result
                assert result["style"]["learnedWritingExample"] == "保留原文案", result
                assert "稳定的烧录字幕" in result["notice"], result
            assert server.caption_requests == 5, server.caption_requests
        finally:
            server.shutdown()


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 tests/portable_caption_learning.py path/to/portable-worker")
    with TemporaryDirectory(prefix="ant-portable-caption-") as tmp:
        check(str(Path(sys.argv[1]).resolve()), Path(tmp))
    print("Portable caption lanes, measured appearance and ambiguity fallback passed")
