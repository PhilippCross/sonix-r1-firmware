#!/usr/bin/env python3
"""Check what sampling rates an audio daemon advertises for LDAC.

The capability table is a struct in the daemon's own data, so its position
moves whenever the daemon is rebuilt.  What does not move is the pointer to
the endpoint's name, so the table is found through that string instead of a
hard-coded offset.

Exit status is 0 when the receiver offers exactly the expected rate mask and
the sender still offers all four rates.
"""

import re
import struct
import subprocess
import sys

SINK_NAME = b"A2DP Sink (LDAC)"
SOURCE_NAME = b"A2DP Source (LDAC)"
# The LDAC capability struct is the vendor's eight octets - ending with the
# codec id 0x00aa - followed by the sampling-frequency mask and the channel
# mask, so a candidate is only credible when both masks fit the bits LDAC
# defines.  Without that test the search stops at an unrelated pair of bytes.
VENDOR_TAIL = b"\xaa\x00"
SAMPLING_BITS = 0x3c		# 44.1, 48, 88.2, 96 kHz
CHANNEL_BITS = 0x07		# mono, dual channel, stereo


def load_segments(path):
    """Return [(file offset, virtual address, size)] for loaded segments."""

    out = subprocess.run(["readelf", "-lW", path], capture_output=True,
                         text=True, check=True).stdout
    segments = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 6 and parts[0] == "LOAD":
            segments.append((int(parts[1], 16), int(parts[2], 16),
                             int(parts[4], 16)))
    return segments


def file_to_vaddr(segments, offset):
    for seg_off, seg_va, seg_size in segments:
        if seg_off <= offset < seg_off + seg_size:
            return seg_va + (offset - seg_off)
    return None


def rate_masks(data, segments, name):
    """Return the sampling-frequency byte of every table pointing at `name`."""

    match = re.search(re.escape(name + b"\0"), data)
    if match is None:
        return []
    pointer = struct.pack("<I", file_to_vaddr(segments, match.start()))
    masks = []
    for hit in re.finditer(re.escape(pointer), data):
        window = data[hit.start():hit.start() + 160]
        for found in re.finditer(re.escape(VENDOR_TAIL), window):
            at = found.end()
            if at + 2 > len(window):
                continue
            sampling, channel = window[at], window[at + 1]
            if sampling & ~SAMPLING_BITS or channel & ~CHANNEL_BITS:
                continue
            if sampling == 0 or channel == 0:
                continue
            masks.append(sampling)
            break
    return masks


def main():
    if len(sys.argv) != 4:
        print("usage: %s DAEMON SINK_MASK SOURCE_MASK" % sys.argv[0],
              file=sys.stderr)
        return 2

    path = sys.argv[1]
    want_sink, want_source = int(sys.argv[2], 0), int(sys.argv[3], 0)
    data = open(path, "rb").read()
    segments = load_segments(path)
    failed = False

    for label, name, want in (("receiver", SINK_NAME, want_sink),
                              ("sender", SOURCE_NAME, want_source)):
        masks = rate_masks(data, segments, name)
        if not masks:
            print("%s: no LDAC endpoint found in %s" % (label, path),
                  file=sys.stderr)
            failed = True
        elif any(mask != want for mask in masks):
            print("%s: LDAC rates %s, expected 0x%02x" %
                  (label, " ".join("0x%02x" % m for m in masks), want),
                  file=sys.stderr)
            failed = True
        else:
            print("%s: LDAC rates 0x%02x" % (label, want))

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
