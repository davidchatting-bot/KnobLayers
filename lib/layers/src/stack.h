#pragma once
// A stack of transparent bitmap layers, drawn onto an RGB565 screen in horizontal strips.
//
// Layers come from a bundle (made by web/index.html, or host/make_bundle.py):
//   "KNL1"  u16 canvas_w  u16 canvas_h  u32 background 0xRRGGBB  u16 layer_count
//   per layer, bottom first:
//     u16 name_len, name (UTF-8), i16 x, i16 y, u16 w, u16 h, w*h RGBA8888 (straight alpha)
// All little-endian. (x, y) places the w x h bitmap on the canvas; the bundle maker crops
// each layer to its visible pixels plus a 1-pixel transparent margin.
//
// Layer names carry behaviour (see behaviour.h). Layers that never move and sit below
// the first moving layer are flattened into one background when the bundle is loaded,
// so each frame only redraws the moving layers (and any still layers above them).
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include "behaviour.h"

class LayerStack {
 public:
  struct Layer {
    std::string name;      // full name, including any {…} behaviour
    Behaviour behaviour;
    int x = 0, y = 0, w = 0, h = 0;
    // Converted at load, inside the bundle buffer: premultiplied, dithered RGB565 colour
    // and 8-bit alpha (so drawing needs no per-pixel colour conversion).
    // Colour is stored big-endian (the panel's byte order), so opaque pixels are plain copies.
    uint16_t *col = nullptr;
    uint8_t *alpha = nullptr;
    uint8_t *cls = nullptr;   // per pixel, its 2x2 block (it and right/below): 0 clear, 255 opaque, 128 edge
    float angle = 0;       // current rotation, degrees counter-clockwise
  };

  // Parse a bundle. The buffer must stay alive (layers point into it; each layer's pixels
  // are converted in place to RGB565 + alpha). `flat` must hold canvas_w * canvas_h pixels (it receives
  // the flattened still layers). `inputs` names the inputs layer names may use.
  bool load(uint8_t *bundle, size_t n, uint16_t *flat, const Inputs &inputs, std::string &err);
  const std::vector<Layer> &layers() const { return layers_; }
  int width() const { return W_; }
  int height() const { return H_; }

  // Update moving layers from the inputs. Returns true if anything changed.
  bool update(const Inputs &inputs);
  // Paint canvas rows [y0, y0+rows) into buf (rows * width pixels, RGB565 big-endian, as
  // the panel wants it).
  void render_rows(uint16_t *buf, int y0, int rows) const;

 private:
  int W_ = 0, H_ = 0;
  std::vector<Layer> layers_;
  size_t first_live_ = 0;     // layers below this index are baked into flat_
  uint16_t *flat_ = nullptr;
  static void blend_layer(const Layer &L, uint16_t *buf, int y0, int rows, int W, bool transformed);
};
