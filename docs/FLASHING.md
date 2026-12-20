# Flashing

## The easy way

Open the KnobLayers web page in Chrome or Edge on a desktop, plug in the knob and click
**Connect**. The page asks the knob for its firmware version: if KnobLayers isn't there it
offers **Install**, and if the site has a newer build it offers **Update**. Either way,
layers you have already sent are kept. Each build reports its version (the git commit)
in reply to `HELLO`; builds made locally report `dev` and are never flagged as old.

## USB-C orientation picks the chip

The board has two microcontrollers and one USB-C socket. The way round the plug goes
decides which one you talk to:

- one way: the **ESP32-S3** (it appears as "USB JTAG/serial debug unit"). KnobLayers runs here.
- flipped: the second **ESP32**, through the board's USB-to-serial bridge. KnobLayers
  doesn't use it; it runs Waveshare's factory firmware.

Neither needs a button press: the S3's built-in USB can always enter download mode, and
the bridge drives the ESP32's EN and IO0 lines. There is no BOOT button. If firmware ever
disables the S3's USB pins (GPIO19/20), hold GPIO0 (on the 10-pin PH1.27 header) to GND
while powering on.

## By hand

The GitHub Actions run for each commit has the firmware parts as an artifact. With
[esptool-js](https://espressif.github.io/esptool-js/) or `esptool.py`, write them at:

| File | Offset |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

or build and upload with PlatformIO: `pio run -e layerview -t upload`.

## Back to the factory firmware

Waveshare publishes the factory images for both chips in the
[ESP32-S3-Knob-Touch-LCD-1.8 BIN download](https://files.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8/ESP32-S3-Knob-Touch-LCD-1.8-BIN.zip)
(linked from the [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8)).
Each is a merged image: erase, then write it at `0x0` with esptool-js, with the plug the
right way round for that chip.
