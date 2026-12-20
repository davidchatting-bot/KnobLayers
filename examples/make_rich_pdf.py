#!/usr/bin/env python3
"""Make examples/rich.pdf: a layered PDF with a gradient, a photo and text, like an
Illustrator export (each layer is optional content, marked in the page's content).

    python3 make_rich_pdf.py rich.pdf

Layers, bottom first (names follow docs/LAYER-NAMING.md):
  Background                                  a diagonal gradient, still
  Earth {rotate=-3knob; pivot=180,180}        a photo in a circular clipping mask; the knob turns it
  Ring text {rotate=-6seconds; pivot=180,180} text set round a ring, turning clockwise once a minute

Photo: "The Blue Marble", NASA / Apollo 17 crew, 1972 (public domain), via Wikimedia
Commons, scaled to 400 x 400 (earth.jpg).
"""
import math
import sys
import zlib
from pathlib import Path

PAGE = 360
here = Path(__file__).parent
jpeg = (here / "earth.jpg").read_bytes()
JW = JH = 400

objs = {}
def add(n, body, stream=None):
    if stream is not None:
        objs[n] = body[:-2].rstrip() + b" /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream"
    else:
        objs[n] = body

# --- layers (optional content groups), bottom first
LAYERS = [(10, "Background"),
          (11, "Earth {rotate=-3knob; pivot=180,180}"),
          (12, "Ring text {rotate=-6seconds; pivot=180,180}")]
for n, name in LAYERS:
    add(n, b"<< /Type /OCG /Name (%s) >>" % name.encode())
refs = b" ".join(b"%d 0 R" % n for n, _ in LAYERS)

# --- resources: gradient, photo, font
add(20, b"<< /FunctionType 2 /Domain [0 1] /C0 [0.04 0.06 0.22] /C1 [0.62 0.12 0.45] /N 1 >>")
add(21, b"<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 360 360 0] /Function 20 0 R /Extend [true true] >>")
add(22, b"<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB "
        b"/BitsPerComponent 8 /Filter /DCTDecode >>" % (JW, JH), jpeg)
add(23, b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>")

def circle(cx, cy, r):
    k = 0.5523 * r
    return (f"{cx + r} {cy} m {cx + r} {cy + k} {cx + k} {cy + r} {cx} {cy + r} c "
            f"{cx - k} {cy + r} {cx - r} {cy + k} {cx - r} {cy} c "
            f"{cx - r} {cy - k} {cx - k} {cy - r} {cx} {cy - r} c "
            f"{cx + k} {cy - r} {cx + r} {cy - k} {cx + r} {cy} c h")

# Text round a ring: each character placed and turned to follow the circle (clockwise from the top).
ring = "KNOBLAYERS \x95 TEXT \x95 GRADIENT \x95 PHOTO \x95 "
size, radius = 17, 146
text = ["BT /F1 %d Tf 1 1 1 rg" % size]
for i, ch in enumerate(ring):
    a = math.pi / 2 - 2 * math.pi * i / len(ring)         # angle of this character's position
    x, y = 180 + radius * math.cos(a), 180 + radius * math.sin(a)
    t = a - math.pi / 2                                    # baseline tangent to the circle
    c, s = math.cos(t), math.sin(t)
    # centre the glyph on its position (Helvetica-Bold capitals are ~0.7 em wide)
    hw = 0.35 * size
    glyph = ch.replace("(", "\\(").replace(")", "\\)")   # escape PDF string delimiters
    text.append(f"{c:.4f} {s:.4f} {-s:.4f} {c:.4f} {x - hw * c:.2f} {y - hw * s:.2f} Tm ({glyph}) Tj")
text.append("ET")

S = 281   # the globe fills ~89% of the photo: this makes its radius ~125
content = f"""/OC /L0 BDC q 0 0 {PAGE} {PAGE} re W n /Sh0 sh Q EMC
/OC /L1 BDC q {circle(180, 180, 124)} W n {S} 0 0 {S} {180 - S / 2} {180 - S / 2} cm /Im0 Do Q EMC
/OC /L2 BDC {" ".join(text)} EMC
""".encode("latin-1")
add(4, b"<< /Filter /FlateDecode >>", zlib.compress(content))

add(1, b"<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [%s] /D << /Order [%s] >> >> >>" % (refs, refs))
add(2, b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
add(3, b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %d %d] /Contents 4 0 R /Resources << "
       b"/Shading << /Sh0 21 0 R >> /XObject << /Im0 22 0 R >> /Font << /F1 23 0 R >> "
       b"/Properties << /L0 10 0 R /L1 11 0 R /L2 12 0 R >> >> >>" % (PAGE, PAGE))

out = bytearray(b"%PDF-1.5\n%\xe2\xe3\xcf\xd3\n")
offsets = {}
for n in sorted(objs):
    offsets[n] = len(out)
    out += b"%d 0 obj\n" % n + objs[n] + b"\nendobj\n"
xref = len(out)
size_ = max(objs) + 1
out += b"xref\n0 %d\n0000000000 65535 f \n" % size_
for n in range(1, size_):
    out += (b"%010d 00000 n \n" % offsets[n]) if n in offsets else b"0000000000 65535 f \n"
out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (size_, xref)
path = sys.argv[1] if len(sys.argv) > 1 else str(here / "rich.pdf")
Path(path).write_bytes(out)
print(f"wrote {path} ({len(out)} bytes)")
