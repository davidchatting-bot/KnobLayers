# KnobLayers

Animated layers on the [Waveshare ESP32-S3 Knob Touch LCD 1.8](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8):
a round 360 × 360 screen with a rotary knob. Design layers in Illustrator (or anything that
exports a layered PDF, or transparent PNGs), name them to say how they move, and send them
to the knob from Chrome.

```
Red square {rotate=1knob; pivot=70,270}        turns with the knob, about its corner
Yellow triangle {rotate=-6seconds; pivot=275,155}   turns clockwise once a minute
Background                                     stays still
```

**Web page: https://davidchatting-bot.github.io/KnobLayers/** (Chrome or Edge on a desktop)

1. **Connect** the knob over USB. The page checks its firmware and offers to **install**
   KnobLayers, or **update** it when the site has a newer version (stored layers are kept).
   Once Chrome has permission for the knob, this happens by itself when the page opens.
2. **Add layers**: drop in a PDF (each layer of its first page becomes a layer) and/or
   transparent PNGs (the file name is the layer name). Reorder and rename them there.
3. **Send**. The layers are stored on the knob and survive restarts.

Examples to try:
- [`examples/rich.pdf`](examples/rich.pdf): a gradient background, a photo of the Earth in a
  circular mask that turns with the knob, and text round the rim that turns once a minute.
  Photo: "The Blue Marble", NASA / Apollo 17 crew, 1972, public domain.
- [`examples/layers.pdf`](examples/layers.pdf): two shapes; the same as PNGs in [`examples/demo-png`](examples/demo-png).

Both PDFs are made by scripts alongside them (`make_rich_pdf.py`, `make_layers_pdf.py`).

## Naming layers

`Name {property=value; property=value}`. The syntax only uses characters every operating
system allows in file names, so PNG file names can carry it too.

- `rotate=<expression>`: degrees, counter-clockwise positive, e.g. `1knob`, `-6seconds`, `45+3knob`
- `pivot=x,y`: what it turns about, in pixels from the top-left (default: the centre, `180,180`)
- inputs: `knob` (clicks turned; right is positive) and `seconds` (time since loading)

Full guide: [docs/LAYER-NAMING.md](docs/LAYER-NAMING.md).

## How it works

The web page does the heavy lifting: it renders each PDF layer with
[pdf.js](https://mozilla.github.io/pdf.js/) (so text, gradients, images and transparency all
work), crops every layer to its visible pixels and sends the stack as one bundle over
Web Serial. The firmware stores the bundle in flash and composites the layers on every
frame, turning each about its pivot. Still layers under the first moving one are flattened
into a single background when loading, and drawing runs in strips that go to the panel by
DMA while the next strip is drawn: a quarter-screen moving layer animates at about 45 fps.

## Repository

| Path | What |
|---|---|
| `src/layerview/` | The layer viewer firmware (PlatformIO env `layerview`) |
| `lib/layers/` | Layer-name parser (`behaviour.*`) and layer compositor (`stack.*`, bundle format in `stack.h`) |
| `lib/KnobBoard/` | Pin map and the ST77916 QSPI display driver |
| `web/index.html` | The web page: installer, PDF/PNG importer, sender |
| `host/` | Desktop tools: `make_bundle.py` (PNGs to a bundle), `compose_host.cpp` (draws a bundle exactly as the knob does), `send_bundle.py`, `test_behaviour.cpp` |
| `examples/` | Example PDF (and the script that makes it) and PNG layers |
| `src/dashboard/` | Env `knob`: every on-board sensor reading on one screen (hardware test) |
| `diag/` | Env `knobdiag`: raw knob signals and an I2C scan |
| `docs/` | [Layer naming](docs/LAYER-NAMING.md), [flashing and recovery](docs/FLASHING.md) |

Build and flash with [PlatformIO](https://platformio.org/): `pio run -e layerview -t upload`.
Every push to `main` builds the firmware and publishes the web page with GitHub Actions.

Desktop tools: `cd host && g++ -std=c++11 -O2 -I../lib/layers/src -o compose_host compose_host.cpp ../lib/layers/src/*.cpp -lz`,
then `python3 make_bundle.py demo.bin ../examples/demo-png/*.png && ./compose_host demo.bin out.png knob=10 seconds=5`.

## Hardware notes

- The display's init sequence comes from Waveshare's demo code; it is driven over quad SPI.
- The knob is not a quadrature encoder: each click is one pulse on line A (right) or B (left).
- The board has a second microcontroller (a plain ESP32) on the other orientation of the
  USB-C plug; KnobLayers leaves it on its factory firmware.

## Licence

No licence has been chosen yet. `lib/AdafruitGFX` is Adafruit's GFX library (BSD licence,
see its `license.txt`), used by the sensor dashboard.
