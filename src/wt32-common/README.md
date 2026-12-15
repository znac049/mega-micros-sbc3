# Shared code for the WT32-ETH01 projects

Components used by both `wt32-netbridge` and `wt32-ppp-router`. Each
project's top-level `CMakeLists.txt` adds this folder with
`EXTRA_COMPONENT_DIRS`, so PlatformIO and `idf.py` both build it.

## oled_status

Drives an SH1107 128x128 OLED on I2C (the same card as on SBC-3) as a
status screen of 8 lines × 16 characters:

```c
oled_status_init(33, 32);                    // SDA, SCL
oled_status_line(0, "PPP router");
oled_status_inverse(0, true);                // title bar
oled_status_line(2, IPSTR, IP2STR(&ip));
```

* It's safe to call from any task, an event handler or the lwIP thread:
  setting a line only updates a buffer.
* A low-priority task redraws the display every 200 ms, and sends only
  the 8-pixel pages that have changed.
* If no display answers at 0x3C, `oled_status_init()` returns
  `ESP_ERR_NOT_FOUND` and every other call does nothing.

It uses the same controller setup, I2C address (0x3C) and offsets (0x60,
0x60) as Mega-DOS's driver in `src/mega-dos/devices/sh1107.c`. If your
card needs different values, change `OLED_I2C_ADDR`,
`OLED_DISPLAY_OFFSET` or `OLED_COLUMN_OFFSET` in `oled_status.h`.

The font is `src/fonts/megamono_8x16.c`, compiled from where it is. The
monitor's proportional font is 10 px per digit, which is too wide for an
address like 192.168.100.200 on a 128 px line.

### Wiring

| WT32-ETH01 | OLED card |
|---|---|
| IO33 (header pin 485_EN) | SDA |
| IO32 (header pin CFG) | SCL |
| 3V3 | VCC |
| GND | GND |

Neither project uses IO32 or IO33 for anything else. The UARTs are on
IO5/IO17, and RTS/CTS are on IO14/IO15. The I2C pins have the ESP32's
internal pull-ups turned on, but those are weak, so the pull-ups on the
card do the real work. Most cards have them.
