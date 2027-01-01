#!/usr/bin/env python3
"""Makes what the player's page of plugins is fed with (docs/guides/PLUGINS.md).

    plugin_pack.py keygen KEY.pem
        A new pair of keys. The file is the half that signs: it stays with whoever
        publishes, apart from the sources. Prints the line for plugin_key.h.

    plugin_pack.py pack KEY.pem OUT FOLDER...
        OUT/<id>-<version>.zip of each folder, and OUT/catalog.signed of every
        package in OUT (the newest one of each plugin).

    plugin_pack.py catalog KEY.pem OUT
        The catalog alone.

    plugin_pack.py check KEY.pem OUT
        Reads all of it back the way the player does.

A plugin's folder:

    plugin.json   the manifest without "format", "icon" and "files"
    icon.png      a square one, 116 points or more: what is opaque in it is drawn.
                  Or two drawn for their size, icon-58.png and icon-34.png
    files/        what is put on the card, no folders in it

Needs the openssl program (1.1.1 or later) and, for the icon, Pillow.
"""

import base64
import hashlib
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import zipfile

ICON_SIZES = (58, 34)  # on a tile, in a row: plugins.h
FILES_MAX = 16
SIGNED_MAX = 64 * 1024
TEXTS = {"name": 63, "about": 159, "text": 1599}
TRACK_MAX = 3  # the lines a plugin adds to the menu of a track, "track"
SPKI = bytes.fromhex("302a300506032b6570032100")  # what stands before the 32 bytes of a public key


def fail(text):
    sys.exit("plugin_pack: " + text)


def openssl(*args, data=None):
    done = subprocess.run(["openssl", *args], input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if done.returncode:
        fail("openssl %s: %s" % (args[0], done.stderr.decode(errors="replace").strip()))
    return done.stdout


def public_key(pem):
    der = openssl("pkey", "-in", pem, "-pubout", "-outform", "DER")
    if not der.startswith(SPKI) or len(der) != len(SPKI) + 32:
        fail("%s is not an Ed25519 key" % pem)
    return der[len(SPKI):]


def message(what, body):
    return b"sonix-" + what.encode() + b"\n" + body


def sign(pem, what, body):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "message")
        with open(path, "wb") as file:
            file.write(message(what, body))
        signature = openssl("pkeyutl", "-sign", "-inkey", pem, "-rawin", "-in", path)
    return b"sonix-signed-1 %s %s\n" % (what.encode(), base64.b64encode(signature)) + body


def opened(key, what, data):
    head, _, body = data.partition(b"\n")
    words = head.split(b" ")
    if len(words) != 3 or words[0] != b"sonix-signed-1" or words[1] != what.encode():
        fail("not a signed " + what)
    with tempfile.TemporaryDirectory() as folder:
        paths = [os.path.join(folder, name) for name in ("key", "signature", "message")]
        for path, part in zip(paths, (SPKI + key, base64.b64decode(words[2]), message(what, body))):
            with open(path, "wb") as file:
                file.write(part)
        openssl("pkeyutl", "-verify", "-pubin", "-keyform", "DER", "-inkey", paths[0], "-rawin", "-sigfile", paths[1], "-in", paths[2])
    return json.loads(body)


