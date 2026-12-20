// Bitmap layer stack: see stack.h.
#pragma GCC optimize("O2")   // per-pixel loops: build for speed even in -Os builds
#include "stack.h"

#include <math.h>
#include <string.h>
#include <algorithm>

namespace {

const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// 8-bit RGB -> RGB565 with 4x4 ordered dithering (hides banding in gradients and photos).
inline uint16_t quantize(int r, int g, int b, int x, int y) {
  int t = BAYER[y & 3][x & 3] * 16 + 8;   // 8..248; (n * 257) >> 16 == n / 255 here
  int r5 = std::min(31, ((r * 31 + t) * 257) >> 16), g6 = std::min(63, ((g * 63 + t) * 257) >> 16),
      b5 = std::min(31, ((b * 31 + t) * 257) >> 16);
  return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}

// RGB565 spread over 32 bits (G in the top half) so R, G and B can be scaled by a 5-bit
// weight in one multiply without the fields running into each other.
inline uint32_t spread(uint16_t c) { return (c | ((uint32_t)c << 16)) & 0x07E0F81F; }
inline uint16_t unspread(uint32_t x) { return (uint16_t)((x & 0xF81F) | ((x >> 16) & 0x07E0)); }
inline uint32_t lerp565(uint32_t a, uint32_t b, uint32_t f) {   // f: 0..32
  return ((a * (32 - f) + b * f) >> 5) & 0x07E0F81F;
}

inline uint16_t swap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

// Premultiplied colour `src` with alpha `a` (0..255) over `dst`; all big-endian.
inline uint16_t over(uint16_t dst, uint16_t src, int a) {
  if (a >= 255) return src;
  uint32_t k = ((255 - a) * 32) >> 8;   // destination weight, 0..31 (rounded down: no overflow)
  return swap16(unspread(spread(swap16(src)) + ((spread(swap16(dst)) * k) >> 5 & 0x07E0F81F)));
}

inline uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline int16_t i16(const uint8_t *p) { return (int16_t)u16(p); }

}  // namespace

