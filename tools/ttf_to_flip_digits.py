"""
Convert any TrueType/OpenType (.ttf/.otf) bold digit set (0-9) into a solid
scanline-filled KVG header (kvg_flip_digits.h) for the 128x64 OLED Split-Flap Flip Clock.
"""
import io
import struct
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OP_MOVE = 0x01
OP_LINE = 0x02
OP_END = 0xFF

W, H = 24, 54  # Taller nominal KVG card digit box (no runtime scale_y gaps!)


def q12_4(val: float) -> int:
    v = int(round(val * 16.0))
    return max(-32768, min(32767, v))


def rasterize_digit_to_kvg(font: ImageFont.FreeTypeFont, ch: str) -> bytes:
    # Render large then downsample or render straight to exact (W, H) centered
    canvas = Image.new("L", (W * 2, H * 2), 0)
    draw = ImageDraw.Draw(canvas)
    bbox = draw.textbbox((0, 0), ch, font=font)
    gw = bbox[2] - bbox[0]
    gh = bbox[3] - bbox[1]
    ox = (W * 2 - gw) / 2.0 - bbox[0]
    oy = (H * 2 - gh) / 2.0 - bbox[1]
    draw.text((ox, oy), ch, fill=255, font=font)

    # Tight-crop glyph and stretch cleanly to fill 20x50 inside 24x54 (zero scanline gaps!)
    raw_bbox = canvas.getbbox()
    if raw_bbox:
        cropped = canvas.crop(raw_bbox)
        # Preserve width proportion for '1', fill full height for all digits
        target_h = H - 4
        target_w = min(W - 4, max(8, int(round(cropped.width * (W - 4) / max(1, (W * 2) * 0.42)))))
        if ch == "1":
            target_w = min(target_w, 12)
        resized = cropped.resize((target_w, target_h), Image.Resampling.LANCZOS)
        img = Image.new("L", (W, H), 0)
        img.paste(resized, ((W - target_w) // 2, (H - target_h) // 2))
    else:
        img = canvas.resize((W, H), Image.Resampling.LANCZOS)
    px = img.load()

    out = bytearray(b"KV") + bytes([W, H])
    for y in range(H):
        x = 0
        while x < W:
            if px[x, y] >= 120:
                x0 = x
                while x < W and px[x, y] >= 120:
                    x += 1
                x1 = x - 1
                out += bytes([OP_MOVE]) + struct.pack("<hh", q12_4(float(x0)), q12_4(float(y) + 1.0))
                out += bytes([OP_LINE]) + struct.pack("<hh", q12_4(float(x1)), q12_4(float(y) + 1.0))
            else:
                x += 1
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
    zip_path = Path(r"H:\_IA_Generated\_Proyecto_agente\Kazehara_Core\vault\shared\fonts\_archives\Terminus.zip")
    with zipfile.ZipFile(zip_path, "r") as zf:
        font_bytes = zf.read("TerminessNerdFontMono-Bold.ttf")

    # Find largest font size that fits nicely inside 20x50 (2x supersampled -> 40x100)
    best_font = None
    for sz in range(120, 40, -2):
        f = ImageFont.truetype(io.BytesIO(font_bytes), sz)
        bbox = ImageDraw.Draw(Image.new("L", (10, 10))).textbbox((0, 0), "0", font=f)
        if (bbox[2] - bbox[0]) <= 40 and (bbox[3] - bbox[1]) <= 100:
            best_font = f
            print(f"Chosen Terminus Bold size: {sz} (2x supersampled)")
            break

    out_dir = Path(__file__).resolve().parent.parent
    header_path = out_dir / "kvg_flip_digits.h"

    parts = [
        "#ifndef KVG_FLIP_DIGITS_H",
        "#define KVG_FLIP_DIGITS_H",
        "",
        "#include <stdint.h>",
        "",
        "/* Solid scanline-filled Terminus Bold digits 0-9 (KVG Q12.4 binary) */",
        f"/* Nominal box: {W}x{H}. Auto-converted via ttf_to_flip_digits.py. */",
        "",
    ]
    total = 0
    for d in range(10):
        blob = rasterize_digit_to_kvg(best_font, str(d))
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
    print(f"Generated {header_path} (total {total} bytes for all 10 Terminus Bold digits)")


if __name__ == "__main__":
    main()
