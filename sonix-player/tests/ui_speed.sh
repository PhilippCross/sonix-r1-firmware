#!/bin/bash
# ui_speed.sh <out dir> [binary]: the interface's speed, screen by screen, as a table.
# Numbers are host milliseconds of the UI thread per frame, without showing the window;
# the player takes about 14 times that, and has 16.7 ms for a frame at 60 a second.
set -u
cd "$(dirname "$0")/.." || exit 1
out=$1
[ -n "${2:-}" ] && export SONIX_UI_TEST_BINARY=$2
mkdir -p "$out"
SONIX_PERF=3600 SONIX_UI_TEST_SPEED=${SONIX_UI_TEST_SPEED:-1} bash tests/run_graphite_ui.sh "$out" > "$out/runner.log" 2>&1
card=$(sed -n 's/^Disposable fixtures retained: \(\/tmp\/sonix-graphite-test\.[A-Za-z0-9]*\)$/\1/p' "$out/runner.log")
[ -n "$card" ] && rm -rf "$card" # 300 MB of a RAM disk a run
python3 - "$out/800/run.log" <<'PY'
import re, sys
name, calls = None, []
print('%-20s %6s %7s %7s %7s %7s %8s %9s %9s' % ('', 'frames', 'avg', 'p50', 'p95', 'max', 'layout', 'kpx', 'cpu ms/s'))
cpu = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'bench: (.*)', line)
    if m:
        if m[1].startswith('call'):
            calls.append(m[1][5:])
        else:
            name = m[1]
        continue
    m = re.search(r'handler cpu ([\d.]+) ms/s', line)
    if m:
        cpu = m[1]
    m = re.search(r'frames (\d+) .*?without flush avg ([\d.]+) p50 ([\d.]+) p95 ([\d.]+) max ([\d.]+), layout avg ([\d.]+).*?px avg (\d+)', line)
    if m and name:
        if not name.startswith('('):
            print('%-20s %6s %7s %7s %7s %7s %8s %9d %9s' % (name, m[1], m[2], m[3], m[4], m[5], m[6], int(m[7]) // 1000, cpu), ' ', '; '.join(calls))
        name, calls = None, []
PY
