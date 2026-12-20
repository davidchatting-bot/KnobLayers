// Host test: draw a layer bundle exactly as the knob does, to a PNG.
//   g++ -std=c++11 -O2 -I../lib/layers/src -o compose_host compose_host.cpp ../lib/layers/src/*.cpp -lz
//   ./compose_host bundle.bin out.png [knob=N] [seconds=N]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <vector>
#include "stack.h"

static void png_chunk(FILE *f, const char *type, const std::vector<uint8_t> &d) {
  uint8_t len[4] = {uint8_t(d.size() >> 24), uint8_t(d.size() >> 16), uint8_t(d.size() >> 8), uint8_t(d.size())};
  fwrite(len, 1, 4, f);
  std::vector<uint8_t> td(type, type + 4);
  td.insert(td.end(), d.begin(), d.end());
  fwrite(td.data(), 1, td.size(), f);
  uLong c = crc32(0, td.data(), (uInt)td.size());
  uint8_t cb[4] = {uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
  fwrite(cb, 1, 4, f);
}

static void write_png(const char *path, const uint16_t *fb, int W, int H) {
  std::vector<uint8_t> raw;
  for (int y = 0; y < H; y++) {
    raw.push_back(0);
    for (int x = 0; x < W; x++) {
      uint16_t p = (uint16_t)((fb[y * W + x] >> 8) | (fb[y * W + x] << 8));   // stored big-endian
      raw.push_back(((p >> 11) & 31) * 255 / 31);
      raw.push_back(((p >> 5) & 63) * 255 / 63);
      raw.push_back((p & 31) * 255 / 31);
    }
  }
  uLongf zl = compressBound(raw.size());
  std::vector<uint8_t> z(zl);
  compress(z.data(), &zl, raw.data(), raw.size());
  z.resize(zl);
  FILE *f = fopen(path, "wb");
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
  std::vector<uint8_t> ihdr = {uint8_t(W >> 24), uint8_t(W >> 16), uint8_t(W >> 8), uint8_t(W),
                               uint8_t(H >> 24), uint8_t(H >> 16), uint8_t(H >> 8), uint8_t(H), 8, 2, 0, 0, 0};
  png_chunk(f, "IHDR", ihdr);
  png_chunk(f, "IDAT", z);
  png_chunk(f, "IEND", {});
  fclose(f);
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: %s bundle.bin out.png [knob=N] [seconds=N]\n", argv[0]); return 2; }
  FILE *f = fopen(argv[1], "rb");
  if (!f) { perror(argv[1]); return 1; }
  std::vector<uint8_t> data;
  uint8_t buf[65536];
  size_t got;
  while ((got = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + got);
  fclose(f);
  Inputs inputs;
  inputs.set("knob", 0);
  inputs.set("seconds", 0);
  for (int a = 3; a < argc; a++) {
    const char *eq = strchr(argv[a], '=');
    if (eq) inputs.set(std::string(argv[a], eq - argv[a]).c_str(), (float)atof(eq + 1));
  }
  LayerStack stack;
  std::vector<uint16_t> flat(360 * 360), fb(360 * 360);
  std::string err;
  if (!stack.load(data.data(), data.size(), flat.data(), inputs, err)) { printf("ERROR: %s\n", err.c_str()); return 1; }
  stack.update(inputs);
  for (auto &L : stack.layers()) {
    printf("layer '%s' at %d,%d %dx%d pivot %.0f,%.0f rotate %.1f%s\n", L.behaviour.display_name.c_str(), L.x, L.y, L.w,
           L.h, L.behaviour.pivot_x, L.behaviour.pivot_y, L.angle, L.behaviour.moves() ? "" : " (still)");
    for (auto &e : L.behaviour.errors) printf("  ERROR %s\n", e.c_str());
  }
  stack.render_rows(fb.data(), 0, stack.height());
  write_png(argv[2], fb.data(), stack.width(), stack.height());
  return 0;
}
