#!/bin/sh
# The part of ffmpeg the film player needs, built for the player into ../../ffmpeg-plugin,
# where the Makefile looks for it. On the computer the system's own ffmpeg does.
#
#   sh plugins/video/ffmpeg.sh ffmpeg-7.1.5.tar.xz [a folder to build in]
#
# https://ffmpeg.org/releases/ffmpeg-7.1.5.tar.xz, LGPL-2.1-or-later: nothing of its GPL
# parts is switched on. ffmpeg-r1.patch goes over it first: H.264 for a processor like the
# player's, for which ffmpeg itself has only plain C.
set -e
here=$(cd "$(dirname "$0")" && pwd)
player=$(cd "$here/../.." && pwd)
tar=$(realpath "$1")
work=${2:-$(mktemp -d)}
tools=$player/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-
flags="-march=mips32r2 -mno-madd4 -mplt"

mkdir -p "$work"
cd "$work"
[ -d ffmpeg-7.1.5 ] || tar xf "$tar"
cd ffmpeg-7.1.5
[ -f libavcodec/mips/h264_words.c ] || patch -p1 <"$here/ffmpeg-r1.patch"
# No DSP, no MSA, and what is written for its floating point uses madd.s, which this one
# rounds otherwise.
./configure --prefix="$player/ffmpeg-plugin" \
	--enable-cross-compile --cross-prefix="$tools" --arch=mipsel --cpu=mips32r2 --target-os=linux \
	--disable-mipsdsp --disable-mipsdspr2 --disable-mipsfpu --disable-msa --disable-mmi \
	--disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect --disable-iconv \
	--disable-avdevice --disable-avfilter --disable-swscale --disable-debug --disable-pic --disable-shared --enable-static \
	--enable-decoder=h264,mpeg4,msmpeg4v2,msmpeg4v3,mpeg1video,mpeg2video,h263,mjpeg,aac,mp3float,mp2float,ac3,pcm_s16le,pcm_s16be,pcm_u8,pcm_mulaw,pcm_alaw,adpcm_ima_wav,adpcm_ms \
	--enable-encoder=mjpeg \
	--enable-demuxer=mov,matroska,avi,mpegts,mpegps \
	--enable-parser=h264,mpeg4video,mpegvideo,h263,mjpeg,aac,aac_latm,mpegaudio,ac3 \
	--enable-protocol=file \
	--extra-cflags="$flags -ffunction-sections -fdata-sections -include $player/src/system/core/glibc_compat.h" \
	--extra-ldflags="$flags"
make -j"$(nproc)" install
