// Layer viewer for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
//
// Shows a stack of transparent bitmap layers, sent from Chrome over USB (web/index.html,
// Web Serial) as one bundle (format in lib/layers/src/stack.h) and stored in flash, so it
// survives restarts. The screen shows only the layers; black until a bundle is stored.
//
// Layer names make layers move (lib/layers/src/behaviour.h), e.g.
//   "Red square {rotate=1knob; pivot=70,270}"
//   "Yellow triangle {rotate=-6seconds; pivot=275,155}"
// Inputs: knob = clicks since the bundle was loaded (right = +); seconds = time since the
// bundle was loaded (continuous). Naming errors are logged on the serial port as "# ...".
//
// Serial protocol (115200, lines end in \n; device lines starting with '#' are logs):
//   HELLO            -> KNOBLAYERS 1 <firmware version>
//   PUT <bytes>      -> READY, then the host sends the bundle; the device replies
//                       ACK <received> after every 1024 bytes and at the end, then
//                       OK <layers>|<name>|...   or   ERR <message>
//   INFO             -> OK <layers>|<name>|...  (or ERR no layers)
//   CLEAR            -> OK 0   (deletes the stored bundle)
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_timer.h>
#include "pins.h"
#include "lcd.h"
#include "stack.h"

#ifndef KNOBLAYERS_VERSION
#define KNOBLAYERS_VERSION ""
#endif
static const char *VERSION = KNOBLAYERS_VERSION[0] ? KNOBLAYERS_VERSION : "dev";
static const char *BUNDLE_PATH = "/layers.bin";
static const size_t MAX_BUNDLE = 6 * 1024 * 1024;

static LayerStack stack;
static uint8_t *bundle = nullptr;   // the loaded bundle (layers point into it), PSRAM
static uint16_t *flat = nullptr;    // flattened still layers, PSRAM
static bool have_layers = false;
static bool dirty = true;
static Inputs inputs;
static int knob_at_load = 0;
static uint32_t us_at_load = 0;

// ---------------------------------------------------------------- knob (input only)
// One clean low pulse per click: phase A when turned right, phase B when turned left.
static volatile int knob_count = 0;
struct Phase { uint8_t pin, level, debounce; int dir; };
static Phase phases[2] = {{ENC_A, 1, 0, +1}, {ENC_B, 1, 0, -1}};

static void knob_poll(void *) {
  for (Phase &p : phases) {
    uint8_t now = digitalRead(p.pin);
    if (now == 0) {
      p.debounce = (now != p.level) ? 0 : p.debounce + 1;
    } else if (now != p.level && ++p.debounce >= 2) {
      p.debounce = 0;
      knob_count += p.dir;
    } else if (now == p.level) {
      p.debounce = 0;
    }
    p.level = now;
  }
}

static void read_inputs() {
  inputs.set("knob", (float)(knob_count - knob_at_load));
  inputs.set("seconds", (micros() - us_at_load) / 1e6f);   // continuous, for smooth motion
}

// ---------------------------------------------------------------- layers
static String layer_summary() {
  String s = "OK " + String((int)stack.layers().size());
  for (auto &L : stack.layers()) s += "|" + String(L.name.c_str());
  return s;
}

static void unload() {
  have_layers = false;
  free(bundle);
  bundle = nullptr;
  free(flat);
  flat = nullptr;
  dirty = true;
}

// Load the stored bundle. Returns "" on success or an error message.
static String load_bundle() {
  unload();
  File f = LittleFS.open(BUNDLE_PATH, "r");
  if (!f) return "no layers";
  size_t n = f.size();
  bundle = (uint8_t *)ps_malloc(n);
  if (!bundle) { f.close(); return "out of memory"; }
  f.read(bundle, n);
  f.close();
  if (n < 8) { unload(); return "bundle too small"; }
  flat = (uint16_t *)ps_malloc((size_t)(bundle[4] | bundle[5] << 8) * (bundle[6] | bundle[7] << 8) * 2);
  if (!flat) { unload(); return "out of memory"; }
  knob_at_load = knob_count;
  us_at_load = micros();
  read_inputs();
  std::string err;
  uint32_t t0 = millis();
  if (!stack.load(bundle, n, flat, inputs, err)) { unload(); return err.c_str(); }
  if (stack.width() != LCD_W || stack.height() != LCD_H) { unload(); return "bundle is not 360x360"; }
  have_layers = true;
  stack.update(inputs);
  for (auto &L : stack.layers())
    for (auto &e : L.behaviour.errors) Serial.printf("# layer '%s': %s\n", L.name.c_str(), e.c_str());
  Serial.printf("# loaded %u bytes in %lu ms: %u layers\n", (unsigned)n, millis() - t0, (unsigned)stack.layers().size());
  return "";
}

