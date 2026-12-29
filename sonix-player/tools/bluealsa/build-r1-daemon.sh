#!/usr/bin/env bash
# Rebuild the R1 audio daemon - BlueALSA 4.3.1 - against the libraries the
# device really has, with the LDAC receiver narrowed to one sampling rate.
#
# The daemon in the shipped image cannot be rebuilt with a normal cross
# sysroot: the codecs it needs (fdk-aac, openaptx, LDAC) and the GLib/D-Bus
# development files are not in any archive matching this platform, and the
# device's glibc (2.22) is older than the one any current toolchain assumes.
# The sysroot this script builds therefore takes its headers from the cross
# toolchain and every runtime library from an extracted R1 rootfs, and then
# writes the few pkg-config files the distribution would have provided.
#
# Required environment:
#   R1_SOURCE    extracted BlueALSA 4.3.1 tree (bluez-alsa_4.3.1.orig.tar.xz)
#   R1_BUILD     new absolute directory for this build
#   R1_SYSROOT   sysroot directory; created and filled by this script
#   R1_ROOTFS    extracted R1 squashfs (its lib/ and usr/lib/ are the ABI)
#   CC           MIPS compiler wrapper or compiler
#   CROSS_COMPILE toolchain prefix ending in a hyphen
# Optional:
#   JOBS         parallelism (default 4)
#   PYTHON       python3 interpreter (default python3)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "$0")" && pwd)
player_dir=$(cd -- "$script_dir/../.." && pwd)
packer_dir=$(cd -- "$player_dir/.." && pwd)/sonix-packer
# The LDAC receiver advertises all four rates it supports (44.1, 48, 88.2
# and 96 kHz), which is upstream's default. It used to be pinned to 44.1 kHz
# here because a phone then never asked for AVDTP RECONFIGURE, which BlueZ
# answers with a reject; with the media MTU fixed the reject only costs a
# short gap while the phone re-establishes the stream, so the pin is gone.

: "${R1_SOURCE:?Set the extracted BlueALSA 4.3.1 source tree}"
: "${R1_BUILD:?Set a new absolute build directory}"
: "${R1_SYSROOT:?Set the cross sysroot directory}"
: "${R1_ROOTFS:?Set the extracted R1 rootfs used as the runtime ABI}"
: "${CC:?Set the MIPS compiler}"
: "${CROSS_COMPILE:?Set the toolchain prefix ending in a hyphen}"
JOBS="${JOBS:-4}"
PYTHON="${PYTHON:-python3}"

