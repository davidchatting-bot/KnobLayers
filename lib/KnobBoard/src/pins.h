#pragma once
// Pin map from Waveshare's ESP32-S3-Knob-Touch-LCD-1.8 Arduino demos.

// ST77916 360x360 round LCD, QSPI
#define LCD_CS    14
#define LCD_SCK   13
#define LCD_D0    15
#define LCD_D1    16
#define LCD_D2    17
#define LCD_D3    18
#define LCD_RST   21
#define LCD_BL    47
#define LCD_W     360
#define LCD_H     360

// Shared I2C bus: CST816 touch (0x15), DRV2605 haptic driver (0x5A)
#define I2C_SDA   11
#define I2C_SCL   12
#define TOUCH_ADDR   0x15
#define DRV2605_ADDR 0x5A

// Rotary encoder (ESP32-S3 side)
#define ENC_A     8
#define ENC_B     7

// PDM microphone
#define MIC_CLK   45
#define MIC_DATA  46

// Battery / system voltage through a 1:2 divider on ADC1_CH0
#define VBAT_PIN  1

// microSD, 4-bit SDMMC
#define SD_CLK    4
#define SD_CMD    3
#define SD_D0     5
#define SD_D1     6
#define SD_D2     42
#define SD_D3     2

