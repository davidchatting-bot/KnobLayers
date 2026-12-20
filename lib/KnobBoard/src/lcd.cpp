#include "lcd.h"
#include "pins.h"
#include <Arduino.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <string.h>

// QSPI framing used by the ST77916: an 8-bit opcode, then a 24-bit address that
// carries the DCS command in its middle byte, then data.
//   0x02: parameters on one line      0x32: pixel data on four lines
static const uint8_t OP_CMD = 0x02, OP_PIXELS = 0x32;

static spi_device_handle_t dev;
static const int CHUNK_ROWS = LCD_STRIP_ROWS;   // rows per DMA transfer
static uint16_t *dma_buf;                       // internal, DMA-capable (lcd_push)
static uint16_t *strip_buf[2];                  // internal, DMA-capable (lcd_strip)
static spi_transaction_t strip_tr[2][3];        // CASET, RASET, RAMWR per slot
static int in_flight[2] = {0, 0};
static int fifo[8], fifo_head = 0, fifo_len = 0;   // slot of each queued transaction, in order

struct InitCmd { uint8_t cmd; uint8_t len; uint8_t data[14]; uint16_t delay_ms; };

// Vendor init sequence from Waveshare's 08_LVGL_Test demo (lcd_bsp.c).
static const InitCmd INIT[] = {
  {0xF0,1,{0x28}},{0xF2,1,{0x28}},{0x73,1,{0xF0}},{0x7C,1,{0xD1}},{0x83,1,{0xE0}},
  {0x84,1,{0x61}},{0xF2,1,{0x82}},{0xF0,1,{0x00}},{0xF0,1,{0x01}},{0xF1,1,{0x01}},
  {0xB0,1,{0x56}},{0xB1,1,{0x4D}},{0xB2,1,{0x24}},{0xB4,1,{0x87}},{0xB5,1,{0x44}},
  {0xB6,1,{0x8B}},{0xB7,1,{0x40}},{0xB8,1,{0x86}},{0xBA,1,{0x00}},{0xBB,1,{0x08}},
  {0xBC,1,{0x08}},{0xBD,1,{0x00}},{0xC0,1,{0x80}},{0xC1,1,{0x10}},{0xC2,1,{0x37}},
  {0xC3,1,{0x80}},{0xC4,1,{0x10}},{0xC5,1,{0x37}},{0xC6,1,{0xA9}},{0xC7,1,{0x41}},
  {0xC8,1,{0x01}},{0xC9,1,{0xA9}},{0xCA,1,{0x41}},{0xCB,1,{0x01}},{0xD0,1,{0x91}},
  {0xD1,1,{0x68}},{0xD2,1,{0x68}},{0xF5,2,{0x00,0xA5}},{0xDD,1,{0x4F}},{0xDE,1,{0x4F}},
  {0xF1,1,{0x10}},{0xF0,1,{0x00}},{0xF0,1,{0x02}},
  {0xE0,14,{0xF0,0x0A,0x10,0x09,0x09,0x36,0x35,0x33,0x4A,0x29,0x15,0x15,0x2E,0x34}},
  {0xE1,14,{0xF0,0x0A,0x0F,0x08,0x08,0x05,0x34,0x33,0x4A,0x39,0x15,0x15,0x2D,0x33}},
  {0xF0,1,{0x10}},{0xF3,1,{0x10}},{0xE0,1,{0x07}},{0xE1,1,{0x00}},{0xE2,1,{0x00}},
  {0xE3,1,{0x00}},{0xE4,1,{0xE0}},{0xE5,1,{0x06}},{0xE6,1,{0x21}},{0xE7,1,{0x01}},
  {0xE8,1,{0x05}},{0xE9,1,{0x02}},{0xEA,1,{0xDA}},{0xEB,1,{0x00}},{0xEC,1,{0x00}},
  {0xED,1,{0x0F}},{0xEE,1,{0x00}},{0xEF,1,{0x00}},{0xF8,1,{0x00}},{0xF9,1,{0x00}},
  {0xFA,1,{0x00}},{0xFB,1,{0x00}},{0xFC,1,{0x00}},{0xFD,1,{0x00}},{0xFE,1,{0x00}},
  {0xFF,1,{0x00}},{0x60,1,{0x40}},{0x61,1,{0x04}},{0x62,1,{0x00}},{0x63,1,{0x42}},
  {0x64,1,{0xD9}},{0x65,1,{0x00}},{0x66,1,{0x00}},{0x67,1,{0x00}},{0x68,1,{0x00}},
  {0x69,1,{0x00}},{0x6A,1,{0x00}},{0x6B,1,{0x00}},{0x70,1,{0x40}},{0x71,1,{0x03}},
  {0x72,1,{0x00}},{0x73,1,{0x42}},{0x74,1,{0xD8}},{0x75,1,{0x00}},{0x76,1,{0x00}},
  {0x77,1,{0x00}},{0x78,1,{0x00}},{0x79,1,{0x00}},{0x7A,1,{0x00}},{0x7B,1,{0x00}},
  {0x80,1,{0x48}},{0x81,1,{0x00}},{0x82,1,{0x06}},{0x83,1,{0x02}},{0x84,1,{0xD6}},
  {0x85,1,{0x04}},{0x86,1,{0x00}},{0x87,1,{0x00}},{0x88,1,{0x48}},{0x89,1,{0x00}},
  {0x8A,1,{0x08}},{0x8B,1,{0x02}},{0x8C,1,{0xD8}},{0x8D,1,{0x04}},{0x8E,1,{0x00}},
  {0x8F,1,{0x00}},{0x90,1,{0x48}},{0x91,1,{0x00}},{0x92,1,{0x0A}},{0x93,1,{0x02}},
  {0x94,1,{0xDA}},{0x95,1,{0x04}},{0x96,1,{0x00}},{0x97,1,{0x00}},{0x98,1,{0x48}},
  {0x99,1,{0x00}},{0x9A,1,{0x0C}},{0x9B,1,{0x02}},{0x9C,1,{0xDC}},{0x9D,1,{0x04}},
  {0x9E,1,{0x00}},{0x9F,1,{0x00}},{0xA0,1,{0x48}},{0xA1,1,{0x00}},{0xA2,1,{0x05}},
  {0xA3,1,{0x02}},{0xA4,1,{0xD5}},{0xA5,1,{0x04}},{0xA6,1,{0x00}},{0xA7,1,{0x00}},
  {0xA8,1,{0x48}},{0xA9,1,{0x00}},{0xAA,1,{0x07}},{0xAB,1,{0x02}},{0xAC,1,{0xD7}},
  {0xAD,1,{0x04}},{0xAE,1,{0x00}},{0xAF,1,{0x00}},{0xB0,1,{0x48}},{0xB1,1,{0x00}},
  {0xB2,1,{0x09}},{0xB3,1,{0x02}},{0xB4,1,{0xD9}},{0xB5,1,{0x04}},{0xB6,1,{0x00}},
  {0xB7,1,{0x00}},{0xB8,1,{0x48}},{0xB9,1,{0x00}},{0xBA,1,{0x0B}},{0xBB,1,{0x02}},
  {0xBC,1,{0xDB}},{0xBD,1,{0x04}},{0xBE,1,{0x00}},{0xBF,1,{0x00}},{0xC0,1,{0x10}},
  {0xC1,1,{0x47}},{0xC2,1,{0x56}},{0xC3,1,{0x65}},{0xC4,1,{0x74}},{0xC5,1,{0x88}},
  {0xC6,1,{0x99}},{0xC7,1,{0x01}},{0xC8,1,{0xBB}},{0xC9,1,{0xAA}},{0xD0,1,{0x10}},
  {0xD1,1,{0x47}},{0xD2,1,{0x56}},{0xD3,1,{0x65}},{0xD4,1,{0x74}},{0xD5,1,{0x88}},
  {0xD6,1,{0x99}},{0xD7,1,{0x01}},{0xD8,1,{0xBB}},{0xD9,1,{0xAA}},{0xF3,1,{0x01}},
  {0xF0,1,{0x00}},
  {0x3A,1,{0x55}},            // COLMOD: RGB565
  {0x36,1,{0x00}},            // MADCTL
  {0x21,0,{}},                // inversion on
  {0x11,0,{},120},            // sleep out
  {0x29,0,{}},                // display on
};

