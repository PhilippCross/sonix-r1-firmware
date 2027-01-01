#!/bin/sh
# abi.sh READELF FILE: a program for the player may ask its C library for nothing newer
# than 2.22, and for no libraries but that one's own: it would not start.
bad=$("$1" --dyn-syms -W "$2" | grep -oE '@GLIBC_[0-9.]+' | sort -u | awk -F'[_.]' '$2 > 2 || ($2 == 2 && $3 > 22)')
libs=$("$1" -d "$2" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | grep -vE '^(libc|libm|libpthread|libdl|librt|ld)\.so')
if [ -n "$bad$libs" ]; then
	echo "$2 would not start on the player:" $bad $libs >&2
	exit 1
fi
