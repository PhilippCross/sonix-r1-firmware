"""The packer's source-version stamp, on temporary files only.

Two pieces of sonix_firmware_packer.sh are cut out and run as they are:
  * reading "sonix-git:<describe>" out of the player binary, which refuses a
    -dirty or unversioned binary when RELEASE=1 and only warns otherwise;
  * writing it into system-info.json as "sonix_git" on the line before
    build_version, replacing an older one, with the JSON still valid.
"""
from pathlib import Path
import json, os, subprocess, tempfile

root = Path(__file__).resolve().parents[2]
text = (root / 'sonix-packer/sonix_firmware_packer.sh').read_text()

def cut(start_marker, end_marker):
    start = text.index(start_marker)
    return text[start:text.index(end_marker, start)]

read_git = cut('SONIX_GIT="$(LC_ALL=C grep', '\n# sonix_launch has to be')
write_git = cut('\t# The source version on the line before it', '\tsay ""\n')
prelude = 'set -eu\ndie() { echo "die: $*" >&2; exit 9; }\nwarn() { echo "warn: $*" >&2; }\nsay() { :; }\n'

def run(script, env):
    return subprocess.run(['bash', '-c', prelude + script], env=dict(os.environ, **env),
                          capture_output=True, text=True)

with tempfile.TemporaryDirectory(prefix='sonix-packer-git-') as tmp:
    tmp = Path(tmp)
    binary = tmp / 'sonix_player'

    cases = [
        (b'\0junk\0sonix-git:r1-2026-12-08-3-gabc1234\0more', '0', 0, 'r1-2026-12-08-3-gabc1234', False),
        (b'\0sonix-git:abc1234-dirty\0', '0', 0, 'abc1234-dirty', True),
        (b'\0sonix-git:abc1234-dirty\0', '1', 9, None, False),
        (b'\0no version here\0', '0', 0, 'unknown', True),
        (b'\0no version here\0', '1', 9, None, False),
    ]
    for content, release, code, version, warned in cases:
        binary.write_bytes(content)
        r = run(read_git + '\necho "SONIX_GIT=$SONIX_GIT"\n', {'PLAYER_BIN': str(binary), 'RELEASE': release})
        assert r.returncode == code, (content, release, r.stdout, r.stderr)
        if version is not None:
            assert f'SONIX_GIT={version}' in r.stdout, r.stdout
            assert ('warn:' in r.stderr) == warned, r.stderr

    original = {"device-name": "HiBy R1", "OS_version": "1.4.2", "build_version": "0", "ota-repo": "x"}
    for layout, key in (('middle', 'build_version'), ('last', 'Build_version')):
        data = dict(original)
        if layout == 'last':
            del data['build_version']
            data['Build_version'] = '0'
        js = tmp / f'system-info-{layout}.json'
        js.write_text(json.dumps(data, indent=4) + '\n')
        for version in ('first-1-gaaaa', 'second-2-gbbbb'):   # twice: no duplicate line
            r = run(write_git, {'JSON': str(js), 'KEY': f'"{key}"', 'SONIX_GIT': version})
            assert r.returncode == 0, r.stderr
            parsed = json.loads(js.read_text())
            assert parsed['sonix_git'] == version, parsed
            assert js.read_text().count('"sonix_git"') == 1
        assert {k: v for k, v in parsed.items() if k != 'sonix_git'} == data

print('PASS: packer reads the source version from the binary, refuses -dirty/unversioned with RELEASE=1, '
      'and writes one sonix_git line into valid JSON')