static void send_cmd(uint8_t cmd, const uint8_t *data, size_t len) {
  spi_transaction_t t = {};
  t.cmd = OP_CMD;
  t.addr = (uint32_t)cmd << 8;
  t.length = len * 8;
  t.tx_buffer = len ? data : nullptr;
  ESP_ERROR_CHECK(spi_device_polling_transmit(dev, &t));
}

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  uint8_t c[4] = {uint8_t(x0 >> 8), uint8_t(x0), uint8_t(x1 >> 8), uint8_t(x1)};
  send_cmd(0x2A, c, 4);
  uint8_t r[4] = {uint8_t(y0 >> 8), uint8_t(y0), uint8_t(y1 >> 8), uint8_t(y1)};
  send_cmd(0x2B, r, 4);
}

void lcd_backlight(uint8_t level) { ledcWrite(0, level); }

void lcd_init() {
  ledcSetup(0, 50000, 8);
  ledcAttachPin(LCD_BL, 0);
  lcd_backlight(0);

  pinMode(LCD_RST, OUTPUT);
  digitalWrite(LCD_RST, LOW);  delay(10);
  digitalWrite(LCD_RST, HIGH); delay(120);

  spi_bus_config_t bus = {};
  bus.mosi_io_num = LCD_D0;     // data0
  bus.miso_io_num = LCD_D1;     // data1
  bus.quadwp_io_num = LCD_D2;   // data2
  bus.quadhd_io_num = LCD_D3;   // data3
  bus.sclk_io_num = LCD_SCK;
  bus.max_transfer_sz = LCD_W * CHUNK_ROWS * 2 + 16;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

  spi_device_interface_config_t cfg = {};
  cfg.command_bits = 8;
  cfg.address_bits = 24;
  cfg.mode = 0;
  cfg.clock_speed_hz = 40 * 1000 * 1000;
  cfg.spics_io_num = LCD_CS;
  cfg.queue_size = 8;
  cfg.flags = SPI_DEVICE_HALFDUPLEX;
  ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &cfg, &dev));

  dma_buf = (uint16_t *)heap_caps_malloc(LCD_W * CHUNK_ROWS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  for (auto &b : strip_buf) b = (uint16_t *)heap_caps_malloc(LCD_W * CHUNK_ROWS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

  for (const InitCmd &c : INIT) {
    send_cmd(c.cmd, c.data, c.len);
    if (c.delay_ms) delay(c.delay_ms);
  }
}

static void retire_one() {
  spi_transaction_t *done;
  ESP_ERROR_CHECK(spi_device_get_trans_result(dev, &done, portMAX_DELAY));
  in_flight[fifo[fifo_head]]--;
  fifo_head = (fifo_head + 1) % 8;
  fifo_len--;
}

void lcd_flush() {
  while (fifo_len) retire_one();
}

uint16_t *lcd_strip(int slot) {
  while (in_flight[slot]) retire_one();
  return strip_buf[slot];
}

static void queue(int slot, spi_transaction_t *t) {
  ESP_ERROR_CHECK(spi_device_queue_trans(dev, t, portMAX_DELAY));
  fifo[(fifo_head + fifo_len) % 8] = slot;
  fifo_len++;
  in_flight[slot]++;
}

void lcd_send_strip(int slot, int y, int rows) {
  uint16_t *b = strip_buf[slot];   // already big-endian
  size_t n = (size_t)LCD_W * rows;
  spi_transaction_t *t = strip_tr[slot];
  memset(t, 0, sizeof(spi_transaction_t) * 3);
  uint16_t y1 = y + rows - 1;
  t[0].flags = SPI_TRANS_USE_TXDATA;
  t[0].cmd = OP_CMD; t[0].addr = 0x2A << 8; t[0].length = 32;
  t[0].tx_data[0] = 0; t[0].tx_data[1] = 0; t[0].tx_data[2] = (LCD_W - 1) >> 8; t[0].tx_data[3] = (LCD_W - 1) & 0xFF;
  t[1].flags = SPI_TRANS_USE_TXDATA;
  t[1].cmd = OP_CMD; t[1].addr = 0x2B << 8; t[1].length = 32;
  t[1].tx_data[0] = y >> 8; t[1].tx_data[1] = y & 0xFF; t[1].tx_data[2] = y1 >> 8; t[1].tx_data[3] = y1 & 0xFF;
  t[2].flags = SPI_TRANS_MODE_QIO;
  t[2].cmd = OP_PIXELS; t[2].addr = 0x2C << 8; t[2].length = n * 16; t[2].tx_buffer = b;
  for (int k = 0; k < 3; k++) queue(slot, &t[k]);
}

void lcd_push(const uint16_t *fb) {
  lcd_flush();
  for (int y = 0; y < LCD_H; y += CHUNK_ROWS) {
    int rows = min(CHUNK_ROWS, LCD_H - y);
    size_t n = (size_t)LCD_W * rows;
    const uint16_t *src = fb + (size_t)y * LCD_W;
    for (size_t i = 0; i < n; i++) dma_buf[i] = __builtin_bswap16(src[i]);  // panel wants big-endian

    set_window(0, y, LCD_W - 1, y + rows - 1);
    spi_transaction_t t = {};
    t.flags = SPI_TRANS_MODE_QIO;   // opcode + address on one line, pixels on four
    t.cmd = OP_PIXELS;
    t.addr = 0x2C << 8;             // RAMWR
    t.length = n * 16;
    t.tx_buffer = dma_buf;
    ESP_ERROR_CHECK(spi_device_polling_transmit(dev, &t));
  }
}
