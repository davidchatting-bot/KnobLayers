#!/usr/bin/env python3
"""Write a minimal 2-layer PDF: a red square and a yellow triangle, each layer with its own origin.

Sized for the Waveshare ESP32-S3 knob's 360x360 round LCD: 1 pt = 1 pixel at 72 dpi, and at rest all
artwork stays inside the visible circle (centre 180,180, radius 180), with the two shapes
not quite touching.

Layer names carry behaviour for the knob (see LAYER-NAMING.md): the square turns
counter-clockwise with the wheel about its bottom-left corner, the triangle turns clockwise
once a minute about its centre. Pivots are canvas pixels from the top-left (y down).
Each layer is an Optional Content Group (what Acrobat/Illustrator show as a layer). Its artwork is a
Form XObject whose /Matrix moves that layer's origin, so both shapes are drawn around their own (0,0).
"""
import sys

PAGE = 360                      # 360 x 360 pt = the knob's 360 x 360 px screen
SQ_ORIGIN = (70, 90)            # red square layer: origin at its bottom-left corner
TR_ORIGIN = (275, 205)          # yellow triangle layer: origin at its centroid
SQ_SIZE, TR_SIDE = 130, 140     # big enough that rotating either layer makes them overlap

# Equilateral triangle, point up, centred on its centroid (the layer's 0,0)
h = TR_SIDE * 3 ** 0.5 / 2
tri = [(0, 2 * h / 3), (-TR_SIDE / 2, -h / 3), (TR_SIDE / 2, -h / 3)]
triangle = "{:.2f} {:.2f} m {:.2f} {:.2f} l {:.2f} {:.2f} l h f".format(*(v for pt in tri for v in pt))
tr_bbox = "{:.2f} {:.2f} {:.2f} {:.2f}".format(-TR_SIDE / 2, -h / 3, TR_SIDE / 2, 2 * h / 3)

def stream(dict_body, data):
    data = data.encode()
    return f"<< {dict_body} /Length {len(data)} >>\nstream\n".encode() + data + b"\nendstream"

objs = {
    1: b"<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [5 0 R 6 0 R] "
       b"/D << /Name (Default) /Order [5 0 R 6 0 R] /ON [5 0 R 6 0 R] /OFF [] >> >> >>",
    2: b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    3: f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {PAGE} {PAGE}] /Contents 4 0 R "
       f"/Resources << /XObject << /Square 7 0 R /Triangle 8 0 R >> "
       f"/Properties << /L1 5 0 R /L2 6 0 R >> >> >>".encode(),
    # Page content: each layer's artwork inside its own marked-content block
    4: stream("", "/OC /L1 BDC /Square Do EMC\n/OC /L2 BDC /Triangle Do EMC"),
    5: b"<< /Type /OCG /Name (Red square {rotate=1knob; pivot=70,270}) >>",
    6: b"<< /Type /OCG /Name (Yellow triangle {rotate=-6seconds; pivot=275,155}) >>",
    # Layer artwork. /Matrix = this layer's origin on the page; content is in layer coordinates.
    7: stream(f"/Type /XObject /Subtype /Form /OC 5 0 R /BBox [0 0 {SQ_SIZE} {SQ_SIZE}] "
              f"/Matrix [1 0 0 1 {SQ_ORIGIN[0]} {SQ_ORIGIN[1]}]",
              f"1 0 0 rg 0 0 {SQ_SIZE} {SQ_SIZE} re f"),
    8: stream(f"/Type /XObject /Subtype /Form /OC 6 0 R /BBox [{tr_bbox}] "
              f"/Matrix [1 0 0 1 {TR_ORIGIN[0]} {TR_ORIGIN[1]}]",
              f"1 1 0 rg {triangle}"),
}

out = bytearray(b"%PDF-1.5\n%\xe2\xe3\xcf\xd3\n")
offsets = {}
for n in sorted(objs):
    offsets[n] = len(out)
    out += f"{n} 0 obj\n".encode() + objs[n] + b"\nendobj\n"
xref = len(out)
out += f"xref\n0 {len(objs) + 1}\n0000000000 65535 f \n".encode()
for n in sorted(objs):
    out += f"{offsets[n]:010d} 00000 n \n".encode()
out += f"trailer\n<< /Size {len(objs) + 1} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n".encode()

path = sys.argv[1] if len(sys.argv) > 1 else "layers.pdf"
open(path, "wb").write(out)
print(f"wrote {path} ({len(out)} bytes)")