case "$R1_BUILD" in /*) ;; *) echo 'Use an absolute build directory' >&2; exit 2 ;; esac
test ! -e "$R1_BUILD" && test ! -L "$R1_BUILD"
test -d "$R1_SOURCE/src" || { echo 'R1_SOURCE has no src/' >&2; exit 2; }
test -d "$R1_ROOTFS/lib" || { echo 'R1_ROOTFS has no lib/' >&2; exit 2; }

# ---------------------------------------------------------------- sysroot ----
mkdir -p -- "$R1_SYSROOT/usr/lib/pkgconfig" "$R1_SYSROOT/usr/include" \
	"$R1_SYSROOT/usr/lib" "$R1_SYSROOT/lib"

# Headers from the cross toolchain; libraries from the device.  The device's
# libc.so is a linker script pointing at libc.so.6, so it must not be copied
# over - it is regenerated below against the real files.
if [ ! -f "$R1_SYSROOT/usr/include/stdio.h" ]; then
	sysroot_default=$("${CC}" --print-sysroot 2>/dev/null || true)
	[ -n "$sysroot_default" ] && [ -d "$sysroot_default/usr/include" ] || {
		echo 'The compiler offers no sysroot headers; point CC at a MIPS cross-gcc' >&2; exit 2; }
	cp -a "$sysroot_default/usr/include/." "$R1_SYSROOT/usr/include/"
fi

for dir in lib usr/lib; do
	for lib in "$R1_ROOTFS/$dir"/*; do
		[ -e "$lib" ] || continue
		case "$(basename "$lib")" in
			*.so|*.so.*) cp -a -L "$lib" "$R1_SYSROOT/${dir}/$(basename "$lib")" 2>/dev/null || true ;;
		esac
	done
done

# The device's libc.so and friends are linker scripts naming paths inside the
# device; rewrite them for this sysroot so the linker resolves symbols against
# the real libraries and records the right NEEDED entries.
for so in libc libm libpthread librt libdl; do
	[ -f "$R1_SYSROOT/lib/${so}.so.6" ] || [ -f "$R1_SYSROOT/usr/lib/${so}.so.6" ] || continue
	target=$([ -f "$R1_SYSROOT/lib/${so}.so.6" ] && echo "$R1_SYSROOT/lib" || echo "$R1_SYSROOT/usr/lib")
	printf 'GROUP ( %s/%s.so.6 )\n' "$target" "$so" > "$R1_SYSROOT/lib/${so}.so"
done

write_pc() {
	local name="$1" description="$2" version="$3" libs="$4" cflags="$5" requires="${6:-}"
	cat > "$R1_SYSROOT/usr/lib/pkgconfig/$name.pc" <<EOF
prefix=/usr
libdir=$R1_SYSROOT/usr/lib
includedir=$R1_SYSROOT/usr/include
Name: $description
Description: Provided by the R1 image, not by a development package
Version: $version
Requires: $requires
Libs: -L\${libdir} $libs
Cflags: -I\${includedir} $cflags
EOF
}

# glib's unix-specific headers come from the libgio the device already ships,
# and the codec libraries have no development packages at all.
write_pc fdk-aac FDK-AAC 2.0.1 -lfdk-aac ''
write_pc bluez BlueZ 5.54 -lbluetooth ''
write_pc libopenaptx libopenaptx 0.2.0 -lopenaptx ''
write_pc ldacBT-enc 'LDAC encoder' 2.0.2.3 -lldacBT_enc ''
write_pc ldacBT-abr 'LDAC adaptive bitrate' 2.0.2.3 -lldacBT_abr ''
write_pc ldacBT-dec 'LDAC decoder' 2.0.2.3 -lldacdec ''
write_pc gio-2.0 GIO 2.62.4 -lgio-2.0 \
	"-I$R1_SYSROOT/usr/include/gio-2.0 -I$R1_SYSROOT/usr/include/glib-2.0 -I$R1_SYSROOT/usr/lib/glib-2.0/include" \
	'glib-2.0, gobject-2.0'
write_pc gio-unix-2.0 'GIO unix specific APIs' 2.62.4 -lgio-2.0 \
	"-I$R1_SYSROOT/usr/include/gio-unix-2.0 -I$R1_SYSROOT/usr/include/gio-2.0 -I$R1_SYSROOT/usr/include/glib-2.0 -I$R1_SYSROOT/usr/lib/glib-2.0/include" \
	'glib-2.0, gio-2.0'
ln -sf libbluetooth.so.3 "$R1_SYSROOT/usr/lib/libbluetooth.so"

# ldacBT_decode and ldacBT_init_handle_decode live in libldacdec on this
# platform - libldacBT_enc does not export them, which is why the shipped
# daemon links libldacdec at all - and the libldac sources Debian packages
# declare the encoder only.  These are the prototypes BlueALSA 4.3.1 calls
# with: six arguments for the initializer, seven for the decode call, pointers
# and ints, which on MIPS o32 fixes the calling convention whatever typedefs
# the vendor header used.  The handle stays void* because that header never
# typedefs it.
ldac_header="$R1_SYSROOT/usr/include/ldacBT.h"
if [ -f "$ldac_header" ]; then
	grep -q 'R1 LDAC decode API' "$ldac_header" && \
		sed -i '/^\/\* --- R1 LDAC decode API/,$d' "$ldac_header"
	cat >> "$ldac_header" <<'EOF'
/* --- R1 LDAC decode API ---------------------------------------------------- */
int ldacBT_init_handle_decode(void *hdl, int channels_mode, int srate,
			      int extra_flags, unsigned short cval1, unsigned short cval2);
int ldacBT_decode(void *hdl, void *encoded, void *pcm, int fmt,
		  int stream_sz, int *bytes_used, int *decoded);
EOF
fi

# ----------------------------------------------------------------- build -----
mkdir -p -- "$R1_BUILD/source" "$R1_BUILD/artifacts"
cp -a -- "$R1_SOURCE/." "$R1_BUILD/source/"
cd -- "$R1_BUILD/source"

mkdir -p m4
"${AUTORECONF:-autoreconf}" --install --force > "$R1_BUILD/autoreconf.log" 2>&1
test -x ./configure || { tail -25 "$R1_BUILD/autoreconf.log"; exit 1; }

cat > "$R1_BUILD/cc" <<EOF
#!/bin/sh
exec $CC --sysroot=$R1_SYSROOT -L$R1_SYSROOT/lib -L$R1_SYSROOT/usr/lib \\
	-Wl,-rpath-link,$R1_SYSROOT/lib:$R1_SYSROOT/usr/lib -Wl,-z,max-page-size=0x1000 \\
	-EL -march=mips32r2 -mabi=32 -mfp32 -mnan=legacy -fno-stack-protector \\
	-U_FORTIFY_SOURCE "\$@"
EOF
chmod 755 "$R1_BUILD/cc"

