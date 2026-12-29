# R1 Bluetooth daemon build

The R1 stock 2.0 daemon is BlueZ 5.54. Its A2DP reconfiguration can retain a
callback after releasing its reference, or run a delayed callback after freeing
the setup. Both failures are in the daemon, independently of BlueALSA/ALSA.

`sonix-player/tools/bluez/build.sh` rebuilds the same version from the
SHA-256-pinned official tarball. It does not replace system libraries or the
Bluetooth controller firmware. The source patch includes:

- [390c2b0](https://github.com/bluez/bluez/commit/390c2b0885bfb3d301a50b4959e50c31de52b91c):
  release the failed request's callback with its reference; also clean up sender rejection.
- [43ba14bd](https://github.com/bluez/bluez/commit/43ba14bdb34e972a0b72eafeb5d7273ba1fe9837):
  own, cancel and deduplicate the reconfiguration timer.
- Reject missing local/remote endpoints or codec capabilities through the existing error finalizer.
- Preserve HiBy's writable `/usr/data/bluetooth` pairing store, all 14 original
  built-in plugins, SDP compatibility and the A2DP-sink ACL priority command
  (HCI opcode `0xfd1a`, payload `handle, 1, 0`). The latter was checked against
  the original R1 2.0 daemon, SHA-256 `ba69c67d59a63e625bf32aab3fc7d1b4bdecee96f85e6b4acd3220034d685c20`.
- Make the existing byte-valued ATT link-type error conversion explicit;
  no change to integer-valued ATT errors or error values.

## Additional patches

`bluez-5.54-cache-doublefree.patch` - the pairing cache loader scanned
`/usr/data/bluetooth` (on the player `/tmp/kebak` is bind-mounted over it) with
`sscanf(value, "%02hhx:%02hhx", ...)`, which overflows the two byte-valued
arguments on any entry whose type or codec field is wider than one byte. The
device then aborted with a double free while a phone was connecting, and the
sink endpoint disappeared mid-negotiation. The patch bounds the scan with
`%02hhx:%02hhx:%255s`.

`bluez-5.54-media-mtu.patch` - the AVDTP listener (PSM 25) is created with the
kernel default incoming MTU of 672 bytes. The phone's LDAC source emits 673-byte
media SDUs and does not adapt to the sink's MTU, so the kernel discarded every
media packet: negotiation completed, `START_CMD` arrived, the stream reached
`STREAMING` and the audio daemon opened its decoder, but not one byte reached the
socket and the player showed "waiting for audio" until the phone suspended the
stream. Raising the listener's incoming MTU to 680 (`BT_IO_OPT_IMTU`) makes the
accepted media channel inherit it - 680 rather than the 679 the reference
build uses, because the value has to stay a multiple of the 4-byte apt-X
frame: at 679 the phone filled every SDU to 679 bytes, the last frame of
each packet came apart, and plain apt-X played as a low crackle while the
track still advanced. 680 carries the 673-byte LDAC packet and keeps
apt-X frames whole, which is exactly what the reference Compass
firmware does - measured there with `strace` on its daemon and confirmed on this
one through the socket options reported by the audio daemon (`l2cap mtu 1024/679`,
first packet 673 bytes). Incoming LDAC now flows with zero drops.

`bluez-5.54-capsdump.patch` - diagnostic only. Logs the raw bytes of every
incoming A2DP `SET_CONFIGURATION` so a codec selection (vendor id, codec id,
media codec information elements) can be read without a radio sniffer. Safe to
keep; it only writes debug lines.

## Portability of the build

The toolchain's headers are newer than the glibc 2.22 target. Two things are
needed and both are done by `build.sh`:

- `-include tools/bluez/r1-compat.h` (`no-c23.h`) for the C23 signatures the
  newer headers declare.
- a compatibility object providing `stat`, `lstat`, `fstat`, `fstatat`, because
  the newer `sys/stat.h` maps them to the 64-bit `*_time64` variants that glibc
  2.22 does not export. Compile it with `-D_TIME_BITS=32 -std=gnu11`, otherwise
  it exports the time64 symbols and does not satisfy the link. Inject the object
  into `src/.libs/libshared-glib.a` before the final link.

## Build and test

Use a complete MIPS glibc 2.22 sysroot with target GLib, D-Bus and ALSA headers,
libraries and pkg-config files. Never mix the host's headers/libraries with it.
Set `PKG_CONFIG_LIBDIR` to the target `.pc` directory; optionally set
`CROSS_PREFIX`, `ABI_PYTHON` (Python with pyelftools) and `JOBS`.

```sh
bash sonix-player/tools/bluez/build.sh STOCK_ROOTFS SYSROOT NEW_WORK_DIR NEW_OUTPUT_DIR
python3 sonix-player/tests/bluez_lifecycle_test.py --source NEW_WORK_DIR/bluez-5.54
```

For negative controls, add `--baseline` pointing to an unpatched 5.54 tree.
Tests extract production functions and use real GLib timers and callback
finalization under ASan/UBSan; transport operations are stubs. They do not
establish whole-daemon, radio, acoustic or other-device acceptance.

The build rejects compiler/linker warnings, checks actual target ABI, and records
source, patch, configuration, compiler, plugin and binary identities. Stage only
the tested `bluetoothd` at `usr/libexec/bluetooth/bluetoothd` in the R1 image.
For the packer, set `R1_BLUETOOTHD` to this file; its `.sha256` receipt is
required alongside it (or set `R1_BLUETOOTHD_SHA256_FILE`). A missing daemon or
hash mismatch stops R1 packaging instead of silently reusing stock BlueZ.
Keep debug symbols, logs and the manifest with local release artifacts. Do not
commit built binaries. Ship corresponding patched GPL sources/build instructions
with a release or provide them through the release's exact source commit.

### Trying a daemon on a running player

`/usr/bin` and `/usr/libexec` are read-only and `/tmp` is mounted `noexec`, so a
test binary has to live under `/usr/data` and be bind-mounted over the stock
path:

```sh
mkdir -p /usr/data/btfix
cp new-bluetoothd /usr/data/btfix/bluetoothd && chmod 755 /usr/data/btfix/bluetoothd
killall bluealsa bluetoothd
mount --bind /usr/data/btfix/bluetoothd /usr/libexec/bluetooth/bluetoothd
setsid /usr/libexec/bluetooth/bluetoothd -E -C -d >/tmp/btd.out 2>&1 </dev/null &
```

Start the stack with `setsid` and `</dev/null`, otherwise the player's exit
signal takes it down. Do not kill `sonix_player`: `sonix_launch` reboots the
unit. The bind mount is gone after a reboot, so the acceptance run below still
has to happen on a packaged image.

Before packaging, exercise successful AAC/SBC changes, rejected changes,
disconnect/reconnect, AVRCP, pause/resume and sleep on R1. Confirm that the daemon
PID stays unchanged, pairings remain, output errors preserve track position and
normal/paused CPU usage does not regress. LDAC acceptance additionally requires a
phone that emits LDAC: confirm the media channel's incoming MTU is at least 673,
that the first media packet arrives within a second of `START_CMD`, and that a
rate change during a track does not tear the stream down. Other
hardware/profiles need separate acceptance; an ABI check alone cannot prove them.
