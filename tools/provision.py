#!/usr/bin/env python3
"""Write one puck's identity into its `puck` NVS partition.

Reads tools/pucks.csv (copy tools/pucks.example.csv; the real file is gitignored), builds an NVS image with ESP-IDF's nvs_partition_gen and,
with --port, flashes it to the `puck` partition only. Timer state (the `nvs` partition)
and the firmware are left alone.

Run inside the ESP-IDF environment (. ~/esp/esp-idf/export.sh):

    python tools/provision.py --puck 2 --port /dev/cu.usbmodem1101
    python tools/provision.py --puck 2 --out /tmp/puck2.bin     # build only

Columns: id (1-4), accent (#RRGGBB), chime (0-3), clock_24h (0/1), flip (0/1: flip
face-down to pause/dismiss), auto_rotate (0/1), tz (POSIX TZ string, quote it),
wifi_ssid, wifi_pass. Keep in sync with load_puck_config() in firmware/app/main/hal_esp32.c.

Any cell may be a secret reference instead of a value: `bao:<path>#<field>` reads the field
from OpenBao's KV store with `bao kv get` (log in first; BAO_ADDR must be set), e.g.
`bao:lra/pucks#wifi_pass`. Resolved values are never printed. They exist in plain text only in
the temporary NVS image (deleted on exit, unless --out is given) and on the puck itself.
"""

import argparse
import csv
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PARTITIONS = os.path.join(HERE, '..', 'firmware', 'partitions.csv')
DEFAULT_CSV = os.path.join(HERE, 'pucks.csv')


def puck_partition():
    """(offset, size) of the `puck` partition, read from firmware/partitions.csv."""
    with open(PARTITIONS) as f:
        for line in f:
            cols = [c.strip() for c in line.split('#', 1)[0].split(',')]
            if cols and cols[0] == 'puck':
                return int(cols[3], 0), int(cols[4], 0)
    sys.exit('no "puck" partition in firmware/partitions.csv')


def load_row(path, puck_id):
    if not os.path.exists(path):
        sys.exit(f'{path} not found. Copy tools/pucks.example.csv to tools/pucks.csv and fill it in.')
    with open(path, newline='') as f:
        for row in csv.DictReader(f):
            if row['id'].strip() == str(puck_id):
                return {k: (v or '').strip() for k, v in row.items()}
    sys.exit(f'puck {puck_id} not in {path}')


_bao_cache = {}


def bao_field(ref):
    """Value of a `bao:<path>#<field>` reference, read with the OpenBao CLI."""
    path, sep, field = ref[len('bao:'):].partition('#')
    if not sep or not path or not field:
        sys.exit(f'bad secret reference {ref!r}: use bao:<path>#<field>')
    if path not in _bao_cache:
        try:
            out = subprocess.run(['bao', 'kv', 'get', '-format=json', path],
                                 check=True, capture_output=True, text=True).stdout
        except FileNotFoundError:
            sys.exit('bao CLI not found (brew install openbao)')
        except subprocess.CalledProcessError as e:
            sys.exit(f'bao kv get {path} failed: {e.stderr.strip()}')
        data = json.loads(out)['data']
        if isinstance(data.get('data'), dict) and 'metadata' in data:  # KV v2 wraps the fields
            data = data['data']
        _bao_cache[path] = data
    if field not in _bao_cache[path]:
        sys.exit(f'no field {field!r} in bao secret {path}')
    return str(_bao_cache[path][field])


def resolve_secrets(row):
    """Replace bao: references with their values. Returns the keys that came from bao."""
    secret = set()
    for key, value in row.items():
        if value.startswith('bao:'):
            row[key] = bao_field(value)
            secret.add(key)
    return secret


def validate(row):
    pid = int(row['id'])
    if not 1 <= pid <= 4:
        sys.exit('id must be 1-4')
    if not re.fullmatch(r'#?[0-9A-Fa-f]{6}', row['accent']):
        sys.exit(f'accent must be #RRGGBB, got {row["accent"]!r}')
    for key in ('chime', 'clock_24h', 'flip', 'auto_rotate'):
        int(row.get(key) or 0)
    if 'YOUR_' in row['wifi_ssid'] or 'YOUR_' in row['wifi_pass']:
        print('warning: Wi-Fi still has placeholder values; time sync will not work', file=sys.stderr)
    if len(row['wifi_ssid']) > 32 or len(row['wifi_pass']) > 63:
        sys.exit('Wi-Fi SSID max 32 characters, password max 63')
    if len(row['tz']) > 63:
        sys.exit('tz too long (max 63)')


def nvs_csv(row):
    accent = int(row['accent'].lstrip('#'), 16)
    lines = [
        ['key', 'type', 'encoding', 'value'],
        ['puck', 'namespace', '', ''],
        ['id', 'data', 'u8', row['id']],
        ['accent', 'data', 'u32', str(accent)],
        ['chime', 'data', 'u8', row.get('chime') or '0'],
        ['h24', 'data', 'u8', row.get('clock_24h') or '0'],
        ['flip', 'data', 'u8', row.get('flip') or '0'],
        ['rot', 'data', 'u8', row.get('auto_rotate') or '0'],
        ['tz', 'data', 'string', row['tz'] or 'UTC0'],
        ['ssid', 'data', 'string', row['wifi_ssid']],
        ['pass', 'data', 'string', row['wifi_pass']],
    ]
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--puck', type=int, required=True, help='puck id 1-4')
    ap.add_argument('--csv', default=DEFAULT_CSV, help='puck table (default tools/pucks.csv)')
    ap.add_argument('--port', help='serial port: flash the puck partition after building')
    ap.add_argument('--out', help='where to write the NVS image (default: a temp file)')
    args = ap.parse_args()

    row = load_row(args.csv, args.puck)
    from_bao = resolve_secrets(row)
    validate(row)
    offset, size = puck_partition()

    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, 'puck.csv')
        with open(src, 'w', newline='') as f:
            csv.writer(f).writerows(nvs_csv(row))
        out = args.out or os.path.join(tmp, f'puck{args.puck}.bin')
        subprocess.run([sys.executable, '-m', 'esp_idf_nvs_partition_gen', 'generate', src, out, hex(size)],
                       check=True, stdout=subprocess.DEVNULL)
        wifi = ('from bao' if 'wifi_ssid' in from_bao else repr(row['wifi_ssid'])) if row['wifi_ssid'] else 'none'
        print(f'puck {args.puck}: accent {row["accent"]}, chime {row.get("chime")}, tz {row["tz"]!r}, '
              f'wifi {wifi} -> {out} ({size} bytes)')

        if args.port:
            subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3', '--port', args.port,
                            'write_flash', hex(offset), out], check=True)
            print(f'flashed to {args.port} at {hex(offset)}. Reset the puck to apply.')


if __name__ == '__main__':
    main()
