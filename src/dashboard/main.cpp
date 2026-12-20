// All on-board sensor readings of the Waveshare ESP32-S3-Knob-Touch-LCD-1.8 on one screen.
#include <Arduino.h>
#include <Wire.h>
#include <SD_MMC.h>
#include <driver/i2s.h>
#include <esp_timer.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include "pins.h"
#include "lcd.h"

static GFXcanvas16 *fb;

// RGB565 colours
static const uint16_t BG = 0x0000, FG = 0xFFFF, DIM = 0x8410, ACCENT = 0x05FF,
                      GOOD = 0x07E0, WARN = 0xFD20, RING = 0x2104;

// ---------------------------------------------------------------- encoder
// The knob is a "bidirectional switch": phase A pulses when turned right, phase B when
// turned left (not quadrature). Polled + debounced every 3 ms like Waveshare's driver.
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
      knob_count += p.dir;      // count on the debounced rising edge
    } else if (now == p.level) {
      p.debounce = 0;
    }
    p.level = now;
  }
}

// ---------------------------------------------------------------- microphone
static volatile float mic_dbfs = -96;

static void mic_task(void *) {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
  cfg.sample_rate = 16000;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_ONLY_RIGHT;   // this mic drives the right-channel edge
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = 256;
  i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_PIN_NO_CHANGE;
  pins.ws_io_num = MIC_CLK;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = MIC_DATA;
  i2s_set_pin(I2S_NUM_0, &pins);

  static int16_t buf[512];
  float dc = NAN;
  for (;;) {
    size_t got = 0;
    i2s_read(I2S_NUM_0, buf, sizeof(buf), &got, portMAX_DELAY);
    size_t n = got / 2;
    if (!n) continue;
    double sum = 0;
    for (size_t i = 0; i < n; i++) {
      if (isnan(dc)) dc = buf[i];
      dc += (buf[i] - dc) * 0.001f;          // slow DC tracker
      float s = buf[i] - dc;
      sum += s * s;
    }
    float rms = sqrt(sum / n);
    float db = 20 * log10f(rms / 32768.0f + 1e-6f);
    mic_dbfs = mic_dbfs * 0.7f + db * 0.3f;  // light smoothing
  }
}

// ---------------------------------------------------------------- radios
// Alternate a passive WiFi scan and a passive BLE scan forever, in the background.
// The board's second MCU (ESP32-U4WDH) ships with Waveshare firmware that advertises
// as a BLE HID knob; it sits millimetres away, so leave it out of the scan.
static const char *ONBOARD_ESP32_BLE_NAME = "TAIJI_KNOB_HID";
static volatile int wifi_count = -1, wifi_best = 0;   // -1 = no scan finished yet
static volatile int ble_count = -1, ble_best = 0;
static char wifi_name[33] = "", ble_name[33] = "";
static portMUX_TYPE name_lock = portMUX_INITIALIZER_UNLOCKED;

// Copy a name for display: the GFX fonts only cover printable ASCII.
static void set_name(char *dst, const String &src, const char *fallback) {
  char tmp[33];
  size_t n = 0;
  for (size_t i = 0; i < src.length() && n < 32; i++) {
    char c = src[i];
    tmp[n++] = (c >= 0x20 && c < 0x7F) ? c : '?';
  }
  tmp[n] = 0;
  if (!n) strlcpy(tmp, fallback, sizeof tmp);
  portENTER_CRITICAL(&name_lock);
  strlcpy(dst, tmp, 33);
  portEXIT_CRITICAL(&name_lock);
}

static void get_name(char *out, const char *src) {
  portENTER_CRITICAL(&name_lock);
  strlcpy(out, src, 33);
  portEXIT_CRITICAL(&name_lock);
}

static void radio_task(void *) {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  BLEDevice::init("");
  BLEScan *scan = BLEDevice::getScan();
  scan->setActiveScan(false);
  scan->setInterval(100);
  scan->setWindow(99);
  for (;;) {
    int n = WiFi.scanNetworks(false, true, true);      // blocking, include hidden, passive
    int best = -127, bi = -1;
    for (int i = 0; i < n; i++) if (WiFi.RSSI(i) > best) { best = WiFi.RSSI(i); bi = i; }
    if (bi >= 0) set_name(wifi_name, WiFi.SSID(bi), "(hidden)");
    WiFi.scanDelete();
    wifi_best = best; wifi_count = max(n, 0);

    BLEScanResults r = scan->start(4, false);           // 4 s
    best = -127;
    int bj = -1;
    int seen = 0;
    for (int i = 0; i < r.getCount(); i++) {
      BLEAdvertisedDevice d = r.getDevice(i);
      if (d.haveName() && d.getName() == ONBOARD_ESP32_BLE_NAME) continue;   // our own second chip
      seen++;
      if (d.getRSSI() > best) { best = d.getRSSI(); bj = i; }
    }
    if (bj >= 0) {
      BLEAdvertisedDevice d = r.getDevice(bj);
      set_name(ble_name, d.haveName() ? String(d.getName().c_str()) : String(),
               d.getAddress().toString().c_str());   // unnamed devices show their address
    }
    ble_best = best; ble_count = seen;
    scan->clearResults();
  }
}


