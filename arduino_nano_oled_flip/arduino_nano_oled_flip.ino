/**
 * KVG Flip Clock — Arduino Nano (ATmega328P / ATmega328PB, 16 MHz)
 * SSD1306 128x64 I2C OLED (0x3C) via Wire.h @ 400 kHz, zero external libraries.
 *
 * Wiring:
 *   OLED VCC -> 5V (or 3.3V)
 *   OLED GND -> GND
 *   OLED SCL -> A5
 *   OLED SDA -> A4
 *
 * Notes:
 *   - Digit streams live in Flash (PROGMEM) via kvg_flip_digits.h + kvg.c.
 *   - Full 128x64 1-bpp framebuffer = 1,024 bytes of SRAM (half of ATmega328's 2 KB).
 *   - Framebuffer is flushed in 16-byte chunks to respect AVR Wire's 32-byte buffer.
 */

#include <Wire.h>
#include <math.h>
#include <stdlib.h>
#include "kvg.h"
#include "kvg_flip_digits.h"

#define OLED_ADDR   0x3C
#define OLED_W      128
#define OLED_H      64
#define OLED_FB_SZ  (OLED_W * OLED_H / 8)

static uint8_t oled_fb[OLED_FB_SZ];

/* ---------- Minimal SSD1306 I2C driver (no external library) ---------- */
static void oled_cmd(uint8_t c) {
    Wire.beginTransmission(OLED_ADDR);
    Wire.write(0x00);
    Wire.write(c);
    Wire.endTransmission();
}

static void oled_init(void) {
    static const uint8_t init_seq[] PROGMEM = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Clock divide
        0xA8, 0x3F, // Multiplex 1/64
        0xD3, 0x00, // Display offset 0
        0x40,       // Start line 0
        0x8D, 0x14, // Charge pump ON
        0x20, 0x00, // Horizontal addressing mode
        0xA1,       // Segment remap
        0xC8,       // COM scan dec
        0xDA, 0x12, // COM pins
        0x81, 0xCF, // Contrast
        0xD9, 0xF1, // Pre-charge
        0xDB, 0x40, // VCOMH
        0xA4,       // Resume RAM
        0xA6,       // Normal display
        0xAF        // Display ON
    };
    Wire.begin();
    Wire.setClock(400000);
    delay(20);
    for (uint8_t i = 0; i < sizeof(init_seq); i++) {
        oled_cmd(pgm_read_byte(&init_seq[i]));
    }
}

static void oled_flush(void) {
    static const uint8_t win_cmd[] PROGMEM = { 0x21, 0, 127, 0x22, 0, 7 };
    for (uint8_t i = 0; i < sizeof(win_cmd); i++) {
        oled_cmd(pgm_read_byte(&win_cmd[i]));
    }
    // AVR Wire buffer is 32 bytes; send 31 data bytes + 1 control byte (0x40) per txn.
    for (uint16_t i = 0; i < OLED_FB_SZ; ) {
        uint8_t chunk = (uint8_t)((OLED_FB_SZ - i >= 31) ? 31 : (OLED_FB_SZ - i));
        Wire.beginTransmission(OLED_ADDR);
        Wire.write(0x40);
        Wire.write(&oled_fb[i], chunk);
        Wire.endTransmission();
        i += chunk;
    }
}

static inline void oled_clear(void) {
    memset(oled_fb, 0, sizeof(oled_fb));
}

static inline void oled_pixel(int16_t x, int16_t y, uint8_t on) {
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
    uint16_t idx = (uint16_t)x + ((uint16_t)(y >> 3) * OLED_W);
    uint8_t mask = (uint8_t)(1U << (y & 7));
    if (on) oled_fb[idx] |= mask;
    else    oled_fb[idx] &= (uint8_t)~mask;
}

static void oled_hline(int16_t x0, int16_t x1, int16_t y, uint8_t on) {
    if (y < 0 || y >= OLED_H) return;
    if (x0 > x1) { int16_t t = x0; x0 = x1; x1 = t; }
    if (x0 < 0) x0 = 0;
    if (x1 >= OLED_W) x1 = OLED_W - 1;
    for (int16_t x = x0; x <= x1; x++) oled_pixel(x, y, on);
}

