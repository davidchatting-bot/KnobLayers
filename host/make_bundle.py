#!/usr/bin/env python3
"""Pack transparent PNG layers into a layer bundle for the knob (same format as web/index.html).

    make_bundle.py out.bin bottom.png middle.png top.png [--background ffffff]

Each PNG's file name (without .png) is the layer name, e.g. "Red square {rotate=1knob}.png".
Images are fitted (centred) into the 360x360 canvas and cropped to their visible pixels.
"""
import struct, sys
from pathlib import Path
from PIL import Image

W = H = 360
args = [a for a in sys.argv[1:]]
bg = 0xFFFFFF
if "--background" in args:
    i = args.index("--background")
    bg = int(args[i + 1], 16)
    del args[i:i + 2]
out, files = args[0], args[1:]

data = bytearray(b"KNL1" + struct.pack("<HHIH", W, H, bg, len(files)))
for f in files:
    im = Image.open(f).convert("RGBA")
    if im.size != (W, H):   # fit inside the canvas, centred
        s = min(W / im.width, H / im.height)
        im = im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS)
        canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        canvas.paste(im, ((W - im.width) // 2, (H - im.height) // 2))
        im = canvas
    box = im.getchannel("A").getbbox() or (0, 0, 1, 1)
    x0, y0 = max(0, box[0] - 1), max(0, box[1] - 1)          # 1-pixel transparent margin
    x1, y1 = min(W, box[2] + 1), min(H, box[3] + 1)
    crop = im.crop((x0, y0, x1, y1))
    name = Path(f).stem.encode()
    data += struct.pack("<H", len(name)) + name + struct.pack("<hhHH", x0, y0, crop.width, crop.height) + crop.tobytes()
open(out, "wb").write(data)
print(f"wrote {out}: {len(files)} layers, {len(data)} bytes")
