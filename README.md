<h1 align="center">KVG Flip Clock (128×64 OLED)</h1>

<p align="center">
  <b>Mechanical split-flap flip clock on a 1-bit 128×64 SSD1306 OLED — powered by pure C99 vector graphics (no LVGL, no bitmaps).</b>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-hardware%20verified-D4A034?style=flat-square&labelColor=09090B" alt="Status: Hardware Verified" />
  <img src="https://img.shields.io/badge/display-SSD1306%20128x64-F4F4F5?style=flat-square&labelColor=09090B" alt="SSD1306 128x64" />
  <img src="https://img.shields.io/badge/engine-KVG%20(C99)-D4A034?style=flat-square&labelColor=09090B" alt="KVG C99" />
  <img src="https://img.shields.io/badge/license-MIT-A1A1AA?style=flat-square&labelColor=09090B" alt="MIT License" />
</p>

<p align="center">
  <img src="./docs/hero_flip_clock.jpg" alt="KVG Flip Clock running on 0.96 inch SSD1306 OLED (15:53)" width="72%" />
</p>

---

## Why This Project?

Almost every DIY flip clock uses a color IPS/TFT display (`ST7789`, `GC9A01`) driven by `LVGL` or heavy pre-rendered frame bitmaps. This project brings the **classic mechanical split-flap animation** to a tiny monochrome **`0.96" SSD1306` OLED** using the [**`KVG`**](https://github.com/kzlabs-devs/kvg) binary vector engine — zero heap, zero bitmaps, real-time math.

---

## How the Split-Flap Illusion Works

Each digit card (`~26×54 px` on a `128×64` canvas) is split horizontally along a `1–2 px` hinge line (`y = 32`) using a simple Y-range clip inside the `kvg_line_fn` callback.

During a transition from `old_digit` → `new_digit` (`p` from `0.0` to `1.0`):

1. **Static background:**
   - Top half (`y < 32`): `new_digit`
   - Bottom half (`y >= 32`): `old_digit`
2. **Phase 1 (`0.0 ≤ p < 0.5`) — Fold top card down:**
   - Render `old_digit` top half with `scale_y = cos(p * π)` (`1.0 → 0.0`), anchored at the hinge.
3. **Phase 2 (`0.5 ≤ p ≤ 1.0`) — Unfold bottom card down:**
   - Render `new_digit` bottom half with `scale_y = -cos(p * π)` (`0.0 → 1.0`), anchored at the hinge.

```c
// Same KVG engine primitive used for 3D flips, applied vertically at the hinge:
kvg_draw_ex(digit_kvg, digit_len, card_cx, 32.0f, 1.0f, sy, 0.0f, 1.0f, clipped_oled_line, &clip);
```

---

## Typography Strategy

Unlike small `12 px` UI labels (where native single-stroke fonts win), **48–54 px tall flip digits** have plenty of pixel budget for a **bold, condensed outline `0–9` font** — giving that unmistakable retro desk-clock silhouette with razor-sharp 1-bit contrast.

---

## Target Hardware

- **MCU:** `STM32` (`NUCLEO-F401RE` / `F411` / `G474` / `WB55` / `F103`), `ATmega328PB` (Arduino Nano, `arduino_nano_oled_flip/`), or `ESP32-S3`
- **Display:** `0.96" I2C SSD1306` OLED (`128×64`, DMA framebuffer on STM32; `Wire.h` chunked I2C @ `400 kHz` on AVR)
- **Optional:** DS3231 RTC module or Wi-Fi NTP time sync (on ESP32)

### Measured FPS (`SSD1306 128×64`, `I2C 400 kHz`)

| Target | Build / Notes | **Measured FPS** |
| :--- | :--- | :---: |
| **`STM32G474CEU6`** (`170 MHz`) | Cortex-M4F, `float` (`-O0`), `I2C1 DMA` | **`34.0 – 35.0 FPS`** |
| **`STM32F411CEU6`** (`100 MHz`) | Cortex-M4F, `float` (`-O0`), `I2C1 DMA` | **`31.5 – 33.0 FPS`** |
| **`CH32V003F4P6`** (`48 MHz`) | **RISC-V2A, integer `Q12.4`, no DMA** (`11,940 B` Flash / `1,332 B` RAM) | **`30.0 – 30.7 FPS`** |
| **`STM32WB55CGU6`** (`64 MHz`) | Cortex-M4F, `float` (`-O0`), `I2C1 DMA` | **`27.5 – 28.9 FPS`** |
| **`STM32F103CBT6`** (`72 MHz`) | Cortex-M3 soft-float (`-O0`), `I2C1 DMA` | **`19.8 – 20.4 FPS`** |
| **`ATmega328PB` Nano** (`16 MHz`) | AVR 8-bit, `PROGMEM` + integer `Q12.4`, `Wire.h` (`16,690 B` Flash / `1,457 B` RAM) | **`16.0 – 16.6 FPS`** |

---

## Roadmap

- [x] Compile condensed bold outline `0–9` digits (`Terminus Bold`, `6,940 B`) to `kvg_flip_digits.h`
- [x] Implement Y-clipped `kvg_line_fn` callback with true 1-bit occlusion at the hinge
- [x] First live hardware test on `NUCLEO-F401RE` (`15:30 → 15:53...`)
- [x] Standalone **Arduino Nano (`ATmega328PB @ 16 MHz`)** port in `arduino_nano_oled_flip/` (`PROGMEM` + integer `Q12.4`, `USBasp` + MiniCore, **`16.0 – 16.6 FPS`**, zero external libraries)
- [ ] Add easing curve (`ease-in` fold / slight bounce settle)
- [ ] Capture animated GIF of the split-flap transition
- [ ] Optional DS3231 RTC / Wi-Fi NTP time sync

---

## License

MIT — © 2026 **Kaze Labs**

---

<p align="center">
  <sub><i>Stealth Black &amp; ENIG Gold — Forged at Kaze Labs.</i></sub>
</p>