// ---------------------------------------------------------------- touch
static bool touch_read(uint16_t &x, uint16_t &y) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  uint8_t d[7];
  if (Wire.requestFrom(TOUCH_ADDR, 7) != 7) return false;
  for (auto &b : d) b = Wire.read();
  if (!d[2]) return false;
  x = ((d[3] & 0x0F) << 8) | d[4];
  y = ((d[5] & 0x0F) << 8) | d[6];
  return true;
}

static bool i2c_present(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// ---------------------------------------------------------------- drawing
static void centered(const char *s, int y, const GFXfont *f, uint16_t c) {
  int16_t bx, by; uint16_t bw, bh;
  fb->setFont(f);
  fb->getTextBounds(s, 0, y, &bx, &by, &bw, &bh);
  fb->setTextColor(c);
  fb->setCursor((LCD_W - bw) / 2 - bx, y);
  fb->print(s);
}

static void row(int y, const char *label, const char *value, uint16_t vc = FG) {
  fb->setFont(&FreeSans9pt7b);
  fb->setTextColor(DIM);
  fb->setCursor(62, y);
  fb->print(label);
  int16_t bx, by; uint16_t bw, bh;
  fb->getTextBounds(label, 62, y, &bx, &by, &bw, &bh);
  int maxw = 298 - (bx + bw) - 10;                 // room left of the right edge
  fb->setFont(&FreeSansBold9pt7b);
  char v[40];
  strlcpy(v, value, sizeof v);
  fb->getTextBounds(v, 0, y, &bx, &by, &bw, &bh);
  for (size_t n = strlen(v); bw > maxw && n > 3; n--) {   // trim, ending in ".."
    v[n - 3] = '.'; v[n - 2] = '.'; v[n - 1] = 0;
    fb->getTextBounds(v, 0, y, &bx, &by, &bw, &bh);
  }
  value = v;
  fb->setTextColor(vc);
  fb->setCursor(298 - bw - bx, y);
  fb->print(value);
}

// "<name> -49" with the name shortened to fit beside the label.
static void radio_value(char *out, size_t len, const char *label, int count, const char *name, int rssi) {
  if (count < 0) { strlcpy(out, "scanning", len); return; }
  if (count == 0) { strlcpy(out, "none", len); return; }
  int16_t bx, by; uint16_t lw, rw, h;
  fb->setFont(&FreeSans9pt7b);
  fb->getTextBounds(label, 62, 100, &bx, &by, &lw, &h);
  int maxw = 298 - (bx + lw) - 10;
  char sig[8];
  snprintf(sig, sizeof sig, " %d", rssi);
  fb->setFont(&FreeSansBold9pt7b);
  fb->getTextBounds(sig, 0, 100, &bx, &by, &rw, &h);
  char nm[33];
  strlcpy(nm, name, sizeof nm);
  uint16_t nw;
  fb->getTextBounds(nm, 0, 100, &bx, &by, &nw, &h);
  for (size_t n = strlen(nm); nw + rw > maxw && n > 3; n--) {
    nm[n - 3] = '.'; nm[n - 2] = '.'; nm[n - 1] = 0;
    fb->getTextBounds(nm, 0, 100, &bx, &by, &nw, &h);
  }
  snprintf(out, len, "%s%s", nm, sig);
}

// ---------------------------------------------------------------- app
static bool sd_ok = false;
static uint64_t sd_mb = 0;

void setup() {
  Serial.begin(115200);

  lcd_init();
  fb = new GFXcanvas16(LCD_W, LCD_H);   // ~253 KB, lands in PSRAM
  if (!fb || !fb->getBuffer()) { Serial.println("framebuffer alloc failed"); for (;;) delay(1000); }
  fb->fillScreen(BG);
  lcd_push(fb->getBuffer());
  lcd_backlight(200);

  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  uint8_t normal = 0;                    // CST816: switch to normal mode
  Wire.beginTransmission(TOUCH_ADDR); Wire.write(0x00); Wire.write(normal); Wire.endTransmission();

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

  xTaskCreatePinnedToCore(mic_task, "mic", 4096, nullptr, 3, nullptr, 0);
  xTaskCreatePinnedToCore(radio_task, "radio", 8192, nullptr, 1, nullptr, 0);

  SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3);
  sd_ok = SD_MMC.begin("/sdcard", false);
  if (sd_ok) sd_mb = SD_MMC.cardSize() / (1024 * 1024);

  analogSetPinAttenuation(VBAT_PIN, ADC_11db);
}

