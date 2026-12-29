# BlueALSA 5.0 codec-bitrate extension

`sonix-player/tools/bluealsa/build.sh` applies the additive telemetry patch to
BlueALSA commit `1935d6dcb8975f2d7a51aaafe61538d157224623`. It exports the pinned Git
object, ignoring working-tree edits and platform line-ending differences. It also
applies `bluealsa-5.0-ldac-handles.patch`: the stock LDAC decoder and encoder
export incompatible implementations of the same handle create/free symbols.
Each direction resolves its own pair from its exact existing library during
codec setup, before transport workers start. Both directions remain available;
ABR, codec libraries and ALSA plugins are preserved. The two loader references
are bounded for the daemon lifetime; no lookup occurs per audio frame.
It builds only the daemon
for promotion; it does not install anything, replace libraries/plugins, flash
firmware or change the player. The API contract is in `BLUETOOTH_TELEMETRY.md`.

Use Linux with Git, autotools/libtool, pkg-config, make and the matching MIPS
toolchain. Obtain the pristine source from
[BlueALSA](https://github.com/arkq/bluez-alsa), and check out the pinned commit.
The sysroot must contain the device's real GLib, D-Bus, ALSA and codec libraries,
with matching development headers/pkg-config files. Preserve the existing LDAC
decoder compatibility setup used by the system-library build. Resolution uses
the existing system loader (`libdl`) and codec libraries; no runtime library is
installed or upgraded by this fix.

Set these inputs, then run the script:

```sh
export BLUEALSA_SOURCE=/path/to/bluez-alsa
export BLUEALSA_BUILD=/path/to/new/bluealsa-build
export CROSS_COMPILE=/path/to/toolchain/bin/mipsel-rockbox-linux-gnu-
export CC=/path/to/sysroot-aware-compiler-wrapper
export PKG_CONFIG_LIBDIR=/path/to/target/pkgconfig
export PKG_CONFIG_SYSROOT_DIR=/path/to/target/sysroot
export RUNTIME_ROOT=/path/to/target/sysroot
export PYTHON=/path/to/python-with-pyelftools
bash sonix-player/tools/bluealsa/build.sh
```

The compiler wrapper supplies `--sysroot` and the runtime `-rpath-link` paths.
`AUTORECONF` may name a local autotools wrapper. The script rejects an existing
output directory and unsafe math flags; LTO uses `gcc-ar`/`gcc-ranlib` so archives
retain the required symbol index. It keeps the daemon's existing codec/profile
support, O2 optimization and writable `/usr/data` storage.

Artifacts are `bluealsad`, `bluealsad.debug` and `bluealsad.sha256`. Passing its
ABI check does not establish native acceptance. Verify the measured property,
old/new clients, teardown/reconnect, playback/idle CPU and normal sleep on R1.
Only then promote that exact daemon into the frozen R1 overlay and validate the
extracted image. Preserve the existing ALSA plugins, controller firmware and
libraries; do not copy the entire build/install tree over them.

Run `sonix-player/tests/ldac_handle_api_test.c` against `source/src/` from this
build and the real R1 codec libraries. Link the decoder before the encoder to
exercise the original collision. It checks distinct ownership, missing-library
and missing-symbol failures, repeated setup, quality switches, real encode/decode
and 256 bounded allocation lifecycles. Follow with repeated native PCM open/close;
a successful standalone test alone does not establish daemon acceptance.

## R1 4.3.1 daemon

The audio daemon in the R1 image is BlueALSA 4.3.1.  Its receiver endpoint
advertises the four LDAC sampling rates the decoder supports - 44.1, 48, 88.2
and 96 kHz - which is upstream's table and what the vendor firmware offers.

BlueZ answers an incoming AVDTP RECONFIGURE with a reject; `avdtp_reconf_cmd()`
is a stub in 5.54 and in current upstream.  An LDAC source uses that request
when the rate of the playing material differs from the negotiated one.  The
reject is survivable: the phone re-establishes the channel and configures it
for the new rate by itself, which costs an audible pause of about a second and
nothing else.  This was not always believed - the receiver used to be pinned
to 44.1 kHz, on the theory that the reject itself starved the stream.  The
starvation had a different cause: the AVDTP media transport came up with the
kernel default incoming MTU of 672 bytes while an LDAC source sends 673-byte
media SDUs, so every packet was dropped.  See `BLUEZ_BUILD.md` and
`bluez-5.54-media-mtu.patch`.  With that fixed, all four rates were negotiated
and played on a phone that moves between them, and each rejected RECONFIGURE
was followed by a fresh configuration at the requested rate.

`tools/bluealsa/bluealsa-4.3.1-ldac-sink-single-rate.patch` remains in the
tree as history.  The build no longer applies it.

Run `tools/bluealsa/build-r1-daemon.sh`.  It needs a MIPS cross compiler, the
extracted 4.3.1 source archive from deb.debian.org, and an extracted R1
rootfs - the codecs (fdk-aac, openaptx, LDAC) and the GLib and D-Bus
development files it needs are in no archive that matches this platform, so
the sysroot is assembled from the toolchain's headers and the device's own
libraries.  Four things about that sysroot are not obvious and cost a build
each to find:

- `libc.so` and friends in the rootfs are linker scripts naming paths inside
  the device; they are regenerated against the extracted files, which is what
  makes the `NEEDED` entries and the symbol resolution come out as the device
  has them.
- `ldacBT-dec.pc` must exist.  Without it configure prints
  `ldacBT-dec >= 2.0.0 ... no`, `HAVE_LDAC_DECODE` turns off, and the LDAC
  *sink* endpoint is quietly left out of the build - a daemon that still
  lists LDAC among its codecs but cannot receive it.  The script fails rather
  than shipping that.
- The libldac sources Debian packages declare the encoder only.  On this
  device `ldacBT_init_handle_decode()` and `ldacBT_decode()` are exported by
  `libldacdec.so.1`, not by `libldacBT_enc.so.2`, and are added to the header
  with the argument lists BlueALSA 4.3.1 calls them with.
- The toolchain's glibc is newer than the device's 2.22.  `_TIME_BITS=32` and
  `-std=gnu11` keep `time()` and `strtol()` on the entry points that exist
  there, `_FILE_OFFSET_BITS=64` is deliberately not set because it would ask
  for `fcntl64`, which MIPS never had, and the `tools/system-libs` shims plus
  `--wrap=__libc_start_main` cover the rest.

Only `make -C src bluealsa` is run.  The ALSA plugins in the image are the
vendor's, of the same 4.3.1 D-Bus interface, and a shared object must not
receive the crt1 hand-off that the executable needs.

Check the result before promoting it: `tools/system-libs/abicheck.py` against
the same rootfs, and `sonix-packer/check_ldac_caps.py <daemon> 0x20 0x3c`,
which finds the capability tables through the endpoint name strings rather
than through an offset, so it still means something after a rebuild.  Copy the
daemon to `sonix-packer/bluealsa-r1`, refresh `bluealsa-r1.sha256`, and update
`bluealsa-r1.provenance`.  The packer re-reads both masks from the file it is
about to ship, so a stock daemon cannot end up in an image unnoticed.

A BlueZ that answers a reconfiguration it can honour would remove the need for
this restriction altogether; see `BLUEZ_BUILD.md`.