def packed_json(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode()


def icon_opened(path):
    from PIL import Image

    picture = Image.open(path)
    alpha = picture.convert("RGBA").getchannel("A")
    if alpha.getextrema()[0] == 255:
        fail("%s has nothing transparent in it: the whole square would be drawn" % path)
    return alpha


def icon_bytes(folder):
    own = [os.path.join(folder, "icon-%d.png" % size) for size in ICON_SIZES]
    if all(os.path.exists(path) for path in own):
        pictures = [icon_opened(path) for path in own]
        for size, picture, path in zip(ICON_SIZES, pictures, own):
            if picture.size != (size, size):
                fail("%s is not %d by %d" % (path, size, size))
        return b"".join(picture.tobytes() for picture in pictures)
    path = os.path.join(folder, "icon.png")
    if not os.path.exists(path):
        return None
    picture = icon_opened(path)
    if picture.width != picture.height or picture.width < 2 * ICON_SIZES[0]:
        fail("%s: a square of %d points or more is wanted" % (path, 2 * ICON_SIZES[0]))
    return b"".join(picture.resize((size, size)).tobytes() for size in ICON_SIZES)


def texts(manifest, key, longest=None):
    longest = longest or TEXTS[key]
    value = manifest.get(key, "")
    given = value if isinstance(value, dict) else {"en": value}
    if isinstance(value, dict) and "en" not in value:
        fail("%s: \"%s\" is not there in English, which the other languages fall back on" % (manifest.get("id"), key))
    for language, text in given.items():
        if len(text.encode()) > longest:
            fail("%s: \"%s\" in \"%s\" is longer than %d bytes" % (manifest.get("id"), key, language, longest))
    return value


def track_items(ident, given):
    if len(given) > TRACK_MAX:
        fail("%s: up to %d lines in the menu of a track" % (ident, TRACK_MAX))
    items = []
    for one in given:
        item = {"open": one.get("open", ""), "title": texts(dict(one, id=ident), "title", 63), "icon": one.get("icon", "")}
        if not item["open"] or len(item["open"].encode()) > 31 or not item["title"] or len(item["icon"]) > 11:
            fail("%s: a line of \"track\" has a title, an \"open\" of up to 31 bytes and the name of an icon" % ident)
        if one.get("album"):
            item["album"] = True
        items.append(item)
    return items


def pack(pem, out, folder):
    with open(os.path.join(folder, "plugin.json"), encoding="utf-8") as file:
        given = json.load(file)
    ident = given.get("id", "")
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,15}", ident):
        fail("%s: the id is up to 16 of a-z, 0-9 and \"-\"" % folder)
    if not re.fullmatch(r"\d+(\.\d+){0,3}", given.get("version", "")):
        fail("%s: the version is numbers and dots" % ident)
    if given.get("kind") not in ("pages", "service"):
        fail("%s: the kind is \"pages\" or \"service\"" % ident)
    if not given.get("name"):
        fail("%s has no name" % ident)
    strange = set(given) - {"id", "version", "kind", "entry", "screen", "listens", "track", "author", "needs", *TEXTS}
    if strange:
        fail("%s: nothing is known of \"%s\"" % (ident, "\", \"".join(sorted(strange))))
    manifest = {"format": 1, "id": ident, "version": given["version"], "kind": given["kind"], "entry": given.get("entry", "")}
    if given.get("screen"):
        manifest["screen"] = given["screen"]
    if given.get("listens"):
        manifest["listens"] = True
    if given.get("track"):
        manifest["track"] = track_items(ident, given["track"])
    for key in TEXTS:
        if given.get(key):
            manifest[key] = texts(given, key)
    for key in ("author", "needs"):
        if given.get(key):
            manifest[key] = given[key]
    icon = icon_bytes(folder)
    if icon:
        manifest["icon"] = base64.b64encode(icon).decode()

    source = os.path.join(folder, "files")
    names = sorted(os.listdir(source))
    if not names or len(names) > FILES_MAX:
        fail("%s: from one to %d files" % (ident, FILES_MAX))
    if manifest["entry"] not in names:
        fail("%s: \"entry\" is not one of the files" % ident)
    if manifest.get("screen", manifest["entry"]) not in names:
        fail("%s: \"screen\" is not one of the files" % ident)
    contents = {}
    for name in names:
        path = os.path.join(source, name)
        if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]{0,62}", name) or not os.path.isfile(path):
            fail("%s: %s cannot be the name of a file of a plugin" % (ident, name))
        with open(path, "rb") as file:
            contents[name] = file.read()
    manifest["files"] = [{"name": name, "sha256": hashlib.sha256(data).hexdigest()} for name, data in contents.items()]
    signed = sign(pem, "plugin", packed_json(manifest))
    if len(signed) >= SIGNED_MAX:
        fail("%s: the manifest is too long" % ident)

    path = os.path.join(out, "%s-%s.zip" % (ident, manifest["version"]))
    # The same files make the same package, whenever it is made.
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as package:
        for name, data in [("plugin.signed", signed), *contents.items()]:
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.external_attr = (stat.S_IFREG | 0o755) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            package.writestr(info, data)
    print("%s: %d bytes" % (path, os.path.getsize(path)))


def read_package(key, path):
    with zipfile.ZipFile(path) as package:
        manifest = opened(key, "plugin", package.read("plugin.signed"))
        unpacked = 0
        for one in manifest["files"]:
            data = package.read(one["name"])
            unpacked += len(data)
            if hashlib.sha256(data).hexdigest() != one["sha256"]:
                fail("%s: %s is not the file that was signed" % (path, one["name"]))
        if len(package.namelist()) != len(manifest["files"]) + 1:
            fail("%s has files nobody signed" % path)
    return manifest, unpacked


def number(version):
    return [int(part) for part in version.split(".")]


def newest(key, out):
    found = {}
    for name in sorted(os.listdir(out)):
        if name.endswith(".zip"):
            manifest, unpacked = read_package(key, os.path.join(out, name))
            have = found.get(manifest["id"])
            if not have or number(have[1]["version"]) < number(manifest["version"]):
                found[manifest["id"]] = (name, manifest, unpacked)
    return [found[ident] for ident in sorted(found)]


def catalog(pem, out):
    listed = []
    for name, manifest, unpacked in newest(public_key(pem), out):
        with open(os.path.join(out, name), "rb") as file:
            data = file.read()
        listed.append({"package": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "unpacked": unpacked, "plugin": manifest})
    with open(os.path.join(out, "catalog.signed"), "wb") as file:
        file.write(sign(pem, "catalog", packed_json({"format": 1, "plugins": listed})))
    print("%s: %s" % (os.path.join(out, "catalog.signed"), ", ".join("%s %s" % (one["plugin"]["id"], one["plugin"]["version"]) for one in listed) or "nothing"))


def check(pem, out):
    key = public_key(pem)
    with open(os.path.join(out, "catalog.signed"), "rb") as file:
        listed = opened(key, "catalog", file.read())
    for one in listed["plugins"]:
        path = os.path.join(out, one["package"])
        with open(path, "rb") as file:
            data = file.read()
        manifest, unpacked = read_package(key, path)
        if len(data) != one["size"] or hashlib.sha256(data).hexdigest() != one["sha256"] or manifest != one["plugin"] or unpacked != one["unpacked"]:
            fail("%s is not what the catalog says" % path)
        print("%s %s: right" % (manifest["id"], manifest["version"]))


def keygen(pem):
    if os.path.exists(pem):
        fail("%s is there already" % pem)
    old = os.umask(0o077)
    openssl("genpkey", "-algorithm", "ed25519", "-out", pem)
    os.umask(old)
    key = public_key(pem)
    print("\t{" + ", ".join("0x%02x" % byte for byte in key) + "},")


def main(args):
    if len(args) == 2 and args[0] == "keygen":
        keygen(args[1])
    elif len(args) == 3 and args[0] == "catalog":
        catalog(args[1], args[2])
    elif len(args) == 3 and args[0] == "check":
        check(args[1], args[2])
    elif len(args) > 3 and args[0] == "pack":
        os.makedirs(args[2], exist_ok=True)
        for folder in args[3:]:
            pack(args[1], args[2], folder)
        catalog(args[1], args[2])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
