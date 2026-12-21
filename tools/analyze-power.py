"""Summarise a GlassDesk PowerLogs CSV. Uses only the Python standard library."""
import argparse
import csv
from collections import defaultdict
from pathlib import Path


def summarize(path, group_cores):
    data = defaultdict(lambda: [0.0, 0.0, 0.0])
    prev = None
    with path.open(encoding='utf-8-sig', newline='') as f:
        for row in csv.DictReader(f):
            old, prev = prev, row
            if not old or row['screen'] != old['screen']:
                continue
            ms = int(row['monotonic_ms']) - int(old['monotonic_ms'])
            if not 0 < ms <= 12500:
                continue
            if group_cores and row['cores'] != old['cores']:
                continue
            if not all(r.get('net_mW') and r.get('mA') for r in (row, old)):
                continue
            a, b = float(row['mA']), float(old['mA'])
            if min(a, b) >= 20:
                direction = 'charge'
            elif max(a, b) <= -20:
                direction = 'discharge'
            else:
                continue
            key = (direction, row['screen'], row['cores'] if group_cores else 'all')
            totals = data[key]
            totals[0] += ms
            totals[1] += ms * (a + b) / 2
            totals[2] += ms * (float(old['net_mW']) + float(row['net_mW'])) / 2
    print('direction,screen,cores,seconds,mean_mA,mean_mW,net_mWh')
    for k, (ms, current, power) in sorted(data.items()):
        print(','.join(k), f'{ms/1000:.2f}', f'{current/ms:.2f}',
              f'{power/ms:.2f}', f'{power/3600000:.3f}', sep=',')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--cores', action='store_true',
                        help='group by core count and omit intervals spanning a change')
    args = parser.parse_args()
    summarize(args.log, args.cores)