export CC="$R1_BUILD/cc"
export AR="${CROSS_COMPILE}gcc-ar" RANLIB="${CROSS_COMPILE}gcc-ranlib"
export STRIP="${CROSS_COMPILE}strip"
export PKG_CONFIG_LIBDIR="$R1_SYSROOT/usr/lib/pkgconfig"
export PKG_CONFIG_SYSROOT_DIR="$R1_SYSROOT"
# _TIME_BITS=32 and gnu11: the cross toolchain's glibc is newer than the
# device's 2.22 and would redirect time() and strtol() to 64-bit-time and C23
# entry points that do not exist there.  _FILE_OFFSET_BITS=64 is deliberately
# not set: it makes the newer headers ask for fcntl64, which MIPS never had,
# and a daemon that opens no audio files gains nothing from it.
export CFLAGS="-O2 -march=mips32r2 -mno-madd4 -D_TIME_BITS=32 -std=gnu11 -DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_58 -DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_62"

# Shims for the entry points the newer headers still reference, and the crt1
# hand-off glibc 2.22 expects from an executable built with newer crt objects.
system_libs="$player_dir/tools/system-libs"
compat="$R1_BUILD/compat"; mkdir -p -- "$compat"
for shim in $(sed -n 's/^#ifdef F_//p' "$system_libs/compat.c"); do
	"$R1_BUILD/cc" -Os -fPIC -Wall -Werror "-DF_$shim" -c "$system_libs/compat.c" \
		-o "$compat/$shim.o"
done
"${CROSS_COMPILE}ar" rcs "$compat/libcompat.a" "$compat"/*.o
"$R1_BUILD/cc" -Os -fPIC -Wall -Werror -c "$system_libs/start.c" -o "$compat/start.o"
export LIBS="$compat/libcompat.a -lldacdec"
export LDFLAGS="-Wl,--wrap=__libc_start_main $compat/start.o"
export ac_cv_prog_c_openmp=unsupported

./configure --host="${CROSS_COMPILE%-}" --build=x86_64-linux-gnu --prefix=/usr \
	--sysconfdir=/etc --localstatedir=/usr/data \
	--with-dbusconfdir=/usr/share/dbus-1/system.d \
	--with-alsaplugindir=/usr/lib/alsa-lib --with-alsaconfdir=/etc/alsa/conf.d \
	--enable-aac --enable-aptx --enable-aptx-hd --with-libopenaptx --enable-ldac \
	--disable-aplay --disable-rfcomm "${R1_CONF_DEBUG:---disable-debug}" --disable-static \
	--disable-manpages > "$R1_BUILD/configure.log" 2>&1

grep -q '^#define HAVE_LDAC_DECODE 1$' config.h || {
	echo 'configure did not enable the LDAC decoder; the daemon would not receive LDAC' >&2
	tail -25 "$R1_BUILD/configure.log" >&2; exit 1; }

# The daemon only.  The ALSA plugins in the image are the vendor's and speak
# the same 4.3.1 D-Bus interface; the shared object links would also reject
# the crt1 hand-off above, which belongs to executables.
make -j"$JOBS" -C src bluealsa > "$R1_BUILD/make.log" 2>&1

cp -- src/bluealsa "$R1_BUILD/artifacts/bluealsa${R1_ART_SUFFIX:-}.debug"
"$STRIP" -o "$R1_BUILD/artifacts/bluealsa${R1_ART_SUFFIX:-}" "$R1_BUILD/artifacts/bluealsa${R1_ART_SUFFIX:-}.debug"

"${PYTHON}" "$system_libs/abicheck.py" "$R1_ROOTFS" "$R1_BUILD/artifacts/bluealsa"
"${PYTHON}" "$packer_dir/check_ldac_caps.py" "$R1_BUILD/artifacts/bluealsa" 0x20 0x3c

artifacts="$R1_BUILD/artifacts"
(
	cd -- "$artifacts"
	sha256sum "bluealsa${R1_ART_SUFFIX:-}" > "bluealsa${R1_ART_SUFFIX:-}.sha256"
	"${CROSS_COMPILE}readelf" -d "bluealsa${R1_ART_SUFFIX:-}" | awk '/NEEDED/ {printf "needed %s\n", $NF}' \
		| tr -d '[]' >> "bluealsa${R1_ART_SUFFIX:-}.BUILD.txt"
	printf 'full-rate LDAC receiver (44.1/48/88.2/96 kHz), abi checked against %s, native=unverified\n' \
		"$R1_ROOTFS" >> "bluealsa${R1_ART_SUFFIX:-}.BUILD.txt"
)
printf 'Daemon built; promote it into sonix-packer/bluealsa-r1 and validate the extracted image: %s\n' "$artifacts"
