#!/bin/bash
# Builds Spotify's engine for the player and makes the plugin of it.
#
#   build.sh musl MUSL_SOURCE    once: the C library the engine is linked with, from the
#                                unpacked sources of musl 1.2.6 (musl.libc.org)
#   build.sh [engine]            the engine: one static file for the player's MIPS32r2
#   build.sh test                the engine's own tests, on this computer
#   build.sh plugin KEY.pem OUT  the package of it and the catalog, signed (tools/plugin_pack.py)
#
# Wanted: rustc and cargo 1.100.0 with the library's sources (rust-src), and the player's
# compiler in ../rockbox-toolchain. What is built is kept in $SPOTIFY_BUILD, 2 GB of it, by
# default spotify-build beside the folder of the sources; a Rust in $SPOTIFY_BUILD/toolchain
# is taken before the one of the system.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
work="${SPOTIFY_BUILD:-$(cd "$here/../../.." && pwd)/spotify-build}"
cross="$(cd "$here/.." && pwd)/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-"
target=mipsel-unknown-linux-musl
engine="$work/target/$target/release/sonix-spotify"
mkdir -p "$work"
if [ -x "$work/toolchain/bin/cargo" ]; then PATH="$work/toolchain/bin:$PATH"; fi
export CARGO_HOME="${CARGO_HOME:-$work/cargo}" CARGO_TARGET_DIR="$work/target"

build_musl() {
    local source
    source="$(cd "$1" && pwd)"
    rm -rf "$work/musl-build" "$work/musl"
    mkdir -p "$work/musl-build"
    cd "$work/musl-build"
    # The headers of the player's kernel do not come into it: musl has its own.
    CC="${cross}gcc" AR="${cross}ar" RANLIB="${cross}ranlib" CFLAGS="-O2 -march=mips32r2 -mno-madd4" \
        "$source/configure" --target=mipsel-linux-musl --prefix="$work/musl" --disable-shared --syslibdir="$work/musl/lib"
    make -j"$(nproc)"
    make install
    # Rust asks for libunwind; the compiler's own unwinder is what answers.
    cp "$("${cross}gcc" -march=mips32r2 -print-file-name=libgcc_eh.a)" "$work/musl/lib/libunwind.a"
}

build_engine() {
    [ -f "$work/musl/lib/musl-gcc.specs" ] || { echo "No musl in $work: build.sh musl MUSL_SOURCE comes first" >&2; exit 1; }
    # The player's compiler with musl in place of its glibc, for ring's C and for linking.
    printf '#!/bin/bash\nexec "%sgcc" "$@" -march=mips32r2 -mno-madd4 -specs "%s/musl/lib/musl-gcc.specs"\n' "$cross" "$work" > "$work/cc.sh"
    chmod 755 "$work/cc.sh"
    export RUSTC_BOOTSTRAP=1 # the standard library is built here: there is none made for this target
    export CC_mipsel_unknown_linux_musl="$work/cc.sh" CFLAGS_mipsel_unknown_linux_musl="-O2"
    export AR_mipsel_unknown_linux_musl="${cross}ar" RANLIB_mipsel_unknown_linux_musl="${cross}ranlib"
    export CARGO_TARGET_MIPSEL_UNKNOWN_LINUX_MUSL_LINKER="$work/cc.sh"
    export CARGO_TARGET_MIPSEL_UNKNOWN_LINUX_MUSL_RUSTFLAGS="-C link-self-contained=no"
    cd "$here"
    cargo build --locked --release --target "targets/$target.json" -Zbuild-std=std,panic_abort -Zjson-target-spec
    if "${cross}readelf" -ld "$engine" | grep -qE 'INTERP|NEEDED'; then
        echo "The engine wants libraries the player does not have" >&2
        exit 1
    fi
    ls -l "$engine"
}

make_plugin() {
    local key out folder version
    key="$(realpath "$1")"
    mkdir -p "$2"
    out="$(realpath "$2")"
    [ -f "$engine" ] || build_engine
    version="$(sed -n 's/^version = "\(.*\)"/\1/p' "$here/Cargo.toml" | head -1)"
    folder="$(mktemp -d)"
    trap "rm -rf '$folder'" EXIT
    cp "$here"/plugin/icon-*.png "$folder/"
    sed "s/@VERSION@/$version/" "$here/plugin/plugin.json" > "$folder/plugin.json"
    mkdir "$folder/files"
    cp "$engine" "$folder/files/sonix_spotify"
    chmod 755 "$folder/files/sonix_spotify"
    cp "$here/plugin/LICENSES.txt" "$folder/files/"
    python3 "$here/../tools/plugin_pack.py" pack "$key" "$out" "$folder"
    python3 "$here/../tools/plugin_pack.py" check "$key" "$out"
}

case "${1:-engine}" in
musl) build_musl "${2:?the folder with the sources of musl}" ;;
engine) build_engine ;;
test) cd "$here" && cargo test --locked ;;
plugin) make_plugin "${2:?the key that signs}" "${3:?the folder for the packages}" ;;
*) sed -n '2,15p' "$0"; exit 2 ;;
esac
