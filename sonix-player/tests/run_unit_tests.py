#!/usr/bin/env python3
"""Build and run every unit test under tests/ in one go: `make test`.

The tests were written one at a time, each with the command that builds it in
a comment at its top ("// cc ... -o /tmp/name"), and until now each was built
and run by hand from that comment.  This runner reads the same comment, so a
test's own build line stays the single source of truth:

  * C tests (tests/*_test.c): the first "// cc" / "// gcc" / "// clang"
    command in the file, continued over following comment lines while they
    end in a backslash or keep naming sources.  The output is redirected from
    /tmp to build_test/, the compiler is $CC, and SAN (by default
    -fsanitize=address,undefined) is added unless the line already chooses a
    sanitizer.  A test whose main() takes arguments (fixtures, devices) is
    built but not run: that needs its own data.
  * Python tests (tests/*_test.py): run with python3 -I from sonix-player/.

Usage:  python3 tests/run_unit_tests.py [-k SUBSTRING] [--no-san] [-j N]
Exit status is non-zero if any test failed to build or failed when run.
"""
import argparse
import concurrent.futures
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent      # sonix-player/
TESTS = ROOT / 'tests'
OUT = ROOT / 'build_test'
COMMENT = re.compile(r'^\s*(//|/\*+|\*)\s?')
CMD_START = re.compile(r'^(cc|gcc|clang)\s')
TIMEOUT = int(os.environ.get('TEST_TIMEOUT', '120'))
KNOWN = TESTS / 'known_failures.txt'


def comment_text(line):
    """The text of a comment line in any of the styles the tests use, or None."""
    m = COMMENT.match(line)
    if not m:
        return None
    return line[m.end():].rstrip().rstrip('*/').strip()


def build_line(path):
    """The build command from a test's leading comment, or None.  The command
    may run over several comment lines; it ends at its -o argument, at a line
    that runs the result, or at the end of the comment."""
    lines = path.read_text(errors='replace').splitlines()[:60]
    for i, line in enumerate(lines):
        text = comment_text(line)
        if text is None or not CMD_START.match(text):
            continue
        parts = [text]
        j = i + 1
        while j < len(lines):
            joined = ' '.join(parts)
            if not parts[-1].endswith('\\') and re.search(r'\s-o\s+\S+', joined):
                break
            nxt = comment_text(lines[j])
            if not nxt or CMD_START.match(nxt) or nxt.startswith(('/tmp/', './', 'python')):
                break
            parts[-1] = parts[-1].rstrip('\\').strip()
            parts.append(nxt)
            j += 1
        cmd = ' '.join(p.rstrip('\\').strip() for p in parts)
        cmd = cmd.split('&&')[0].split('(one line)')[0].strip()
        return cmd
    return None


def known_failures():
    """tests/known_failures.txt: one test name per line, then its reason.
    These are reported, but do not fail `make test` -- the list is the debt
    still to pay, and a test that starts passing is reported too."""
    known = {}
    if KNOWN.exists():
        for line in KNOWN.read_text().splitlines():
            line = line.strip()
            if line and not line.startswith('#'):
                name, _, why = line.partition(' ')
                known[name] = why.strip()
    return known


def takes_args(path):
    text = path.read_text(errors='replace')
    return re.search(r'\bargv\s*\[\s*[1-9]', text) is not None or 'argc ==' in text or 'argc <' in text


def expand_braces(cmd):
    """Run the line through bash so {a,b} lists expand as they did by hand."""
    out = subprocess.run(['bash', '-c', 'printf "%s\\0" ' + cmd], capture_output=True, text=True, cwd=ROOT)
    return [a for a in out.stdout.split('\0') if a]


def prepare(cmd, name, san):
    argv = expand_braces(cmd)
    if not argv:
        return None
    argv[0] = os.environ.get('CC', 'cc')
    if '-o' in argv:
        k = argv.index('-o')
        argv[k + 1] = str(OUT / name)
    else:
        argv += ['-o', str(OUT / name)]
    if san and not any(a.startswith('-fsanitize') for a in argv):
        argv[1:1] = san.split()
    # -Werror on a build line is the test author's choice for their compiler;
    # a newer compiler's new warnings should not hide whether the test passes.
    return [a for a in argv if a != '-Werror']


