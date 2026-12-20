// Diagnostic: log every edge on the knob's two lines with microsecond timestamps.
#include <Arduino.h>
#include <Wire.h>
#include "pins.h"

struct Edge { uint32_t t; uint8_t a, b; };
static Edge q[512];
static volatile uint16_t head = 0;

static void IRAM_ATTR isr() {
  uint16_t h = head;
  q[h & 511].t = micros(); q[h & 511].a = digitalRead(ENC_A); q[h & 511].b = digitalRead(ENC_B);
  head = h + 1;
}

void setup() {
  Serial.begin(115200);
  pinMode(ENC_A, INPUT_PULLUP);
  pinMode(ENC_B, INPUT_PULLUP);
  attachInterrupt(ENC_A, isr, CHANGE);
  attachInterrupt(ENC_B, isr, CHANGE);
  Wire.begin(I2C_SDA, I2C_SCL, 100000);
}

static void scan() {
  Serial.print("I2C scan (SDA 11 / SCL 12):");
  int n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { Serial.printf(" 0x%02X", a); n++; }
  }
  Serial.printf("  (%d devices)\n", n);
}

void loop() {
  static uint16_t tail = 0;
  static uint32_t last = 0, last_scan = 0;
  if (millis() - last_scan > 5000) { last_scan = millis(); scan(); }
  while (tail != head) {
    Edge e = q[tail & 511];
    if (e.t - last > 300000) Serial.println("----");   // gap > 0.3 s: new gesture
    Serial.printf("%10lu us  +%7lu  A=%u B=%u\n", e.t, e.t - last, e.a, e.b);
    last = e.t;
    tail++;
  }
  delay(5);
}
