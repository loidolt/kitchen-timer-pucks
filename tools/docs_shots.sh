#!/usr/bin/env bash
# Render the screenshots used by the docs site into docs/img/sim/*.png (not in git).
# They come from the simulator: every `shot` in sim/scripts/smoke.txt, plus the ready
# screen of each puck (puck1.png .. puck4.png). Needs cmake, ninja, SDL2 and python3.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
sim="$root/build/sim/puck_sim"
out="$root/docs/img/sim"

[ -d "$root/build/sim" ] || cmake -S "$root/sim" -B "$root/build/sim" -G Ninja
cmake --build "$root/build/sim"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"

"$sim" --headless --fresh --state "$tmp/state" --script "$root/sim/scripts/smoke.txt" >/dev/null
for n in 1 2 3 4; do
    "$sim" --headless --fresh --state "$tmp/state$n" --puck "$n" \
        --run "wait 200; shot puck$n.bmp" >/dev/null
done

rm -rf "$out"
mkdir -p "$out"

# BMP (24-bit, as written by sim/headless.c) -> PNG, standard library only.
python3 - "$tmp" "$out" <<'PY'
import pathlib, struct, sys, zlib

src, dst = map(pathlib.Path, sys.argv[1:3])


def chunk(kind, data):
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))


for bmp in sorted(src.glob("*.bmp")):
    d = bmp.read_bytes()
    offset, width, height, bpp = (
        struct.unpack_from("<I", d, 10)[0],
        struct.unpack_from("<i", d, 18)[0],
        struct.unpack_from("<i", d, 22)[0],
        struct.unpack_from("<H", d, 28)[0],
    )
    assert d[:2] == b"BM" and bpp == 24, f"{bmp.name}: not a 24-bit BMP"
    stride = (width * 3 + 3) & ~3
    rows = range(abs(height)) if height < 0 else range(height - 1, -1, -1)  # <0: top-down
    raw = bytearray()
    for y in rows:
        row = d[offset + y * stride : offset + y * stride + width * 3]
        raw += b"\x00" + bytes(row[i + 2 - 2 * (i % 3)] for i in range(len(row)))  # BGR -> RGB
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, abs(height), 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )
    (dst / (bmp.stem + ".png")).write_bytes(png)
    print(f"docs/img/sim/{bmp.stem}.png")
PY
