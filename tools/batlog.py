#!/usr/bin/env python3
"""Turn BATLOG lines from `idf.py monitor` into a CSV and a runtime estimate.

The firmware samples the battery every 5 min while off the dock and prints the last
session when docked (docs/power.md). Save the monitor output, then:

    python3 tools/batlog.py monitor.txt            # summary
    python3 tools/batlog.py monitor.txt --csv out.csv

Activity codes: 0 active (touch/alarm), 1 timer running, 2 idle.
"""

import argparse
import re
import sys

LINE = re.compile(r'BATLOG (\d+),(\d+),(\d+),(\d+)\s*$')
EMPTY_MV = 3400  # treat as "empty" for the estimate: low-battery cutoff is 3350 mV


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('log')
    ap.add_argument('--csv')
    args = ap.parse_args()

    rows = []
    with open(args.log, errors='replace') as f:
        for line in f:
            if 'BATLOG begin' in line:
                rows = []  # keep only the last dump
            m = LINE.search(line)
            if m:
                rows.append(tuple(int(x) for x in m.groups()))
    if len(rows) < 2:
        sys.exit('need at least two BATLOG samples (stay off the dock for 10+ minutes)')

    if args.csv:
        with open(args.csv, 'w') as f:
            f.write('minute,mv,pct,activity\n')
            for r in rows:
                f.write(','.join(map(str, r)) + '\n')

    (m0, mv0, p0, _), (m1, mv1, p1, _) = rows[0], rows[-1]
    hours = (m1 - m0) / 60
    running = sum(1 for r in rows if r[3] == 1)
    print(f'{len(rows)} samples over {hours:.1f} h ({running} while a timer ran)')
    print(f'battery {mv0} -> {mv1} mV, {p0} -> {p1} %')
    if hours <= 0:
        print("No positive elapsed interval for a discharge estimate.")
        return
    if p0 != 255 and p1 != 255 and p0 > p1:
        per_hour = (p0 - p1) / hours
        print(f'gauge: {per_hour:.1f} %/h  ->  about {100 / per_hour:.1f} h from full')
    if mv0 > mv1:
        per_hour = (mv0 - mv1) / hours
        left = max(0, mv1 - EMPTY_MV) / per_hour
        print(f'voltage: {per_hour:.0f} mV/h  ->  roughly {left:.1f} h more to {EMPTY_MV} mV '
              '(LiPo voltage is not linear: trust the gauge more)')


if __name__ == '__main__':
    main()
