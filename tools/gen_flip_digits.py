"""
Generate compact KVG outline binary arrays for classic mechanical split-flap digits (0-9).
Each digit is centered at (0, 0) within a ~20x46 box, ideal for 26x54 cards on a 128x64 OLED.
100% original Kaze Labs geometry (zero external font dependencies).
"""
import struct
from pathlib import Path

OP_MOVE = 0x01
OP_LINE = 0x02
OP_CLOSE = 0x05
OP_END = 0xFF


def q12_4(val: float) -> int:
    v = int(round(val * 16.0))
    return max(-32768, min(32767, v))


def emit_rect(x0: float, y0: float, x1: float, y1: float) -> bytes:
    # Shift by (+12, +24) because kvg_draw_ex centers [0..w, 0..h] around (w/2, h/2)
    xa, xb = x0 + 12.0, x1 + 12.0
    ya, yb = y0 + 24.0, y1 + 24.0
    out = bytearray()
    # Solid fill with dense horizontal scanlines (0.85 px step) + crisp outer border
    y = ya
    while y <= yb + 0.01:
        yy = min(y, yb)
        out += bytes([OP_MOVE]) + struct.pack("<hh", q12_4(xa), q12_4(yy))
        out += bytes([OP_LINE]) + struct.pack("<hh", q12_4(xb), q12_4(yy))
        y += 0.85
    # Outer border for sharp edges when folded
    pts = [(xa, ya), (xb, ya), (xb, yb), (xa, yb)]
    out += bytes([OP_MOVE]) + struct.pack("<hh", q12_4(pts[0][0]), q12_4(pts[0][1]))
    for x, py in pts[1:]:
        out += bytes([OP_LINE]) + struct.pack("<hh", q12_4(x), q12_4(py))
    out += bytes([OP_CLOSE])
    return bytes(out)


def build_digit(d: int) -> bytes:
    # Thick, bold condensed split-flap bars inside [-9, 9] x [-22, 22]
    # Segment geometry (t = bar thickness)
    t = 4.6
    L, R = -9.0, 9.0
    T, B = -22.0, 22.0
    M = 0.0
    # 7-segment style chunky rects (with slight overlap for clean joins)
    segs = {
        "a": (L, T, R, T + t),               # top
        "b": (R - t, T, R, M + t * 0.4),     # upper-right
        "c": (R - t, M - t * 0.4, R, B),     # lower-right
        "d": (L, B - t, R, B),               # bottom
        "e": (L, M - t * 0.4, L + t, B),     # lower-left
        "f": (L, T, L + t, M + t * 0.4),     # upper-left
        "g": (L, M - t * 0.5, R, M + t * 0.5), # middle
    }
    map_segs = {
        0: "abcdef",
        1: "bc",
        2: "abged",
        3: "abgcd",
        4: "fgbc",
        5: "afgcd",
        6: "afgedc",
        7: "abc",
        8: "abcdefg",
        9: "abfgcd",
    }
    out = bytearray(b"KV\x18\x30")  # 24x48 nominal box
    if d == 1:
        # Centered bold "1" with subtle top flag like a real flip clock
        out += emit_rect(-1.8, T, 3.0, B)
        out += emit_rect(-6.5, T + 4.0, -1.8, T + 8.6)
    else:
        for s in map_segs[d]:
            out += emit_rect(*segs[s])
    out += bytes([OP_END])
    return bytes(out)


def to_c_array(name: str, data: bytes) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i : i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def main():
    out_dir = Path(__file__).resolve().parent.parent
    header_path = out_dir / "kvg_flip_digits.h"

    parts = [
        "#ifndef KVG_FLIP_DIGITS_H",
        "#define KVG_FLIP_DIGITS_H",
        "",
        "#include <stdint.h>",
        "",
        "/* Bold condensed outline split-flap digits 0-9 (KVG Q12.4 binary) */",
        "/* Nominal box: 24x48, centered at (0, 0). Zero external dependencies. */",
        "",
    ]
    total = 0
    for d in range(10):
        blob = build_digit(d)
        total += len(blob)
        parts.append(to_c_array(f"kvg_flip_d{d}", blob))
        parts.append("")

    parts.append("static const uint8_t * const kvg_flip_digits[10] = {")
    parts.append("    " + ", ".join(f"kvg_flip_d{d}" for d in range(10)))
    parts.append("};")
    parts.append("static const uint16_t kvg_flip_digit_lens[10] = {")
    parts.append("    " + ", ".join(f"sizeof(kvg_flip_d{d})" for d in range(10)))
    parts.append("};")
    parts.append("")
    parts.append("#endif /* KVG_FLIP_DIGITS_H */")

    header_path.write_text("\n".join(parts) + "\n", encoding="utf-8")
    print(f"Generated {header_path} (total {total} bytes for all 10 digits)")


if __name__ == "__main__":
    main()
