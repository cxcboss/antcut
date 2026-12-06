"""Run against the Mac AntAssistant. The fixtures require ffmpeg and Pillow."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from PIL import Image, ImageDraw, ImageFont


def fixture(folder, name, y=None, fill="#fff200", stroke="#050505"):
    scene = folder / name
    scene.mkdir()
    font_path = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"
    subtitle_font = ImageFont.truetype(font_path, 47)
    badge_font = ImageFont.truetype(font_path, 28)
    backgrounds = ["#dedce9", "#8daabf", "#e9d9b8", "#b9bcc8"]
    lines = ["Open the box", "Pick the card", "Try this figure", "Show the result"]
    for index in range(8):
        frame = Image.new("RGB", (1280, 720), backgrounds[index % 4])
        drawing = ImageDraw.Draw(frame)
        drawing.text((1269, 360), f"BOX {index + 11}", font=badge_font, fill="#d50000",
                     stroke_width=2, stroke_fill="white", anchor="rm")
        if y is not None:
            line = "Please subscribe" if name == "persistent" else lines[index // 2]
            drawing.text((640, y), line, font=subtitle_font, fill=fill, stroke_width=5,
                         stroke_fill=stroke, anchor="mm")
        frame.save(scene / f"{index}.png")
    video = folder / f"{name}.mp4"
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-framerate", "1", "-i", str(scene / "%d.png"),
                    "-vf", "fps=10", "-c:v", "libx264", "-pix_fmt", "yuv420p", str(video)], check=True)
    return video


def learn(worker, video, folder, cloud):
    request = json.dumps({"op": "learn", "path": str(video), "dimensions": ["caption"], "cacheDir": str(folder),
                          "connection": {"kind": "api", "model": video.stem, "endpoint": cloud, "vision": True}})
    response = subprocess.run([worker], input=request, text=True, capture_output=True, timeout=60, check=True)
    return json.loads(response.stdout)


def close_color(actual, expected, tolerance=42):
    return max(abs(a - b) for a, b in zip(bytes.fromhex(actual[1:]), bytes.fromhex(expected[1:]))) <= tolerance


class CloudCaptions(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_POST(self):
        payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        parts = payload["messages"][1]["content"]
        frames = json.loads(parts[0]["text"])["frames"]
        assert len(frames) == len(parts) - 1
        rows = []
        video = payload["model"]
        y = 75 if video == "top" else 650
        for frame in frames:
            if video == "overlay-only":
                continue
            index = min(3, frame["atMs"] // 2000)
            line = "Please subscribe" if video == "persistent" else ["Open the box", "Pick the card", "Try this figure", "Show the result"][index]
            rows.append({"frame": frame["frame"], "role": "dialogue", "text": line,
                         "box": {"left": .32, "right": .68, "top": (y - 22) / 720, "bottom": (y + 22) / 720}})
        body = json.dumps({"choices": [{"message": {"content": json.dumps({"summary": "字幕", "captions": rows})}}]}).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


with TemporaryDirectory() as tmp, ThreadingHTTPServer(("127.0.0.1", 0), CloudCaptions) as server:
    Thread(target=server.serve_forever, daemon=True).start()
    cloud = f"http://127.0.0.1:{server.server_port}/v1"
    folder = Path(tmp)
    worker = sys.argv[1]
    for name, y, fill, stroke in [("bottom", 650, "#fff200", "#050505"),
                                  ("top", 75, "#182740", "#faf8ed")]:
        result = learn(worker, fixture(folder, name, y, fill, stroke), folder, cloud)
        look = result["style"]["captionStyle"]
        assert look["verticalAlign"] == name and abs(look["captionX"] - 0.5) < 0.02, look
        assert abs(look["captionY"] - y / 720) < 0.025, look
        assert close_color(look["color"], fill), look
        assert look["outlineEnabled"] and close_color(look["outlineColor"], stroke), look
    for name, y in [("overlay-only", None), ("persistent", 650)]:
        result = learn(worker, fixture(folder, name, y), folder, cloud)
        assert "稳定字幕" in result.get("error", ""), result
    server.shutdown()

print("Mac reference caption learning passed")