static void oled_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t on) {
    if (y0 == y1) { oled_hline(x0, x1, y0, on); return; }
    int16_t dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int16_t dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;
    for (;;) {
        oled_pixel(x0, y0, on);
        if (x0 == x1 && y0 == y1) break;
        int16_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void oled_fill_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t on) {
    for (int16_t y = y0; y <= y1; y++) oled_hline(x0, x1, y, on);
}

static void oled_rect(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t on) {
    oled_hline(x0, x1, y0, on);
    oled_hline(x0, x1, y1, on);
    for (int16_t y = y0; y <= y1; y++) {
        oled_pixel(x0, y, on);
        oled_pixel(x1, y, on);
    }
}

/* ---------- Clipped KVG callback for split-flap animation ---------- */
typedef struct {
    int16_t y_min;
    int16_t y_max;
} clip_y_t;

static void _clipped_oled_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, void *ctx) {
    const clip_y_t *c = (const clip_y_t *)ctx;
    if (y0 == y1) {
        if (y0 >= c->y_min && y0 <= c->y_max) {
            oled_hline(x0, x1, y0, 1);
        }
        return;
    }
    int16_t dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int16_t dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;
    for (;;) {
        if (y0 >= c->y_min && y0 <= c->y_max) {
            oled_pixel(x0, y0, 1);
        }
        if (x0 == x1 && y0 == y1) break;
        int16_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* ---------- Fast integer PROGMEM rasterizer for KVG H-line flip digits ---------- */
// Avoids AVR soft-float & double-pass _kvg_count_segments inside kvg_draw_ex.
// Uses exact Q12.4 math from kvg_flip_digits.h (nominal box 24x54).
static void _kvg_draw_digit_fast(const uint8_t *kvg, uint16_t len,
                                 int16_t cx, int16_t cy,
                                 int16_t sy_q8, // 256 = 1.0x
                                 int16_t y_min, int16_t y_max) {
    if (len < 5 || pgm_read_byte(&kvg[0]) != 'K' || pgm_read_byte(&kvg[1]) != 'V') return;
    int16_t src_cx_q4 = (int16_t)pgm_read_byte(&kvg[2]) << 3; // width/2 * 16
    int16_t src_cy_q4 = (int16_t)pgm_read_byte(&kvg[3]) << 3; // height/2 * 16
    int16_t cur_x_q4 = 0, cur_y_q4 = 0;
    uint16_t i = 4;

    while (i < len) {
        uint8_t op = pgm_read_byte(&kvg[i++]);
        if (op == KVG_OP_END) break;
        if (op == KVG_OP_MOVE && i + 4 <= len) {
            cur_x_q4 = (int16_t)(pgm_read_byte(&kvg[i]) | ((uint16_t)pgm_read_byte(&kvg[i + 1]) << 8));
            cur_y_q4 = (int16_t)(pgm_read_byte(&kvg[i + 2]) | ((uint16_t)pgm_read_byte(&kvg[i + 3]) << 8));
            i += 4;
        } else if (op == KVG_OP_LINE && i + 4 <= len) {
            int16_t nx_q4 = (int16_t)(pgm_read_byte(&kvg[i]) | ((uint16_t)pgm_read_byte(&kvg[i + 1]) << 8));
            int16_t ny_q4 = (int16_t)(pgm_read_byte(&kvg[i + 2]) | ((uint16_t)pgm_read_byte(&kvg[i + 3]) << 8));
            i += 4;

            int16_t x0 = cx + ((cur_x_q4 - src_cx_q4 + 8) >> 4);
            int16_t x1 = cx + ((nx_q4 - src_cx_q4 + 8) >> 4);
            int32_t dy = (int32_t)(cur_y_q4 - src_cy_q4) * sy_q8;
            int16_t y0 = cy + (int16_t)((dy + (dy >= 0 ? 2048 : -2048)) >> 12); // / (16 * 256)

            if (cur_y_q4 == ny_q4) {
                if (y0 >= y_min && y0 <= y_max) {
                    oled_hline(x0, x1, y0, 1);
                }
            } else {
                int32_t dy1 = (int32_t)(ny_q4 - src_cy_q4) * sy_q8;
                int16_t y1 = cy + (int16_t)((dy1 + (dy1 >= 0 ? 2048 : -2048)) >> 12);
                clip_y_t c = { y_min, y_max };
                _clipped_oled_line(x0, y0, x1, y1, &c);
            }
            cur_x_q4 = nx_q4;
            cur_y_q4 = ny_q4;
        } else {
            break;
        }
    }
}

/* ---------- Chamfered 28x58 card frame (exact match to STM32 labs) ---------- */
static void _draw_card_frame(int16_t cx) {
    int16_t x0 = cx - 14, x1 = cx + 13;
    int16_t y0 = 3, y1 = 60;
    oled_hline(x0 + 2, x1 - 2, y0, 1);
    oled_hline(x0 + 2, x1 - 2, y1, 1);
    oled_line(x0, y0 + 2, x0, y1 - 2, 1);
    oled_line(x1, y0 + 2, x1, y1 - 2, 1);
    oled_line(x0, y0 + 2, x0 + 2, y0, 1);
    oled_line(x1 - 2, y0, x1, y0 + 2, 1);
    oled_line(x0, y1 - 2, x0 + 2, y1, 1);
    oled_line(x1 - 2, y1, x1, y1 - 2, 1);
}

/* ---------- Symmetric 28x58 flip card ---------- */
static void _draw_flip_card(int16_t cx, uint8_t old_d, uint8_t new_d, float p) {
    const int16_t cy = 32;
    const int16_t half_h = 25;
    _draw_card_frame(cx);

    if (old_d == new_d || p >= 1.0f) {
        _kvg_draw_digit_fast(kvg_flip_digits[new_d], kvg_flip_digit_lens[new_d],
                             cx, cy, 256, 5, 59);
    } else {
        float c = cosf(p * 3.14159265f);
        if (p < 0.5f) {
            int16_t sy_q8 = (int16_t)(c * 256.0f);
            int16_t flap_h = (int16_t)((int32_t)sy_q8 * half_h >> 8);
            int16_t new_top_max = 31 - flap_h;
            int16_t old_flap_min = 32 - flap_h;

            _kvg_draw_digit_fast(kvg_flip_digits[old_d], kvg_flip_digit_lens[old_d],
                                 cx, cy, 256, 33, 59);
            if (new_top_max >= 5) {
                _kvg_draw_digit_fast(kvg_flip_digits[new_d], kvg_flip_digit_lens[new_d],
                                     cx, cy, 256, 5, new_top_max);
            }
            if (sy_q8 > 10 && old_flap_min <= 31) {
                _kvg_draw_digit_fast(kvg_flip_digits[old_d], kvg_flip_digit_lens[old_d],
                                     cx, cy, sy_q8, old_flap_min, 31);
            }
        } else {
            int16_t sy_q8 = (int16_t)(-c * 256.0f);
            int16_t flap_h = (int16_t)((int32_t)sy_q8 * half_h >> 8);
            int16_t old_bot_min = 32 + flap_h;
            int16_t new_flap_max = 32 + flap_h;

            _kvg_draw_digit_fast(kvg_flip_digits[new_d], kvg_flip_digit_lens[new_d],
                                 cx, cy, 256, 5, 31);
            if (old_bot_min <= 59) {
                _kvg_draw_digit_fast(kvg_flip_digits[old_d], kvg_flip_digit_lens[old_d],
                                     cx, cy, 256, old_bot_min, 59);
            }
            if (sy_q8 > 10 && new_flap_max >= 33) {
                _kvg_draw_digit_fast(kvg_flip_digits[new_d], kvg_flip_digit_lens[new_d],
                                     cx, cy, sy_q8, 33, new_flap_max);
            }
        }
    }

    // Center split hinge line
    oled_hline(cx - 13, cx + 12, 32, 0);
}

/* ---------- Clock state & FPS telemetry ---------- */
static const int16_t card_cx[4] = { 15, 45, 83, 113 };
static uint8_t cur_digits[4] = { 1, 2, 0, 0 };
static uint8_t old_digits[4] = { 1, 2, 0, 0 };
static uint32_t flip_start_ms[4] = { 0, 0, 0, 0 };
static uint8_t mm = 12, ss = 0;
static uint32_t last_sec_ms = 0;
static uint32_t fps_start_ms = 0;
static uint16_t fps_frames = 0;

static void _set_digits(uint8_t h_or_m, uint8_t m_or_s, uint32_t now) {
    uint8_t next[4] = {
        (uint8_t)(h_or_m / 10),
        (uint8_t)(h_or_m % 10),
        (uint8_t)(m_or_s / 10),
        (uint8_t)(m_or_s % 10)
    };
    for (uint8_t i = 0; i < 4; i++) {
        if (next[i] != cur_digits[i]) {
            old_digits[i] = cur_digits[i];
            cur_digits[i] = next[i];
            flip_start_ms[i] = now;
        }
    }
}

void setup() {
    pinMode(LED_BUILTIN, OUTPUT);
    Serial.begin(115200);
    Serial.println(F("KVG Flip Clock - Arduino Nano (AVR)"));
    oled_init();
    uint32_t now = millis();
    last_sec_ms = now;
    fps_start_ms = now;
}

void loop() {
    uint32_t now = millis();

    if (now - last_sec_ms >= 1000) {
        last_sec_ms += 1000;
        ss++;
        if (ss >= 60) { ss = 0; mm = (mm + 1) % 60; }
        _set_digits(mm, ss, now);
        digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
    }

    oled_clear();
    for (uint8_t i = 0; i < 4; i++) {
        float p = 1.0f;
        if (old_digits[i] != cur_digits[i]) {
            uint32_t dt = now - flip_start_ms[i];
            p = (dt >= 550) ? 1.0f : ((float)dt / 550.0f);
        }
        _draw_flip_card(card_cx[i], old_digits[i], cur_digits[i], p);
    }

    // Blinking colon between MM and SS
    if (((now / 500) & 1) == 0) {
        oled_fill_rect(62, 20, 65, 23, 1);
        oled_fill_rect(62, 40, 65, 43, 1);
    }

    oled_flush();

    fps_frames++;
    if (now - fps_start_ms >= 2000) {
        uint32_t elapsed = now - fps_start_ms;
        uint16_t fps_x10 = (uint16_t)(((uint32_t)fps_frames * 10000UL) / elapsed);
        Serial.print(F("FPS: "));
        Serial.print(fps_x10 / 10);
        Serial.print('.');
        Serial.println(fps_x10 % 10);
        fps_frames = 0;
        fps_start_ms = now;
    }
}
