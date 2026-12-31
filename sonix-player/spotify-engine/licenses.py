#!/usr/bin/env python3
"""plugin/LICENSES.txt: whose work the engine is made of, and on what terms.

Run it when Cargo.lock has changed. The same text is written once, with the libraries it
belongs to above it.
"""
import glob
import json
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
TARGET = "x86_64-unknown-linux-musl"  # what cargo knows by name; the libraries are the player's

meta = json.loads(subprocess.run(["cargo", "metadata", "--locked", "--format-version", "1", "--filter-platform", TARGET],
                                 cwd=HERE, check=True, stdout=subprocess.PIPE).stdout)
packages = {package["id"]: package for package in meta["packages"]}
nodes = {node["id"]: node for node in meta["resolve"]["nodes"]}
root = meta["resolve"]["root"]
seen, queue = set(), [root]
while queue:  # what is linked in; what only builds it is not
    for dep in nodes[queue.pop()]["deps"]:
        if any(kind["kind"] is None for kind in dep["dep_kinds"]) and dep["pkg"] not in seen:
            seen.add(dep["pkg"])
            queue.append(dep["pkg"])

texts, without = {}, []
for package in sorted((packages[i] for i in seen), key=lambda p: (p["name"], p["version"])):
    if any("proc-macro" in target["kind"] for target in package["targets"]):
        continue
    folder = os.path.dirname(package["manifest_path"])
    files = sorted(path for path in glob.glob(folder + "/*") if re.match(r"(LICEN[CS]E|COPYING|NOTICE|UNLICENSE)", os.path.basename(path), re.I) and os.path.isfile(path))
    # Where there is a choice the MIT text is the one taken, and it is the shortest.
    mit = [path for path in files if "MIT" in os.path.basename(path).upper()]
    said = package["license"] or "see the text"
    line = "%s %s (%s) %s" % (package["name"], package["version"], said, package["repository"] or "")
    for path in (mit if mit and " AND " not in said else files):
        with open(path, encoding="utf-8", errors="replace") as file:
            body = "\n".join(row.rstrip() for row in file.read().strip().splitlines())
        texts.setdefault(re.sub(r"\s+", " ", body), (body, []))[1].append(line)
    if not files:
        without.append(line)

with open(os.path.join(HERE, "plugin", "LICENSES.txt"), "w", encoding="utf-8") as out:
    out.write("Spotify's engine for Sonix is made of the libraries below. Their sources are at crates.io\n"
              "under the same names and versions. Sonix is not affiliated with Spotify AB.\n\n"
              "The C library is musl 1.2.6, https://musl.libc.org, MIT licence,\n"
              "Copyright (c) 2005-2020 Rich Felker, et al.\n"
              "The standard library is Rust's, https://github.com/rust-lang/rust, MIT OR Apache-2.0.\n"
              "What speaks to Spotify is librespot, https://github.com/librespot-org/librespot, MIT licence,\n"
              "Copyright (c) 2015 Paul Lietar and the contributors to librespot.\n")
    if without:
        out.write("\nWith no text of their own in the package:\n" + "".join("  %s\n" % line for line in without))
    for body, lines in sorted(texts.values(), key=lambda value: value[1][0]):
        out.write("\n%s\n%s\n\n%s\n" % ("=" * 78, "\n".join(sorted(set(lines))), body))
print("%d libraries, %d texts, %d without one" % (len(seen), len(texts), len(without)))
