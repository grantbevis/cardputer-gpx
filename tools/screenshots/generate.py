"""Compile the shared Cardputer UI and export integer-scaled RGB screenshots."""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
IMAGES = ROOT / "docs/images"
WIDTH, HEIGHT = 240, 135


def font_dir():
    version = re.search(r"m5stack/M5GFX@([\d.]+)", (ROOT / "platformio.ini").read_text())[1]
    for lib in (ROOT / ".pio/libdeps/m5cardputer-adv").glob("M5GFX*"):
        manifest = lib / "library.json"
        if manifest.exists() and json.loads(manifest.read_text())["version"] == version:
            return lib / "src/lgfx/Fonts"
    raise SystemExit(f"Install M5GFX {version} first with pio pkg install -e m5cardputer-adv")


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(rgb, scale):
    if len(rgb) != WIDTH * HEIGHT * 3:
        raise ValueError("Invalid framebuffer length")
    rows = bytearray()
    for y in range(HEIGHT):
        start = y * WIDTH * 3
        row = b"".join(rgb[i:i+3] * scale for i in range(start, start + WIDTH * 3, 3))
        rows.extend((b"\0" + row) * scale)
    header = struct.pack(">IIBBBBB", WIDTH * scale, HEIGHT * scale, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def matches(path, expected):
    # Different zlib versions may produce different bytes for identical scanlines.
    if not path.is_file():
        return False
    actual = path.read_bytes()
    if actual[:33] != expected[:33] or actual[-12:] != expected[-12:]:
        return False
    try:
        payload = actual[41:-16]
        return (actual[33:-12] == chunk(b"IDAT", payload) and
                zlib.decompress(payload) == zlib.decompress(expected[41:-16]))
    except zlib.error:
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail on stale README images")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "render"
        subprocess.run([os.getenv("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra",
                        "-I", ROOT / "src", "-I", font_dir(),
                        Path(__file__).with_name("render.cpp").resolve(), "-o", exe], check=True)
        subprocess.run([exe], cwd=tmp, check=True)
        stale = []
        for scene in ("recording", "searching", "locked", "editing", "stopped"):
            rgb = (Path(tmp) / f"{scene}.rgb").read_bytes()
            for scale, folder in [(1, IMAGES / "native"), (4, IMAGES)]:
                path = folder / f"{scene}.png"
                data = png(rgb, scale)
                if args.check:
                    if not matches(path, data):
                        stale.append(str(path.relative_to(ROOT)))
                else:
                    folder.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(data)
        if stale:
            raise SystemExit("Regenerate screenshots with python3 tools/screenshots/generate.py\n" +
                             "\n".join(stale))


if __name__ == "__main__":
    main()
