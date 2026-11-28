#!/usr/bin/env bash
# Generate LVGL bitmap fonts for the Big Type UI from assets/fonts (Barlow Condensed, OFL).
# Output: ui/fonts/*.c. Re-run after changing sizes or glyph ranges. Needs Node (npx).
set -euo pipefail
cd "$(dirname "$0")/.."

CONV="npx --yes lv_font_conv@1.5.3"
SRC=assets/fonts
OUT=ui/fonts
mkdir -p "$OUT"

DIGITS="0x30-0x3A,0x68"     # 0-9, ':' and 'h' (hours: "1h10")
SIGNS="0x2B,0x2D,0x2212"    # + - and the real minus sign
ASCII="0x20-0x7E"

gen() {  # name size ttf ranges [fallback]
    local name=$1 size=$2 ttf=$3 ranges=$4 fallback=${5:-}
    local extra=()
    [[ -n $fallback ]] && extra=(--lv-fallback "$fallback")
    $CONV --font "$SRC/$ttf" -r "$ranges" --size "$size" --bpp 4 --no-compress --format lvgl \
          --lv-font-name "$name" "${extra[@]}" -o "$OUT/$name.c"
    # LVGL 9 include path, same for firmware (ESP-IDF component) and simulator.
    sed -i.bak -E 's|#include "lvgl/lvgl.h"|#include "lvgl.h"|; s|#include "lvgl.h"|#include "lvgl.h"|' "$OUT/$name.c"
    rm -f "$OUT/$name.c.bak"
    echo "  $name ($size px)"
}

echo "Generating fonts into $OUT"
gen kt_digits_168 168 BarlowCondensed-Bold.ttf     "$DIGITS"
gen kt_digits_150 150 BarlowCondensed-Bold.ttf     "$DIGITS,$SIGNS"
gen kt_digits_56   56 BarlowCondensed-SemiBold.ttf "$DIGITS"
gen kt_text_34     34 BarlowCondensed-Bold.ttf     "$ASCII"
gen kt_text_26     26 BarlowCondensed-Medium.ttf   "$ASCII" lv_font_montserrat_24
gen kt_text_22     22 BarlowCondensed-Medium.ttf   "$ASCII" lv_font_montserrat_20

# Equal-width, unkerned digits, so numbers stand still while they count (in the big time
# and in text too: "ready at", "new time", the picker note).
python3 tools/font_tabular.py "$OUT/kt_digits_168.c" "$OUT/kt_digits_150.c" "$OUT/kt_digits_56.c" \
    "$OUT/kt_text_34.c" "$OUT/kt_text_26.c" "$OUT/kt_text_22.c"
