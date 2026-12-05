"""Run against the Mac AntAssistant. The fixtures require ffmpeg and Pillow."""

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


def learn(worker, video, folder):
    request = json.dumps({"op": "learn", "path": str(video), "dimensions": ["caption"], "cacheDir": str(folder)})
    response = subprocess.run([worker], input=request, text=True, capture_output=True, timeout=60, check=True)
    return json.loads(response.stdout)


def close_color(actual, expected, tolerance=42):
    return max(abs(a - b) for a, b in zip(bytes.fromhex(actual[1:]), bytes.fromhex(expected[1:]))) <= tolerance


with TemporaryDirectory() as tmp:
    folder = Path(tmp)
    worker = sys.argv[1]
    for name, y, fill, stroke in [("bottom", 650, "#fff200", "#050505"),
                                  ("top", 75, "#182740", "#faf8ed")]:
        result = learn(worker, fixture(folder, name, y, fill, stroke), folder)
        look = result["style"]["captionStyle"]
        assert look["verticalAlign"] == name and abs(look["captionX"] - 0.5) < 0.02, look
        assert abs(look["captionY"] - y / 720) < 0.025, look
        assert close_color(look["color"], fill), look
        assert look["outlineEnabled"] and close_color(look["outlineColor"], stroke), look
    for name, y in [("overlay-only", None), ("persistent", 650)]:
        result = learn(worker, fixture(folder, name, y), folder)
        assert "稳定的字幕样式" in result.get("error", ""), result

print("Mac reference caption learning passed")
