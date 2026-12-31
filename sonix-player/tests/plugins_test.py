#!/usr/bin/env python3
"""Packages as tools/plugin_pack.py makes them, and as somebody else would, for plugins_test.c.

Run: python3 tests/plugins_test.py [--cc CC] [--sanitize]
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import plugin_pack  # noqa: E402
import plugins_mock  # noqa: E402

SOURCES = ('plugins/plugins.c', 'plugins/pluginstore.c', 'plugins/pluginrun.c', 'plugins/signedtext.c', 'net/crypto.c', 'net/openssl_runtime.c',
           'core/sha256.c', 'core/base64.c', 'core/json.c', 'ebook/epub_zip.c', 'ebook/epub_arena.c', 'image/png_scaled.c')

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cc', default='cc')
parser.add_argument('--sanitize', action='store_true')
args = parser.parse_args()


def openssl(*command, data=None):
    return subprocess.run(['openssl', *command], input=data, capture_output=True, check=True).stdout


def signatures(folder):
    """Lines of "<key> <signature> <message>" in hex. The first two are of RFC 8032."""
    lines = ['d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a '
             'e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b -',
             '3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c '
             '92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00 72']
    for length in (1, 31, 32, 63, 64, 111, 112, 127, 128, 129, 1000, 2400):
        key, message, signature = folder / 'one.pem', folder / 'message', folder / 'signature'
        openssl('genpkey', '-algorithm', 'ed25519', '-out', str(key))
        message.write_bytes(hashlib.shake_128(b'%d' % length).digest(length))
        openssl('pkeyutl', '-sign', '-rawin', '-inkey', str(key), '-in', str(message), '-out', str(signature))
        public = openssl('pkey', '-in', str(key), '-pubout', '-outform', 'DER')[-32:]
        lines.append(f'{public.hex()} {signature.read_bytes().hex()} {message.read_bytes().hex()}')
    path = folder / 'signatures.txt'
    path.write_text('\n'.join(lines) + '\n')
    return path


def catalog_with(folder, key, name, change):
    """A copy of the good release in which `change` rewrote a package, with a catalog
    signed over it: what is left to notice is inside the package."""
    shutil.copytree(folder / 'ok', folder / name)
    catalog = json.loads((folder / name / 'catalog.signed').read_bytes().split(b'\n', 1)[1])
    entry = change(folder / name, {one['plugin']['id']: one for one in catalog['plugins']})
    package = folder / name / entry['package']
    data = package.read_bytes()
    entry['sha256'], entry['size'] = hashlib.sha256(data).hexdigest(), len(data)
    body = json.dumps(catalog, ensure_ascii=False).encode()
    (folder / name / 'catalog.signed').write_bytes(plugin_pack.sign(str(key), 'catalog', body))
    return package


def rewritten(path, change):
    with zipfile.ZipFile(path) as package:
        files = {name: package.read(name) for name in package.namelist()}
    change(files)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as package:
        for name, data in files.items():
            package.writestr(name, data)


def main():
    with tempfile.TemporaryDirectory(prefix='plugins-test-') as place:
        folder = Path(place)
        plugins_mock.PROBE = plugins_mock.PROBE.replace('slow) sleep 30 ;;', "slow) sleep 31.25 ;;\nflood) yes '{\"title\": \"more\"}' ;;").replace('http://127.0.0.1:1/', 'https://silent.example/')
        plugins_mock.make(folder, 'https://answer.example')
        key = folder / 'test.pem'

        def swapped(release, entries):
            shutil.copyfile(release / entries['probe']['package'], release / entries['spotify']['package'])
            return entries['spotify']

        def tampered(release, entries):
            rewritten(release / entries['probe']['package'], lambda files: files.update({'run.sh': files['run.sh'] + b'# more\n'}))
            return entries['probe']

        def extra(release, entries):
            rewritten(release / entries['probe']['package'], lambda files: files.update({'more.sh': b'#!/bin/sh\n', '../more.sh': b'#!/bin/sh\n', '/more.sh': b''}))
            return entries['probe']

        catalog_with(folder, key, 'swapped', swapped)
        catalog_with(folder, key, 'tampered', tampered)
        catalog_with(folder, key, 'extra', extra)
        package = catalog_with(folder, key, 'cut', lambda release, entries: entries['spotify'])
        package.write_bytes(package.read_bytes()[:-100])
        (folder / 'nowhere').mkdir()

        (folder / 'many').mkdir()
        plugins = []
        for i in range(17):
            source = folder / 'source' / f'many-{i}'
            plugins_mock.plugin(source, {'id': f'many-{i}', 'version': '1.0', 'kind': 'pages', 'entry': 'run.sh', 'name': f'Number {i}'},
                                {'run.sh': '#!/bin/sh\n'}, [[(6, 6), (20, 20)]])
            plugins.append(str(source))
        plugin_pack.main(['pack', str(key), str(folder / 'nine'), *plugins])
        for path in (folder / 'nine').glob('*.zip'):
            with zipfile.ZipFile(path) as one:
                one.extractall(folder / 'many' / path.name.rsplit('-', 1)[0])

        binary = folder / 'plugins_test'
        command = [args.cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation', '-I' + str(ROOT), str(ROOT / 'tests/plugins_test.c'),
                   *(str(ROOT / 'src/system' / source) for source in SOURCES), '-DHOST_BUILD', '-pthread', '-ldl', '-lm', '-o', str(binary)]
        if args.sanitize:
            command[1:1] = ['-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
        subprocess.run(command, check=True)
        environment = {name: value for name, value in os.environ.items() if not name.startswith('SONIX_')}
        environment['SONIX_PLUGIN_KEY'] = (folder / 'key').read_text()
        done = subprocess.run([str(binary), str(folder), str(signatures(folder))], env=environment, timeout=100)
        sys.exit(done.returncode)


main()