def run_c(path, san):
    name = path.stem
    cmd = build_line(path)
    if not cmd:
        if path.with_suffix('.py').exists():
            return name, 'VIA-PY', 'built and run by its .py driver'
        return name, 'SKIP', 'no build line'
    argv = prepare(cmd, name, san)
    if not argv:
        return name, 'SKIP', 'unparsable build line'
    b = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True)
    if b.returncode != 0:
        return name, 'BUILD-FAIL', (b.stderr or b.stdout)[-1500:]
    if takes_args(path):
        return name, 'BUILT', 'needs fixtures to run'
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0', UBSAN_OPTIONS='print_stacktrace=1')
    try:
        r = subprocess.run([str(OUT / name)], cwd=ROOT, capture_output=True, text=True, timeout=TIMEOUT, env=env)
    except subprocess.TimeoutExpired:
        return name, 'FAIL', f'timeout after {TIMEOUT}s'
    if r.returncode != 0 or 'runtime error:' in r.stderr:
        return name, 'FAIL', (r.stderr or r.stdout)[-1500:]
    return name, 'PASS', ''


REQUIRED = re.compile(r'the following arguments are required: (.*)')


def py_args(name, missing):
    """Values for the arguments the Python drivers commonly require, or None
    if one of them names something only a device or a baseline tree can give."""
    work = OUT / name
    known = {
        # "the root the host LVGL tree was built in", i.e. sonix-player/ itself
        '--lvgl-root': ROOT,
        '--source-root': ROOT,
        # the drivers make these directories themselves and refuse old ones
        '--results': work,
        '--output': work,
    }
    args = []
    for flag in missing:
        if flag not in known:
            return None, flag
        args += [flag, str(known[flag])]
    if work.exists():
        subprocess.run(['rm', '-rf', str(work)], check=True)
    return args, None


def run_py(path, san):
    name = path.stem
    base = [sys.executable, '-I', str(path)]
    env = dict(os.environ)
    if (ROOT / 'rockbox-toolchain').is_dir():
        env.setdefault('ROCKBOX_TOOLCHAIN_DIR', str(ROOT / 'rockbox-toolchain'))
    try:
        r = subprocess.run(base, cwd=ROOT, capture_output=True, text=True, timeout=TIMEOUT, env=env)
        m = REQUIRED.search(r.stderr) if r.returncode == 2 else None
        if m:
            missing = [a.split()[0] for a in m.group(1).split(', ')]
            extra, unknown = py_args(name, missing)
            if extra is None:
                return name, 'SKIP', f'needs {unknown} (device, baseline or fixture)'
            if san and '--sanitize' in path.read_text(errors='replace'):
                extra.append('--sanitize')
            r = subprocess.run(base + extra, cwd=ROOT, capture_output=True, text=True, timeout=TIMEOUT, env=env)
    except subprocess.TimeoutExpired:
        return name, 'FAIL', f'timeout after {TIMEOUT}s'
    if r.returncode != 0:
        return name, 'FAIL', (r.stderr or r.stdout)[-1500:]
    return name, 'PASS', ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-k', default='', help='only tests whose name contains this')
    ap.add_argument('--no-san', action='store_true', help='build without sanitizers')
    ap.add_argument('-j', type=int, default=os.cpu_count() or 2)
    ap.add_argument('-v', action='store_true', help='print the output of failures')
    args = ap.parse_args()
    san = '' if args.no_san else os.environ.get('SAN', '-fsanitize=address,undefined -fno-omit-frame-pointer')
    OUT.mkdir(exist_ok=True)
    jobs = []
    with concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        for p in sorted(TESTS.glob('*_test.c')):
            if args.k in p.name:
                jobs.append(pool.submit(run_c, p, san))
        for p in sorted(TESTS.glob('*_test.py')):
            if args.k in p.name:
                jobs.append(pool.submit(run_py, p, san))
        results = [j.result() for j in jobs]
    known = known_failures()
    counts = {}
    new_failures = []
    for name, status, detail in sorted(results):
        if status in ('FAIL', 'BUILD-FAIL'):
            if name in known:
                status = 'KNOWN-' + status
            else:
                new_failures.append(name)
        elif status == 'PASS' and name in known:
            status = 'FIXED'   # passes now: take it off known_failures.txt
        counts[status] = counts.get(status, 0) + 1
        if status not in ('PASS', 'VIA-PY'):
            last = detail.strip().splitlines()[-1] if detail.strip() else ''
            print(f'{status:16} {name}  {known.get(name, "") if status.startswith("KNOWN") else last}'[:220])
            if args.v and detail and 'FAIL' in status:
                print('    ' + detail.replace('\n', '\n    '))
    print('summary: ' + ', '.join(f'{k} {v}' for k, v in sorted(counts.items())))
    if new_failures:
        print('NEW FAILURES: ' + ' '.join(new_failures))
    return 1 if new_failures else 0


if __name__ == '__main__':
    sys.exit(main())