// ---------------------------------------------------------------- drawing
static void draw() {
  // Draw in strips: while one strip goes to the panel by DMA, the next is being drawn.
  for (int y = 0, slot = 0; y < LCD_H; y += LCD_STRIP_ROWS, slot ^= 1) {
    int rows = min(LCD_STRIP_ROWS, LCD_H - y);
    uint16_t *b = lcd_strip(slot);
    if (have_layers) stack.render_rows(b, y, rows);
    else memset(b, 0, (size_t)rows * LCD_W * 2);
    lcd_send_strip(slot, y, rows);
  }
  lcd_flush();
}

// ---------------------------------------------------------------- serial protocol
enum { IDLE, RECV } state = IDLE;
static String line;
static uint8_t *rx = nullptr;
static size_t rx_len = 0, rx_got = 0, rx_acked = 0;
static uint32_t rx_last = 0;

static void finish_upload() {
  File f = LittleFS.open(BUNDLE_PATH, "w");
  size_t written = f ? f.write(rx, rx_len) : 0;
  if (f) f.close();
  free(rx);
  rx = nullptr;
  state = IDLE;
  if (written != rx_len) { Serial.println("ERR could not save to flash"); load_bundle(); return; }
  String err = load_bundle();
  Serial.println(err.length() ? "ERR " + err : layer_summary());
}

static void handle_line(String cmd) {
  cmd.trim();
  if (cmd == "HELLO") {
    Serial.printf("KNOBLAYERS 1 %s\n", VERSION);
  } else if (cmd.startsWith("PUT ")) {
    size_t n = strtoul(cmd.c_str() + 4, nullptr, 10);
    if (n == 0 || n > MAX_BUNDLE) { Serial.printf("ERR size must be 1..%u bytes\n", (unsigned)MAX_BUNDLE); return; }
    unload();   // free memory for the new bundle; the screen keeps the last frame meanwhile
    rx = (uint8_t *)ps_malloc(n);
    if (!rx) { Serial.println("ERR out of memory"); load_bundle(); return; }
    rx_len = n; rx_got = 0; rx_acked = 0; rx_last = millis();
    state = RECV;
    Serial.println("READY");
  } else if (cmd == "INFO") {
    Serial.println(have_layers ? layer_summary() : String("ERR no layers"));
  } else if (cmd == "CLEAR") {
    LittleFS.remove(BUNDLE_PATH);
    unload();
    Serial.println("OK 0");
  } else if (cmd.length()) {
    Serial.println("ERR unknown command");
  }
}

static void serial_poll() {
  if (state == RECV) {
    int avail;
    while ((avail = Serial.available()) > 0 && rx_got < rx_len) {
      size_t want = min((size_t)avail, rx_len - rx_got);
      size_t got = Serial.read(rx + rx_got, want);
      rx_got += got;
      rx_last = millis();
      if (rx_got - rx_acked >= 1024 || rx_got == rx_len) {
        rx_acked = rx_got;
        Serial.printf("ACK %u\n", (unsigned)rx_got);
      }
    }
    if (rx_got == rx_len) finish_upload();
    else if (millis() - rx_last > 5000) {
      free(rx);
      rx = nullptr;
      state = IDLE;
      Serial.println("ERR timeout");
      load_bundle();
    }
    return;
  }
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { handle_line(line); line = ""; }
    else if (c != '\r' && line.length() < 80) line += c;
  }
}

// ---------------------------------------------------------------- app
void setup() {
  Serial.setRxBufferSize(4096);
  Serial.begin(115200);

  lcd_init();
  lcd_backlight(200);

  pinMode(ENC_A, INPUT_PULLUP);
  pinMode(ENC_B, INPUT_PULLUP);
  phases[0].level = digitalRead(ENC_A);
  phases[1].level = digitalRead(ENC_B);
  esp_timer_create_args_t targs = {};
  targs.callback = knob_poll;
  targs.name = "knob";
  esp_timer_handle_t t;
  esp_timer_create(&targs, &t);
  esp_timer_start_periodic(t, 3000);
  read_inputs();

  if (!LittleFS.begin(true)) Serial.println("# flash storage failed");
  else if (LittleFS.exists(BUNDLE_PATH)) load_bundle();
  Serial.println("# layerview ready");
}

void loop() {
  serial_poll();
  if (state != IDLE) return;
  read_inputs();
  if (have_layers && stack.update(inputs)) dirty = true;   // only redraw when something moved
  if (dirty) {
    dirty = false;
    uint32_t t0 = micros();
    draw();
    static uint32_t frames = 0, busy = 0, last_report = 0;
    frames++;
    busy += micros() - t0;
    if (millis() - last_report > 5000) {
      Serial.printf("# %lu frames in %lu ms, %.1f ms per frame\n", frames, millis() - last_report, busy / 1000.f / frames);
      frames = busy = 0;
      last_report = millis();
    }
  }
  delay(2);
}
