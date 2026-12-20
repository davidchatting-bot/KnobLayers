#pragma once
#include <stdint.h>

// Minimal ST77916 QSPI driver (Arduino-ESP32 2.x / IDF 4.4 has no QSPI esp_lcd panel IO).
void lcd_init();
void lcd_backlight(uint8_t level);  // 0..255
// Push a full-screen RGB565 framebuffer (native endianness, e.g. GFXcanvas16).
void lcd_push(const uint16_t *fb);

// Pipelined strip output, for drawing while the previous strip is still being sent:
//   uint16_t *b = lcd_strip(slot);        // slot 0 or 1; waits until that buffer is free
//   ...draw LCD_STRIP_ROWS x LCD_W pixels (RGB565, big-endian: the panel's order) into b...
//   lcd_send_strip(slot, y, rows);        // queues it by DMA and returns at once
//   lcd_flush();                          // after the last strip
static const int LCD_STRIP_ROWS = 24;
uint16_t *lcd_strip(int slot);
void lcd_send_strip(int slot, int y, int rows);
void lcd_flush();
