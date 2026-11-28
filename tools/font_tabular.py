#!/usr/bin/env python3
"""Give the digits 0-9 of a generated LVGL font one advance width (that of '0'), with each
glyph's ink centred in its cell, so a running time does not shift sideways when a digit
changes. Barlow Condensed's own digits are proportional ('1' is much narrower).

Usage: font_tabular.py FONT.c [FONT.c ...]   (called by gen_fonts.sh)
"""
import re
import sys

GLYPH = re.compile(r"\.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), \.ofs_x = (-?\d+)")


def patch(path):
    src = open(path, encoding="utf-8").read()
    # Glyph ids follow the order of the bitmap comments ("/* U+0030 "0" */"), starting at 1.
    order = [int(cp, 16) for cp in re.findall(r"/\* U\+([0-9A-F]{4,6}) ", src)]
    first = order.index(0x30) + 1
    if order[first - 1:first + 9] != list(range(0x30, 0x3A)):
        sys.exit(f"{path}: digits 0-9 are not contiguous")
    table = re.search(r"(glyph_dsc\[\] = \{\n)(.*?)(\n\};)", src, re.S)
    lines = table.group(2).split("\n")
    cell = int(GLYPH.search(lines[first]).group(1))  # advance of '0', in 1/16 px
    for i in range(first, first + 10):
        g = GLYPH.search(lines[i])
        ofs = round((cell / 16 - int(g.group(2))) / 2)
        lines[i] = lines[i].replace(f".adv_w = {g.group(1)},", f".adv_w = {cell},", 1)
        lines[i] = lines[i].replace(f".ofs_x = {g.group(4)}", f".ofs_x = {ofs}", 1)
    open(path, "w", encoding="utf-8").write(src[:table.start(2)] + "\n".join(lines) + src[table.end(2):])
    print(f"  {path}: digits {cell / 16:.1f} px wide")


for p in sys.argv[1:]:
    patch(p)
