#!/usr/bin/env python3
"""Give the digits 0-9 of a generated LVGL font one advance width (that of '0'), with each
glyph's ink centred in its cell, and take them out of the font's kerning, so a time does
not shift sideways when a digit changes. Barlow Condensed's own digits are proportional
('1' is much narrower), and its kerning pulls pairs like "41" or "47" together by up to
9 px at 168 px, which moves a centred time every few seconds. Kerning between other
characters (letters) is kept. Running it again on a patched font changes nothing.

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
    src = src[:table.start(2)] + "\n".join(lines) + src[table.end(2):]
    src, n = unkern(src, set(range(first, first + 10)))
    open(path, "w", encoding="utf-8").write(src)
    print(f"  {path}: digits {cell / 16:.1f} px wide, {n} digit kerning entries cleared")


def array(src, name):
    """(match, numbers) of `static const <type> name[] = { ... };`, or (None, None)."""
    m = re.search(r"(" + name + r"\[\] =\s*\{)(.*?)(\};)", src, re.S)
    if not m:
        return None, None
    return m, [int(v) for v in re.findall(r"-?\d+", re.sub(r"/\*.*?\*/", "", m.group(2), flags=re.S))]


def put(src, m, values):
    body = "\n" + "\n".join("    " + ", ".join(str(v) for v in values[i:i + 8]) + "," for i in range(0, len(values), 8))
    return src[:m.start(2)] + body.rstrip(",") + "\n" + src[m.end(2):]


def unkern(src, digits):
    """Zero the kerning of every pair that has a digit on either side."""
    cleared = 0
    m, ids = array(src, "kern_pair_glyph_ids")
    if m:  # pair format: one value per (left, right) glyph-id pair
        mv, vals = array(src, "kern_pair_values")
        for k in range(len(vals)):
            if (ids[2 * k] in digits or ids[2 * k + 1] in digits) and vals[k] != 0:
                vals[k] = 0
                cleared += 1
        src = put(src, mv, vals)
    for side in ("kern_left_class_mapping", "kern_right_class_mapping"):  # class format
        m, classes = array(src, side)
        if not m:
            continue
        for g in digits:  # indexed by glyph id; class 0 = no kerning
            if classes[g] != 0:
                classes[g] = 0
                cleared += 1
        src = put(src, m, classes)
    return src, cleared


for p in sys.argv[1:]:
    patch(p)