void loop() {
  static uint32_t last_log = 0;
  char buf[48];

  uint16_t tx = 0, ty = 0;
  bool touched = touch_read(tx, ty);
  int knob = knob_count;
  float vbat = analogReadMilliVolts(VBAT_PIN) * 2 / 1000.0f;
  float temp = temperatureRead();
  float db = mic_dbfs;
  bool has_touch = i2c_present(TOUCH_ADDR), has_drv = i2c_present(DRV2605_ADDR);
  uint32_t s = millis() / 1000;

  fb->fillScreen(BG);

  // Knob position: a dot travelling round the rim, 30 steps per revolution
  fb->drawCircle(180, 180, 172, RING);
  float a = (knob % 30) * (2 * PI / 30) - PI / 2;
  fb->fillCircle(180 + 166 * cosf(a), 180 + 166 * sinf(a), 7, ACCENT);

  centered("SENSORS", 50, &FreeSansBold12pt7b, ACCENT);

  int y = 80, dy = 23;
  snprintf(buf, sizeof buf, "%d", knob);                               row(y, "Knob", buf, ACCENT); y += dy;
  if (touched) snprintf(buf, sizeof buf, "%u, %u", tx, ty); else strcpy(buf, "--");
  row(y, "Touch", buf, touched ? GOOD : DIM); y += dy;
  snprintf(buf, sizeof buf, "%.2f V", vbat);                           row(y, "Battery", buf); y += dy;
  snprintf(buf, sizeof buf, "%.0f dBFS", db);                          row(y, "Mic", buf); y += dy;
  // mic level bar, -80..0 dBFS
  int w = constrain((int)((db + 80) / 80 * 236), 0, 236);
  fb->drawRoundRect(62, y - 14, 236, 8, 3, RING);
  fb->fillRoundRect(62, y - 14, w, 8, 3, db > -20 ? WARN : GOOD);    y += dy - 8;
  snprintf(buf, sizeof buf, "%.1f C", temp);                           row(y, "Chip temp", buf); y += dy;
  if (sd_ok) snprintf(buf, sizeof buf, "%llu MB", sd_mb); else strcpy(buf, "none");
  row(y, "SD card", buf, sd_ok ? FG : DIM); y += dy;
  // Radios: count in the label, strongest name + signal as the value.
  // The name is trimmed first so the dBm figure always stays visible.
  char label[24], name[33];
  int wc = wifi_count, bc = ble_count;
  snprintf(label, sizeof label, wc > 0 ? "WiFi (%d)" : "WiFi", wc);
  get_name(name, wifi_name);
  radio_value(buf, sizeof buf, label, wc, name, wifi_best);
  row(y, label, buf, wc > 0 ? FG : DIM); y += dy;
  snprintf(label, sizeof label, bc > 0 ? "BLE (%d)" : "BLE", bc);
  get_name(name, ble_name);
  radio_value(buf, sizeof buf, label, bc, name, ble_best);
  row(y, label, buf, bc > 0 ? FG : DIM); y += dy;
  snprintf(buf, sizeof buf, "%02lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60);
  row(y, "Uptime", buf, DIM);

  if (touched) {
    fb->drawCircle(tx, ty, 14, GOOD);
    fb->drawCircle(tx, ty, 15, GOOD);
  }

  lcd_push(fb->getBuffer());

  if (millis() - last_log > 1000) {
    last_log = millis();
    Serial.printf("knob=%d touch=%s%u,%u vbat=%.2fV mic=%.1fdBFS temp=%.1fC sd=%s%lluMB i2c[touch=%d haptic=%d] wifi=%d(best %d '%s') ble=%d(best %d '%s') up=%lus\n",
                  knob, touched ? "" : "(none)", tx, ty, vbat, db, temp, sd_ok ? "" : "(none)", sd_mb,
                  has_touch, has_drv, wifi_count, wifi_best, wifi_name, ble_count, ble_best, ble_name,
                  s);
  }
  delay(30);
}