bool LayerStack::load(uint8_t *d, size_t n, uint16_t *flat, const Inputs &inputs, std::string &err) {
  layers_.clear();
  flat_ = flat;
  if (n < 14 || memcmp(d, "KNL1", 4) != 0) { err = "not a layer bundle"; return false; }
  W_ = u16(d + 4);
  H_ = u16(d + 6);
  uint32_t bg = d[8] | (d[9] << 8) | (d[10] << 16);
  int count = u16(d + 12);
  size_t at = 14;
  for (int k = 0; k < count; k++) {
    if (at + 2 > n) { err = "bundle truncated"; return false; }
    size_t nl = u16(d + at);
    at += 2;
    if (at + nl + 8 > n) { err = "bundle truncated"; return false; }
    Layer L;
    L.name.assign((const char *)d + at, nl);
    at += nl;
    L.x = i16(d + at); L.y = i16(d + at + 2); L.w = u16(d + at + 4); L.h = u16(d + at + 6);
    at += 8;
    size_t bytes = (size_t)L.w * L.h * 4;
    if (at + bytes > n) { err = "bundle truncated"; return false; }
    uint8_t *rgba = d + at;
    at += bytes;
    // Convert in place: colour plane (2 bytes/pixel) then alpha plane (1 byte/pixel), in
    // the space the 4-byte pixels used. Alpha goes via a temporary copy, because its plane
    // would overwrite pixels not yet read.
    size_t np = (size_t)L.w * L.h;
    std::vector<uint8_t> alpha(np);
    for (size_t i = 0; i < np; i++) alpha[i] = rgba[i * 4 + 3];
    L.col = (uint16_t *)rgba;
    for (int y = 0; y < L.h; y++)
      for (int x = 0; x < L.w; x++) {
        size_t i = (size_t)y * L.w + x;
        const uint8_t *p = rgba + i * 4;
        int a = alpha[i];
        int r = (p[0] * a + 127) / 255, g = (p[1] * a + 127) / 255, b = (p[2] * a + 127) / 255;   // premultiply
        L.col[i] = a ? swap16(quantize(r, g, b, x + L.x, y + L.y)) : 0;
      }
    L.alpha = rgba + np * 2;
    memcpy(L.alpha, alpha.data(), np);
    L.cls = L.alpha + np;   // the 4th byte per pixel: classify each 2x2 block once, here
    for (int y = 0; y < L.h; y++)
      for (int x = 0; x < L.w; x++) {
        size_t i = (size_t)y * L.w + x;
        int x1 = std::min(x + 1, L.w - 1), y1 = std::min(y + 1, L.h - 1);
        int a00 = alpha[i], a10 = alpha[(size_t)y * L.w + x1], a01 = alpha[(size_t)y1 * L.w + x], a11 = alpha[(size_t)y1 * L.w + x1];
        L.cls[i] = (a00 & a10 & a01 & a11) == 255 ? 255 : (a00 | a10 | a01 | a11) == 0 ? 0 : 128;
      }
    L.behaviour = parse_behaviour(L.name, inputs);
    if (!L.behaviour.has_pivot) {   // default pivot: the page centre
      L.behaviour.pivot_x = W_ / 2.f;
      L.behaviour.pivot_y = H_ / 2.f;
    }
    layers_.push_back(L);
  }

  // Flatten the still layers below the first moving one into one background.
  first_live_ = 0;
  while (first_live_ < layers_.size() && !layers_[first_live_].behaviour.moves()) first_live_++;
  uint16_t bg565 = swap16(quantize((bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 0, 0));
  for (int i = 0; i < W_ * H_; i++) flat_[i] = bg565;
  for (size_t k = 0; k < first_live_; k++) blend_layer(layers_[k], flat_, 0, H_, W_, false);
  return true;
}

bool LayerStack::update(const Inputs &inputs) {
  bool changed = false;
  for (size_t k = first_live_; k < layers_.size(); k++) {
    Layer &L = layers_[k];
    if (!L.behaviour.moves()) continue;
    float a = property_value(L.behaviour, "rotate", inputs);
    if (a != L.angle) { L.angle = a; changed = true; }
  }
  return changed;
}

void LayerStack::render_rows(uint16_t *buf, int y0, int rows) const {
  memcpy(buf, flat_ + (size_t)y0 * W_, (size_t)rows * W_ * 2);
  for (size_t k = first_live_; k < layers_.size(); k++)
    blend_layer(layers_[k], buf, y0, rows, W_, layers_[k].behaviour.moves());
}

// Draw one layer onto canvas rows [y0, y0+rows) of buf.
void LayerStack::blend_layer(const Layer &L, uint16_t *buf, int y0, int rows, int W, bool transformed) {
  const int y1 = y0 + rows;
  if (!transformed || fmodf(L.angle, 360.f) == 0) {   // straight copy with alpha
    int ya = std::max(y0, L.y), yb = std::min(y1, L.y + L.h);
    int xa = std::max(0, L.x), xb = std::min(W, L.x + L.w);
    for (int y = ya; y < yb; y++) {
      size_t i = (size_t)(y - L.y) * L.w + (xa - L.x);
      const uint16_t *c = L.col + i;
      const uint8_t *al = L.alpha + i;
      uint16_t *o = buf + (size_t)(y - y0) * W;
      for (int x = xa; x < xb; x++, c++, al++) {
        if (*al == 0) continue;
        o[x] = over(o[x], *c, *al);
      }
    }
    return;
  }

  // Rotated about the pivot (counter-clockwise on screen, y down). For each screen pixel
  // centre p: canvas point q = pivot + R^T (p - pivot), then bilinear-sample the layer.
  float th = L.angle * (float)M_PI / 180, c = cosf(th), s = sinf(th);
  float px = L.behaviour.pivot_x, py = L.behaviour.pivot_y;
  // screen bounding box of the rotated layer
  float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
  const float cx[4] = {(float)L.x, (float)(L.x + L.w), (float)L.x, (float)(L.x + L.w)};
  const float cy[4] = {(float)L.y, (float)L.y, (float)(L.y + L.h), (float)(L.y + L.h)};
  for (int k = 0; k < 4; k++) {
    float dx = cx[k] - px, dy = cy[k] - py;
    float sx = px + c * dx + s * dy, sy = py - s * dx + c * dy;
    bx0 = std::min(bx0, sx); bx1 = std::max(bx1, sx);
    by0 = std::min(by0, sy); by1 = std::max(by1, sy);
  }
  int ya = std::max(y0, (int)floorf(by0)), yb = std::min(y1, (int)ceilf(by1));
  int xa = std::max(0, (int)floorf(bx0)), xb = std::min(W, (int)ceilf(bx1));
  if (xa >= xb) return;
  const int w = L.w, h = L.h;
  // 16.16 fixed point. Every layer has a 1-pixel transparent margin, so a pixel whose 2x2
  // neighbourhood would leave the bitmap is transparent anyway: skip it, no per-tap checks.
  const int32_t du = (int32_t)lroundf(c * 65536), dv = (int32_t)lroundf(s * 65536);
  const int32_t umax = (w - 1) << 16, vmax = (h - 1) << 16;
  // Work in 32-pixel-wide column blocks: a rotated row cuts diagonally across the layer's
  // rows, so whole screen rows would touch many layer rows and miss the PSRAM cache; a
  // narrow block reads a small, compact patch of the layer instead.
  for (int bx = xa; bx < xb; bx += 32)
  for (int y = ya; y < yb; y++) {
    uint16_t *o = buf + (size_t)(y - y0) * W;
    float dx = bx + 0.5f - px, dy = y + 0.5f - py;
    // layer pixel coordinates (pixel centres at integers), stepped along the row
    int32_t u = (int32_t)lroundf((px + c * dx - s * dy - L.x - 0.5f) * 65536);
    int32_t v = (int32_t)lroundf((py + s * dx + c * dy - L.y - 0.5f) * 65536);
    const int xe = std::min(xb, bx + 32);
    for (int x = bx; x < xe; x++, u += du, v += dv) {
      if ((uint32_t)u >= (uint32_t)umax || (uint32_t)v >= (uint32_t)vmax) continue;   // also catches < 0
      size_t i = (size_t)(v >> 16) * w + (u >> 16);
      uint8_t k = L.cls[i];
      if (k == 0) continue;   // all clear
      uint32_t fx = (u >> 8) & 255, fy = (v >> 8) & 255;   // 8-bit fractions
      if (k == 255) {
        // inside an opaque area: the nearest pixel (cheap); smooth sampling is kept for
        // edges, where it matters most for a rotating shape
        o[x] = L.col[i + (fy >> 7) * w + (fx >> 7)];
        continue;
      }
      const uint8_t *a0 = L.alpha + i, *a1 = a0 + w;
      uint32_t a00 = a0[0], a10 = a0[1], a01 = a1[0], a11 = a1[1];
      uint32_t top = a00 * (256 - fx) + a10 * fx, bot = a01 * (256 - fx) + a11 * fx;
      int a = (int)((top * (256 - fy) + bot * fy + 32768) >> 16);
      if (a == 0) continue;
      const uint16_t *c0 = L.col + i, *c1 = c0 + w;
      uint32_t f5x = fx >> 3, f5y = fy >> 3;
      uint32_t ct = lerp565(spread(swap16(c0[0])), spread(swap16(c0[1])), f5x);
      uint32_t cb = lerp565(spread(swap16(c1[0])), spread(swap16(c1[1])), f5x);
      o[x] = over(o[x], swap16(unspread(lerp565(ct, cb, f5y))), a);
    }
  }
}
