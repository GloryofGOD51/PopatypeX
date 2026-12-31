#!/usr/bin/env python3
"""Generates src/dll/render/embedded_font.h: a compact 1-bit bitmap font (ASCII + Cyrillic)
rasterized from DejaVu Sans Mono. It is the fallback used by the DLL when GDI text
rendering is unavailable in the game process, so the overlay always has a font.

Usage: python3 scripts/gen_embedded_font.py [path/to/DejaVuSansMono.ttf]
"""
import sys
from PIL import Image, ImageDraw, ImageFont

FONT = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
OUT = "src/dll/render/embedded_font.h"
EM = 32            # rasterized em size in pixels (drawn at ~19 px on a 1080p screen)
PAD = 1            # transparent border around every glyph cell (bilinear filtering)
COLS, ROWS = 16, 12
CODEPOINTS = list(range(32, 127)) + list(range(0x400, 0x460))   # 191 glyphs, same order as Overlay::glyphIndex()

font = ImageFont.truetype(FONT, EM)
ascent, descent = font.getmetrics()
advance = round(font.getlength("M"))
cell_w = advance + 2 * PAD
cell_h = ascent + descent + 2 * PAD
row_bytes = (cell_w + 7) // 8
print(f"DejaVu Sans Mono @ {EM}px: ascent={ascent} descent={descent} advance={advance} cell={cell_w}x{cell_h}")

glyphs = []
ink_total = 0
for cp in CODEPOINTS:
    img = Image.new("L", (cell_w, cell_h), 0)
    draw = ImageDraw.Draw(img)
    draw.fontmode = "1"  # no antialiasing: 1-bit glyphs
    draw.text((PAD, PAD + ascent), chr(cp), font=font, fill=255, anchor="ls")
    bits = bytearray(row_bytes * cell_h)
    px = img.load()
    for y in range(cell_h):
        for x in range(cell_w):
            if px[x, y] >= 128:
                bits[y * row_bytes + x // 8] |= 0x80 >> (x % 8)
                ink_total += 1
    glyphs.append(bits)
if ink_total == 0:
    sys.exit("no ink rendered - wrong font path?")

lines = [
    "// GENERATED FILE - do not edit. Regenerate with: python3 scripts/gen_embedded_font.py",
    "// 1-bit bitmap font rasterized from DejaVu Sans Mono (Bitstream Vera / DejaVu license, free to",
    "// embed). Fallback for systems where GDI text rendering is unavailable inside the game process.",
    "#pragma once",
    "#include <cstdint>",
    "",
    "namespace embedded_font {",
    "",
    f"constexpr int kFontPx = {EM};        // em size the glyphs were rasterized at",
    f"constexpr int kCellW = {cell_w};",
    f"constexpr int kCellH = {cell_h};",
    f"constexpr int kRowBytes = {row_bytes};",
    f"constexpr int kAdvance = {advance};   // monospace",
    f"constexpr int kLineH = {cell_h - PAD};",
    f"constexpr int kNumGlyphs = {len(CODEPOINTS)};   // 32..126, then U+0400..U+045F",
    "",
    "// kNumGlyphs glyphs, kCellH rows each, kRowBytes per row, MSB = leftmost pixel.",
    "static const uint8_t kBits[kNumGlyphs * kCellH * kRowBytes] = {",
]
body = []
for g, bits in enumerate(glyphs):
    label = chr(CODEPOINTS[g]) if chr(CODEPOINTS[g]).isalnum() else ""  # no '\\' etc. in comments
    body.append(f"    // glyph {g}: U+{CODEPOINTS[g]:04X} {label}")
    for y in range(cell_h):
        row = bits[y * row_bytes:(y + 1) * row_bytes]
        body.append("    " + ", ".join(f"0x{b:02X}" for b in row) + ",")
lines += body
lines += ["};", "", "}  // namespace embedded_font", ""]
with open(OUT, "w", encoding="utf-8") as f:
    f.write("\n".join(lines))
print(f"wrote {OUT}: {len(CODEPOINTS)} glyphs, {len(glyphs[0])} bytes each, {ink_total} ink pixels")
