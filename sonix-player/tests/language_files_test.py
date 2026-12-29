"""The twelve language files: the same strings in each, the same printf
arguments in each string, one text in the three trees that carry it, and none
of the slips that have been cleaned out of them."""
import re
from pathlib import Path

PLAYER = Path(__file__).resolve().parent.parent
TREES = [PLAYER / "usr/resource/sonix/language"] + [
    PLAYER.parent / "sonix-packer/assets" / model / "usr/resource/sonix/language" for model in ("R1", "R3PII")]
ARGUMENT = re.compile(r"%[-+ #0]*[0-9*]*(?:\.[0-9*]+)?(?:hh|h|ll|l|z)?([a-zA-Z%])")


def strings(path):
    text = path.read_text(encoding="utf-8")
    assert "\r" not in text, path
    found = {}
    for line in text.split("\n"):
        if " = " in line and not line.startswith(";"):
            key, value = line.split(" = ", 1)
            found[key] = value
    return found


names = sorted(p.name for p in TREES[0].glob("*.ini"))
assert len(names) == 12, names
for tree in TREES[1:]:
    assert sorted(p.name for p in tree.glob("*.ini")) == names, tree
    for name in names:
        assert (tree / name).read_bytes() == (TREES[0] / name).read_bytes(), (tree, name)

texts = {name: strings(TREES[0] / name) for name in names}
english = texts["English.ini"]
problems = []
for name, own in texts.items():
    problems += [f"{name}: no {key}" for key in english if key not in own]
    for key, value in own.items():
        # "80%" on its own is no argument: compared where the English has one.
        if key in english and re.search(r"%[sd]", english[key]):
            if sorted(ARGUMENT.findall(english[key])) != sorted(ARGUMENT.findall(value)):
                problems.append(f"{name}: {key}: arguments {ARGUMENT.findall(value)}, English {ARGUMENT.findall(english[key])}")
        if re.search(r"(?<!\.)\.\.\.(?!\.)", value):
            problems.append(f"{name}: {key}: three dots for an ellipsis")
for key, value in texts["Russian.ini"].items():
    if "WiFi" in value or re.search(r"\d ?(kHz|dB|MB|GB|mA|kbps)\b", value):
        problems.append(f"Russian.ini: {key}: {value}")
# Every tag the interface asks for by name, and those of the settings, which are
# mostly in tables. A missing one shows its own name on the screen.
used = set()
for source in (PLAYER / "src").rglob("*.c"):
    text = source.read_text(encoding="utf-8", errors="ignore")
    used |= set(re.findall(r'\btr\("([^"\\]+)"\)', text))
    used |= set(re.findall(r'"((?:unit|power|timeset|musicsettings|remap|appearance|btaudio|kblayout|devoptions)_[a-z0-9_]+)"', text))
problems += [f"no string for {key}" for key in sorted(used - {"devoptions_unlocked"}) if key not in english]  # that one is a setting
assert not problems, "\n".join(problems)
print(f"language_files_test: ok, {len(english)} strings in {len(names)} languages")
