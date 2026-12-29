# Makefile for sonix_player

# Target executables
HOST_BIN = sonix_player_host
TARGET_BIN = sonix_player
# Built from launcher/, see "sonix_launch" below.
LAUNCH_BIN = sonix_launch

# The unstripped copy of the target binary, kept beside the stripped one.
#
# It is what a backtrace, addr2line or gdb need: the stripped binary that goes
# on the device carries no symbol table and no DWARF, so an address out of a
# crash log means nothing without this file. The two are the same build, so an
# address from one resolves in the other.
TARGET_DEBUG_BIN = sonix_player_debug

LVGL_DIR = $(CURDIR)/lvgl
ROCKBOX_TOOLCHAIN_DIR = $(CURDIR)/rockbox-toolchain

CC = gcc
CXX = g++
CROSS_CC ?= $(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-gcc
CROSS_CXX ?= $(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-g++

# The interface uses the per-flag object API (lv_obj_set_hidden() and the
# rest) and lv_text_ap_strlen(), neither of which exists before 9.6. It also
# includes some of LVGL's private headers (lv_timer_private.h,
# lv_event_private.h, lv_roller_private.h and others) from src/.
LVGL_VER = 9.6.0
# The exact commit of the v9.6.0 tag this player is built and tested against.
# A tag can be moved; a commit cannot, so `make lvgl` checks out this one and
# says so if the clone it finds is anything else.
LVGL_COMMIT = 80ca777e37a2b176770726a02e07a6fb79ef0b39
LVGL_URL = https://github.com/lvgl/lvgl.git

# LVGL is fetched by an explicit `make lvgl`, not as a side effect of reading
# this file: a plain `make clean` or `make -n` used to reach for the network
# whenever lvgl/ was missing.  Without it, only the goals that need no LVGL
# are allowed.
# `lvgl` below is the first rule in the file; it is not the default.
.DEFAULT_GOAL := all
LVGL_FREE_GOALS = lvgl clean libs-clean help
ifeq ($(wildcard $(LVGL_DIR)/lvgl.h),)
ifneq ($(filter-out $(LVGL_FREE_GOALS),$(or $(MAKECMDGOALS),all)),)
$(error lvgl/ is missing: run `make lvgl` first (it clones LVGL $(LVGL_VER) at $(LVGL_COMMIT)))
endif
LVGL_ABSENT = 1
endif

.PHONY: lvgl
lvgl:
	@if [ -f "$(LVGL_DIR)/lvgl.h" ]; then \
		echo "lvgl: already present"; \
	else \
		git clone --depth 1 -b v$(LVGL_VER) $(LVGL_URL) "$(LVGL_DIR)" || exit 1; \
	fi
	@have=$$(git -C "$(LVGL_DIR)" rev-parse HEAD 2>/dev/null); \
	if [ "$$have" != "$(LVGL_COMMIT)" ]; then \
		echo "lvgl: HEAD is $${have:-unknown}, expected $(LVGL_COMMIT) (v$(LVGL_VER))" >&2; exit 1; \
	fi; echo "lvgl: v$(LVGL_VER) at $(LVGL_COMMIT)"
	@python3 tools/lvgl_evdev_frames.py "$(LVGL_DIR)" >/dev/null && echo "lvgl: evdev frame patch applied"
	@python3 tools/lvgl_draw_patch.py "$(LVGL_DIR)" >/dev/null && echo "lvgl: label, refresh and A8 patch applied"

ifndef LVGL_ABSENT
# Apply the bounded evdev fix before make reads source/dependency timestamps.
# The script is idempotent and fails closed on an unsupported driver layout;
# it is checked here as well as in `make lvgl` so that an LVGL tree fetched
# some other way still gets it.
LVGL_EVDEV_FRAMES := $(shell python3 tools/lvgl_evdev_frames.py "$(LVGL_DIR)")
ifneq ($(LVGL_EVDEV_FRAMES),ok)
$(error Cannot prepare LVGL evdev frame delivery)
endif
# Labels waiting for a layout, what a page on the top layer covers, A8 icons:
# see the script. The icons need it, so a tree without it does not build.
LVGL_DRAW_PATCH := $(shell python3 tools/lvgl_draw_patch.py "$(LVGL_DIR)")
ifneq ($(LVGL_DRAW_PATCH),ok)
$(error Cannot prepare LVGL for this player: tools/lvgl_draw_patch.py)
endif
endif

# Read out of the headers, so a checkout with no git history still answers.
# All three places are tried: the macros sit in lvgl.h up to 9.1, in
# lv_version.h from 9.2 and in include/lvgl/lv_version.h from 9.6.
LVGL_VER_FOUND := $(shell sed -n 's/^\#define LVGL_VERSION_\(MAJOR\|MINOR\|PATCH\) *\([0-9]*\).*/\2/p' \
					$(LVGL_DIR)/include/lvgl/lv_version.h $(LVGL_DIR)/lv_version.h $(LVGL_DIR)/lvgl.h \
					2>/dev/null | head -3 | paste -sd. -)
ifneq ($(LVGL_VER_FOUND),)
ifneq ($(LVGL_VER_FOUND),$(LVGL_VER))
$(warning lvgl/ holds $(LVGL_VER_FOUND) and this player needs $(LVGL_VER).)
$(warning Remove the lvgl directory and run make again to fetch the right one.)
$(error wrong LVGL version)
endif
endif

# Compile flags.
#
#   -DLV_CONF_INCLUDE_SIMPLE=1  lets lv_conf.h be included as "lv_conf.h".
#   -MMD -MP                    write a .d per object, pulled back in at the
#                               bottom of this file so a header edit rebuilds.
#   -D_FILE_OFFSET_BITS=64      required on the 32-bit target: without it
#                               readdir()/stat() fail with EOVERFLOW on an inode
#                               or offset wider than 32 bits, which an exFAT
#                               card produces routinely.
CFLAGS = -O3 -g -Wall -MMD -MP -D_FILE_OFFSET_BITS=64 -I. -I$(LVGL_DIR) -DLV_CONF_INCLUDE_SIMPLE=1 -DGB_CORE=1

# Extra warnings for the player's own C (src/), not for LVGL or the vendored
# libraries.  -Wno-missing-field-initializers because the tile and row tables
# leave their trailing fields out on purpose -- it is how C zero-fills them.
# sqlite3_impl.c is the SQLite amalgamation and is left at -Wall (below).
# WERROR=1 turns these into errors, for checking a change before it is kept.
APP_WARN = -Wextra -Wno-missing-field-initializers $(if $(filter 1,$(WERROR)),-Werror)
build_host/system/db/sqlite3_impl.o build_target/system/db/sqlite3_impl.o: APP_WARN =

# The Zvuk service (zvuk.com): this fork's builds carry it, upstream's would
# not -- its API is unofficial, as Yandex's. `make SONIX_ZVUK=0` builds without
# it: every Zvuk source compiles to nothing and the hooks elsewhere fall away.
# The objects do not depend on the flag: after changing it, `make clean` (or
# touch src/system/streaming/zvuk*.c src/gui/streaming/zvuk*.c and the hooks).
SONIX_ZVUK ?= 1
ifeq ($(SONIX_ZVUK),1)
CFLAGS += -DSONIX_ZVUK=1
endif
# On the host the audio libraries are the system ones (libopusfile-dev,
# libwavpack-dev); on the target they are the ones this Makefile builds below.
# opusfile.h includes <opus_multistream.h> unprefixed, so the opus/ directory
# has to be among the -I in both cases.
HOST_CFLAGS = $(CFLAGS) -DHOST_BUILD=1 $(shell sdl2-config --cflags) $(shell pkg-config --cflags freetype2) \
			  $(shell pkg-config --cflags opusfile wavpack)
# -include glibc_compat.h must enter EVERY translation unit of the target
# build: it carries the .symver lines that keep five maths functions on the
# names the device's glibc 2.22 knows, and a .symver applies only to its own
# unit. Target only.
#
# -march=mips32r2: the toolchain is configured without --with-arch, and for the
# o32 ABI GCC then defaults to MIPS I. The X1600's core runs MIPS32r2 (the
# device's kernel modules and bluealsa are built for it), which gives mul, madd,
# conditional moves and no load delay slots.
#
# -mno-madd4: no madd.s/msub.s. Every float multiply and add stays a separate,
# separately rounded instruction, as in a MIPS I build.
#
# -mplt: the player is an executable at a fixed address, so its code need not
# be position-independent. Without this GCC compiles it as if it were a shared
# library: every function that calls another sets up $gp, every call loads its
# target from the GOT and jumps through a register, $gp is reloaded after each
# call, and every global is two loads. With it a call is a plain jal and a
# global is lui+lw; calls into the shared libraries go through a PLT the linker
# builds, and their data (stdout, stderr) is copied into the executable. The
# arithmetic is untouched: only how code and data are reached. Needs a dynamic
# linker with MIPS PLT support, which glibc has had since 2.9 (the device has
# 2.22). Ignored for anything built with -fPIC.
#
# -ffunction-sections -fdata-sections: every function and every object in a
# section of its own, so that --gc-sections (TARGET_LDFLAGS) can leave out the
# ones nothing calls -- the LVGL widgets the interface never creates, the parts
# of SQLite it never asks for. The player locks its code into RAM at startup
# (lock_code_pages in main.c), so code that is never run is memory that is
# never given back. What stays is compiled exactly as before.
TARGET_CFLAGS = $(CFLAGS) -march=mips32r2 -mno-madd4 -mplt -ffunction-sections -fdata-sections \
				-I$(LVGL_DIR)/src -I$(FREETYPE_PREFIX)/include/freetype2 \
				-I$(AUDIO_PREFIX)/include -I$(AUDIO_PREFIX)/include/opus \
				-include src/system/core/glibc_compat.h

# How hard each target object is optimised, on top of TARGET_CFLAGS (the last
# -O on the command line is the one that counts).
#
# -O3 inlines and unrolls, and the code grows with it: worth it where the
# player spends its time with music playing or a game running, and nowhere
# else. Locked into RAM as all the code is (see above), the rest at -O2 is
# about half a megabyte given back, and on a core with a small instruction
# cache, smaller code is seldom slower code.
#
# The hot paths: the audio chain and its effects, the decoders, the Game Boy
# core, LVGL's software renderer and colour mixing, and the cover decoders and
# scalers (system/image), which run on every track change and every screenful
# of album art in the library and decide how soon the cover appears. SQLite is
# at -O2, the level it is normally built at.
#
# TARGET_OPT is per object: the default level everywhere, the hot one on the
# objects matching TARGET_HOT_PATTERNS.
TARGET_DEFAULT_OPT = -O2
TARGET_HOT_OPT = -O3
TARGET_HOT_PATTERNS = build_target/system/audio/% build_target/system/decode/% build_target/gb/% \
					  build_target/system/image/% \
					  build_target/lvgl/src/draw/sw/% build_target/lvgl/src/misc/lv_color%
TARGET_OPT = $(TARGET_DEFAULT_OPT)
$(TARGET_HOT_PATTERNS): TARGET_OPT = $(TARGET_HOT_OPT)

# The C++ in this project is the Game Boy core (src/gb, Gearboy) plus the facade
# that makes it callable from the player, which is C.
#
#   -DGEARBOY_DISABLE_DISASSEMBLER  drops the disassembler and the breakpoints:
#       they are for Gearboy's own debugger, which is not here.
#   -fno-exceptions -fno-rtti       the core uses neither, and without them a
#       few tables and some dead code go away.
#   The -I are needed because Gearboy's sources include each other by short name
#       ("Video.h"), as if they were in their own directory -- which is how they
#       sit upstream, and they are not touched so that the next update does not
#       have to be merged by hand.
#   -Wno-attributes                 Gearboy declares InvalidOPCode() noinline
#       first and inline afterwards. Upstream code, left alone on purpose (see
#       src/gb/README.md).
GB_CFLAGS = -DGEARBOY_DISABLE_DISASSEMBLER -fno-exceptions -fno-rtti -Wno-attributes \
			-Isrc/gb/core -Isrc/gb/miniz
HOST_CXXFLAGS = $(HOST_CFLAGS) $(GB_CFLAGS)
TARGET_CXXFLAGS = $(TARGET_CFLAGS) $(GB_CFLAGS)

# Link flags
#
# -static-libstdc++ -static-libgcc are not optional on the target: the device
# has libstdc++.so.6.0.21, that is GLIBCXX_3.4.21 (the GCC 5 ABI), and the
# toolchain is GCC 9, which emits references up to 3.4.26. Linked dynamically
# the binary does not start at all.
#
# Target only. On the host they ask for a static libstdc++ that most
# distributions do not ship, and the link fails with "cannot find -lstdc++".
GB_LDFLAGS = -static-libstdc++ -static-libgcc
HOST_LDFLAGS = $(shell sdl2-config --libs) -lpthread -lm -ldl -lasound $(shell pkg-config --libs freetype2) \
			   $(shell pkg-config --libs opusfile wavpack)
# Films. libavformat reads the container, libavcodec decodes the picture
# and the sound, libswresample turns that sound into what the output
# wants. The device's firmware carries none of this, so the libraries are
# looked for on the build host, and for the device by path below;
# a build without them leaves the video
# page out of the menu and the rest of the player untouched.
VIDEO_PKGS = libavformat libavcodec libavutil libswresample
ifneq ($(shell pkg-config --exists $(VIDEO_PKGS) 2>/dev/null && echo yes),)
HOST_CFLAGS += $(shell pkg-config --cflags $(VIDEO_PKGS))
HOST_LDFLAGS += $(shell pkg-config --libs $(VIDEO_PKGS))
endif

#
# --gc-sections: the other half of -ffunction-sections (see TARGET_CFLAGS).
TARGET_LDFLAGS = $(FREETYPE_PREFIX)/lib/libfreetype.a $(AUDIO_LIBS) -lpthread -lm -ldl -lasound \
				 $(GB_LDFLAGS) -Wl,--gc-sections

# The same libraries for the device. No pkg-config here knows the cross
# sysroot, so the static archives are found by path: ffmpeg cross-built with
# this toolchain, installed into ffmpeg-target/ (see the notes). A build
# without all four leaves the video page out of the menu, as before.
#
# The group is because the four call into each other in a circle; the repeat
# of -lm -lpthread is because the archives want them and the plain list has
# them ahead of the group.
FFMPEG_PREFIX ?= $(CURDIR)/ffmpeg-target
FFMPEG_LIBS = $(FFMPEG_PREFIX)/lib/libavformat.a $(FFMPEG_PREFIX)/lib/libavcodec.a \
	      $(FFMPEG_PREFIX)/lib/libavutil.a $(FFMPEG_PREFIX)/lib/libswresample.a
ifneq ($(words $(wildcard $(FFMPEG_LIBS))),$(words $(FFMPEG_LIBS)))
$(info video: ffmpeg not in $(FFMPEG_PREFIX), the video page is left out)
else
TARGET_CFLAGS += $(addprefix -I,$(FFMPEG_PREFIX)/include)
# видео из прошивки убрано: ffmpeg не линкуем (см. src/system/video в истории)
TARGET_VIDEO_LIBS =
endif

# Default target-only LTO. Keep the compile-time O2/O3 split above, but
# choose the final link level explicitly (O3; O2 remains a comparison option).
# Repeat the MIPS flags so link-time code generation keeps the same
# ISA and separate floating-point multiply/add rounding. Host, launcher and
# prebuilt dependency archives retain their existing flags. TARGET_FLAGS_STAMP
# sees this through TARGET_CFLAGS, so both enabling and disabling rebuild objects.
# A single LTRANS unit keeps glibc_compat.h's assembler-local .symver directives
# beside every generated math call. Multiple partitions can request GLIBC_2.27.
TARGET_LTO ?= 1
TARGET_LTO_OPT ?= 3
ifneq ($(filter $(TARGET_LTO_OPT),2 3),$(TARGET_LTO_OPT))
$(error TARGET_LTO_OPT must be 2 or 3)
endif
ifeq ($(TARGET_LTO),1)
TARGET_CFLAGS += -flto=4
TARGET_LDFLAGS += -flto=4 -flto-partition=one -O$(TARGET_LTO_OPT) -march=mips32r2 -mno-madd4 -mplt
else ifneq ($(TARGET_LTO),0)
$(error TARGET_LTO must be 0 or 1)
endif

# Profiles are collected in RAM on the device, then copied to the build host.
# Keep identical sources, build paths and per-file optimization levels. A
# training-only TARGET_LTO=0 build can feed the final LTO build; profile mismatch
# and missing-profile errors must remain fatal. Never collect profiles on SD.
TARGET_PGO ?= off
TARGET_PROFILE_DIR ?= /tmp/sonix-pgo
# Explicit source paths relative to src/ for edits made without retraining.
# Only these C objects omit profile use; all others keep strict profile checks.
TARGET_PGO_UNPROFILED ?=
ifeq ($(TARGET_PGO),generate)
TARGET_CFLAGS += -fprofile-generate=$(TARGET_PROFILE_DIR) -fprofile-update=prefer-atomic -DSONIX_PROFILE_GENERATE=1
TARGET_LDFLAGS += -fprofile-generate=$(TARGET_PROFILE_DIR)
else ifeq ($(TARGET_PGO),use)
TARGET_CFLAGS += -fprofile-use=$(TARGET_PROFILE_DIR) -fprofile-correction -Werror=coverage-mismatch -Werror=missing-profile
TARGET_LDFLAGS += -fprofile-use=$(TARGET_PROFILE_DIR) -fprofile-correction -Werror=coverage-mismatch -Werror=missing-profile
else ifneq ($(TARGET_PGO),off)
$(error TARGET_PGO must be off, generate or use)
endif

# FreeType for the target, built static: the rootfs has no libfreetype.so. The
# host uses the system one. The device's fonts are plain OTF/TTF, so zlib,
# bzip2, png, harfbuzz and brotli are all off.
# Keep the approved Segoe UI rasterization; 2.15 changes it at 16-18 px.
FREETYPE_VER = 2.14.3
FREETYPE_SHA256 = 36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f
FREETYPE_TARBALL = freetype-$(FREETYPE_VER).tar.xz
FREETYPE_URL = https://download.savannah.gnu.org/releases/freetype/$(FREETYPE_TARBALL)
FREETYPE_URL_MIRROR = https://downloads.sourceforge.net/project/freetype/freetype2/$(FREETYPE_VER)/$(FREETYPE_TARBALL)
FREETYPE_SRC = $(CURDIR)/freetype-$(FREETYPE_VER)
FREETYPE_PREFIX = $(CURDIR)/freetype-target/$(FREETYPE_VER)

# The audio libraries carried inside the binary, static like FreeType. The
# firmware's /usr/lib holds a libopus.so, but it is the raw codec with no Ogg
# demuxer, so linking against it is not an option.
#
#   libogg + libopus + opusfile -> .opus (src/system/decode/opusdec.c)
#   libwavpack                  -> .wv   (src/system/decode/wavpackdec.c)
#
# The configure options below were settled against these versions.
# ALAC is not here: its decoder is a single file under src/system/decode/alac/.
# Keep archives separate across version sets. The include paths also change
# TARGET_FLAGS_STAMP, so switching back to a cached set recompiles consumers.
AUDIO_PREFIX = $(CURDIR)/audio-target/ogg-$(OGG_VER)-opus-$(OPUS_VER)-opusfile-$(OPUSFILE_VER)-wv-$(WAVPACK_VER)

OGG_VER = 1.3.6
OGG_SHA256 = 83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638
OGG_TARBALL = libogg-$(OGG_VER).tar.gz
OGG_URL = https://downloads.xiph.org/releases/ogg/$(OGG_TARBALL)
OGG_URL_MIRROR = https://ftp.osuosl.org/pub/xiph/releases/ogg/$(OGG_TARBALL)
OGG_SRC = $(CURDIR)/libogg-$(OGG_VER)
OGG_LIB = $(AUDIO_PREFIX)/lib/libogg.a

OPUS_VER = 1.6.1
OPUS_SHA256 = 6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1
OPUS_TARBALL = opus-$(OPUS_VER).tar.gz
OPUS_URL = https://downloads.xiph.org/releases/opus/$(OPUS_TARBALL)
OPUS_URL_MIRROR = https://ftp.osuosl.org/pub/xiph/releases/opus/$(OPUS_TARBALL)
OPUS_SRC = $(CURDIR)/opus-$(OPUS_VER)
OPUS_LIB = $(AUDIO_PREFIX)/lib/libopus.a

OPUSFILE_VER = 0.12
OPUSFILE_SHA256 = 118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b
OPUSFILE_TARBALL = opusfile-$(OPUSFILE_VER).tar.gz
OPUSFILE_URL = https://downloads.xiph.org/releases/opus/$(OPUSFILE_TARBALL)
OPUSFILE_URL_MIRROR = https://ftp.osuosl.org/pub/xiph/releases/opus/$(OPUSFILE_TARBALL)
OPUSFILE_SRC = $(CURDIR)/opusfile-$(OPUSFILE_VER)
OPUSFILE_LIB = $(AUDIO_PREFIX)/lib/libopusfile.a

WAVPACK_VER = 5.9.0
WAVPACK_SHA256 = b0038f515d322042aaa6bd352d437729c6f5f904363cc85bbc9b0d8bd4a81927
WAVPACK_TARBALL = wavpack-$(WAVPACK_VER).tar.bz2
WAVPACK_URL = https://www.wavpack.com/$(WAVPACK_TARBALL)
WAVPACK_URL_MIRROR = https://github.com/dbry/WavPack/releases/download/$(WAVPACK_VER)/$(WAVPACK_TARBALL)
WAVPACK_SRC = $(CURDIR)/wavpack-$(WAVPACK_VER)
WAVPACK_LIB = $(AUDIO_PREFIX)/lib/libwavpack.a

# The order matters: with static libraries the linker resolves left to right,
# and opusfile calls opus which calls ogg.
AUDIO_LIBS = $(OPUSFILE_LIB) $(OPUS_LIB) $(OGG_LIB) $(WAVPACK_LIB)

# Source files. src/gb holds a .c as well (the miniz shell) alongside the C++
# core, so both searches reach into it.
APP_SRCS := $(shell find src -name '*.c')
LVGL_SRCS = $(shell find $(LVGL_DIR)/src -type f -name '*.c' 2>/dev/null)

# The C++ here is the Game Boy core under src/gb/core plus its facade. Separate
# list because it takes different flags, and the link goes through the C++
# compiler so that libstdc++ comes along.
APP_CXX_SRCS := $(shell find src/gb -name '*.cpp')
HOST_LD = $(CXX)
TARGET_LD = $(CROSS_CXX)

# Object files
HOST_OBJS = $(APP_SRCS:src/%.c=build_host/%.o) $(APP_CXX_SRCS:src/%.cpp=build_host/%.opp) \
			$(LVGL_SRCS:$(LVGL_DIR)/%.c=build_host/lvgl/%.o)
TARGET_OBJS = $(APP_SRCS:src/%.c=build_target/%.o) $(APP_CXX_SRCS:src/%.cpp=build_target/%.opp) \
			  $(LVGL_SRCS:$(LVGL_DIR)/%.c=build_target/lvgl/%.o)

# Opt-in native UI regression runner; never linked into the device binary.
ifeq ($(UI_TEST),1)
HOST_BIN = sonix_player_host_ui_test
HOST_OBJS := $(filter-out build_host/main.o,$(HOST_OBJS)) build_host/tests/main.o build_host/tests/graphite_ui_test.o
build_host/tests/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(HOST_CFLAGS) -DSONIX_UI_TEST -c $< -o $@
build_host/tests/graphite_ui_test.o: tests/graphite_ui_test.c
	@mkdir -p $(dir $@)
	$(CC) $(HOST_CFLAGS) -c $< -o $@
endif

.PHONY: all host target clean compile_commands.json

all: host compile_commands.json

host: $(HOST_BIN) compile_commands.json

$(HOST_BIN): $(HOST_OBJS)
	$(HOST_LD) -o $@ $(HOST_OBJS) $(HOST_LDFLAGS)
	@echo "Host build complete: Run './$(HOST_BIN)' to start the simulator."

# The key that opens streaming-keys.bin (src/system/streaming/streamkeys.h),
# kept outside git and compiled into streamkeys.c. The header is rewritten only
# when the key changes. Without the key file the build still works and the
# player reads only a plain streaming-keys.ini.
STREAMKEYS_KEY ?= streaming-keys.key
STREAMKEYS_KEY_H = build_gen/streamkeys_key.h
$(STREAMKEYS_KEY_H): FORCE
	@mkdir -p $(dir $@)
	@{ echo '// Generated by the Makefile from $(STREAMKEYS_KEY). Not in git.'; \
	  if [ -f "$(STREAMKEYS_KEY)" ]; then \
		hex=$$(tr -dc '0-9a-fA-F' < "$(STREAMKEYS_KEY)"); \
		[ $${#hex} -eq 64 ] || { echo "$(STREAMKEYS_KEY) is not 32 bytes of hex" >&2; exit 1; }; \
		echo '#define STREAMKEYS_KEY_LEN 32'; \
		echo "static const unsigned char streamkeys_key[STREAMKEYS_KEY_LEN] = {$$(echo $$hex | sed 's/../0x&,/g')};"; \
	  else \
		echo '#define STREAMKEYS_KEY_LEN 0'; \
	  fi; } > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; \
		if [ -f "$(STREAMKEYS_KEY)" ]; then echo "streamkeys: key from $(STREAMKEYS_KEY)"; \
		else echo "streamkeys: no $(STREAMKEYS_KEY), this build reads only a plain streaming-keys.ini"; fi; fi
build_host/system/streaming/streamkeys.o build_target/system/streaming/streamkeys.o: $(STREAMKEYS_KEY_H)

# Which source a binary was built from: `git describe --always --dirty`,
# compiled into sysinfo.c (sysinfo_git_version()) and read back out of the
# binary by the packer, which writes it into system-info.json.  Rewritten only
# when it changes, so a commit relinks the player and nothing else rebuilds.
SONIX_GIT := $(shell git -C "$(CURDIR)" describe --always --dirty --tags 2>/dev/null | tr -cd 'A-Za-z0-9._+-')
SONIX_VERSION_H = build_gen/sonix_version.h
$(SONIX_VERSION_H): FORCE
	@mkdir -p $(dir $@)
	@echo '#define SONIX_GIT "$(or $(SONIX_GIT),unknown)"' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; echo "version: $(or $(SONIX_GIT),unknown)"; fi
build_host/system/device/sysinfo.o build_target/system/device/sysinfo.o: $(SONIX_VERSION_H)

build_host/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(HOST_CFLAGS) $(APP_WARN) -c $< -o $@

build_host/%.opp: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(HOST_CXXFLAGS) -c $< -o $@

build_host/lvgl/%.o: $(LVGL_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(HOST_CFLAGS) -c $< -o $@

target: $(TARGET_BIN) $(LAUNCH_BIN) sonix_recovery_r1 compile_commands.json

sonix_recovery_r1: tools/r1_recovery_patch.c src/system/core/sha256.c src/system/device/recovery_r1.h $(CROSS_CC)
	$(CROSS_CC) -std=gnu11 -O2 -static -D_FILE_OFFSET_BITS=64 -I. tools/r1_recovery_patch.c src/system/core/sha256.c -o $@

$(TARGET_BIN): $(TARGET_OBJS) Makefile
	$(TARGET_LD) -o $@ $(TARGET_OBJS) $(TARGET_LDFLAGS)
	@$(MAKE) --no-print-directory check-abi
	@$(MAKE) --no-print-directory strip-target
	@echo "Target build complete: File ready at '$(TARGET_BIN)'"

# ---------------------------------------------------------------------------
# sonix_launch
#
# The process sonix_player.sh hands itself over to: it starts the player and
# reboots the device when the player exits (launcher/sonix_launch.c). No libc
# and no loader, so it is built on its own: static, freestanding, non-PIC, and
# with the loop idioms GCC would turn into memset or strlen calls left as loops.
# The packer takes it from next to itself, like sonix_player.
# ---------------------------------------------------------------------------

LAUNCH_CFLAGS = -Os -Wall -Wextra -march=mips32r2 -mno-abicalls -fno-pic -G0 -static -nostdlib \
				-ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-stack-protector \
				-fno-asynchronous-unwind-tables -Wl,-e,__start

$(LAUNCH_BIN): launcher/sonix_launch.c $(CROSS_CC)
	$(CROSS_CC) $(LAUNCH_CFLAGS) -o $@ $<
	@if [ -x "$(CROSS_STRIP)" ]; then $(CROSS_STRIP) $@; fi
	@echo "sonix_launch: $$(wc -c < $@) bytes"

# ---------------------------------------------------------------------------
# Splitting the link output in two
#
# Runs after check-abi, which deletes both files when it fails: there is then
# nothing to copy, and no debug binary left claiming to match a build that was
# refused.
#
# The cross strip and not the host one. /usr/bin/strip is built for x86-64 and
# answers "file format not recognized" on a MIPS binary -- and it says so on
# stderr while exiting non-zero, which would take the whole build down.
# ---------------------------------------------------------------------------

CROSS_STRIP ?= $(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-strip

.PHONY: strip-target
strip-target:
	@if [ ! -f "$(TARGET_BIN)" ]; then \
		exit 0; \
	fi; \
	if [ ! -x "$(CROSS_STRIP)" ]; then \
		echo "strip-target: $(CROSS_STRIP) is not there, '$(TARGET_BIN)' left unstripped"; \
		exit 0; \
	fi; \
	cp -f $(TARGET_BIN) $(TARGET_DEBUG_BIN); \
	$(CROSS_STRIP) $(TARGET_BIN); \
	echo "strip-target: symbols in '$(TARGET_DEBUG_BIN)' ($$(du -h $(TARGET_DEBUG_BIN) | cut -f1)), stripped '$(TARGET_BIN)' ($$(du -h $(TARGET_BIN) | cut -f1))"

# ---------------------------------------------------------------------------
# The check the linker does not do
#
# The toolchain compiles against glibc 2.27, the device has 2.22. A binary
# asking for a newer versioned symbol links without a word and then refuses to
# start, and on this device that means a boot loop: sonix_launch runs
# `sleep 1; reboot` as soon as the player exits.
#
# glibc_compat.h holds the known functions down; this catches the next ones.
# ---------------------------------------------------------------------------

CROSS_READELF ?= $(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-readelf

# The device's glibc, as major.minor.
DEVICE_GLIBC_MAJOR = 2
DEVICE_GLIBC_MINOR = 22

.PHONY: check-abi
check-abi:
	@if [ ! -x "$(CROSS_READELF)" ]; then \
		echo "check-abi: $(CROSS_READELF) is not there, check skipped"; \
		exit 0; \
	fi; \
	bad=$$($(CROSS_READELF) --dyn-syms -W $(TARGET_BIN) 2>/dev/null \
		| awk '{ for (i = 1; i <= NF; i++) if (match($$i, /@GLIBC_[0-9.]+$$/)) { \
			ver = substr($$i, RSTART + 7); n = split(ver, v, "."); \
			if (v[1] > $(DEVICE_GLIBC_MAJOR) || (v[1] == $(DEVICE_GLIBC_MAJOR) && v[2] > $(DEVICE_GLIBC_MINOR))) print "  " $$i; \
		} }' | sort -u); \
	if [ -n "$$bad" ]; then \
		echo ""; \
		echo "*** ERROR: the binary asks for symbols the device does not have."; \
		echo "*** The device has glibc $(DEVICE_GLIBC_MAJOR).$(DEVICE_GLIBC_MINOR); these want more:"; \
		echo "$$bad"; \
		echo ""; \
		echo "*** As it stands the binary DOES NOT START, and the device boot loops."; \
		echo "*** Add a .symver in src/system/core/glibc_compat.h, which explains how."; \
		echo ""; \
		rm -f $(TARGET_BIN) $(TARGET_DEBUG_BIN); \
		exit 1; \
	fi; \
	echo "check-abi: no symbol beyond glibc $(DEVICE_GLIBC_MAJOR).$(DEVICE_GLIBC_MINOR)."

# The flags every target object was compiled with, the optimisation levels
# included. Rewritten only when they differ, so a change of flags rebuilds
# everything and nothing else does.
TARGET_FLAGS_STAMP = build_target/.flags
TARGET_FLAGS_LINE = $(TARGET_CFLAGS) | $(TARGET_CXXFLAGS) | $(TARGET_DEFAULT_OPT) $(TARGET_HOT_OPT) $(TARGET_HOT_PATTERNS) | $(TARGET_LDFLAGS) | unprofiled=$(TARGET_PGO_UNPROFILED)
$(TARGET_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(TARGET_FLAGS_LINE)' | cmp -s - $@ || \
		echo '$(TARGET_FLAGS_LINE)' > $@
FORCE:

build_target/%.o: src/%.c $(TARGET_FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(if $(and $(filter use,$(TARGET_PGO)),$(filter $(patsubst src/%,%,$<),$(TARGET_PGO_UNPROFILED))),$(filter-out -fprofile-use=% -fprofile-correction -Werror=coverage-mismatch -Werror=missing-profile,$(TARGET_CFLAGS)),$(TARGET_CFLAGS)) $(TARGET_OPT) $(APP_WARN) -c $< -o $@

build_target/%.opp: src/%.cpp $(TARGET_FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CROSS_CXX) $(TARGET_CXXFLAGS) $(TARGET_OPT) -c $< -o $@

build_target/lvgl/%.o: $(LVGL_DIR)/%.c $(TARGET_FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CROSS_CC) $(TARGET_CFLAGS) $(TARGET_OPT) -c $< -o $@

# For the Zed/clangd LSP: autofill and hover popups.
compile_commands.json:
	@python3 generate_compile_commands.py

clean:
	rm -rf build_host build_target build_gen build_test $(HOST_BIN) $(TARGET_BIN) $(TARGET_DEBUG_BIN) $(LAUNCH_BIN) compile_commands.json compile_flags.txt

# ---------------------------------------------------------------------------
# Tests
#
#   make test       every unit test under tests/ (C and Python), built with
#                   -fsanitize=address,undefined, in parallel; see
#                   tests/run_unit_tests.py.  Fails on a failure that is not
#                   in tests/known_failures.txt.  Needs a host build first
#                   (several tests link against build_host/ objects).
#                   make test K=queue  -- only tests whose name contains it.
#   make test-ui    the native UI scenarios (tests/graphite_ui_test.c) with
#                   SDL's dummy driver: the default scenario, tile edit, home, settings,
#                   the ways out of the search, cover swipes, motion (mini pull, edge Back, cover drag),
#                   the power menu, the update over the network and the upstream
#                   pages with the update from the card.  Needs root, for the private mount namespaces
#                   tests/run_graphite_ui.sh sets up.
# ---------------------------------------------------------------------------
.PHONY: test test-ui
test: host
	python3 tests/run_unit_tests.py $(if $(K),-k $(K))

UI_TEST_OUT ?= /tmp/sonix-ui-test
test-ui:
	$(MAKE) --no-print-directory host UI_TEST=1
	rm -rf $(UI_TEST_OUT)
	SONIX_UI_TEST_TILE_EDIT=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/tile-edit
	SONIX_UI_TEST_TILE_EDIT=look bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/tile-edit-look
	SONIX_UI_TEST_FADE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/fade
	SONIX_UI_TEST_HOME=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/home
	SONIX_UI_TEST_SETTINGS=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/settings
	SONIX_UI_TEST_LANGUAGE_CHANGE=Deutsch bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/language
	SONIX_UI_TEST_DELETE_TRACK=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/delete-track
	SONIX_UI_TEST_SAVE_LIST=yandex bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/save-list-yandex
	SONIX_UI_TEST_SAVE_LIST=zvuk bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/save-list-zvuk
	SONIX_UI_TEST_RADIO=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/radio
	SONIX_UI_TEST_BOOK_PLACES=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/book-places
	SONIX_UI_TEST_SEARCH_EXIT=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/search-exit
	SONIX_UI_TEST_SEARCH_TITLES=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/search-titles
	SONIX_UI_TEST_UPDATE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/update
	SONIX_UI_TEST_LOOKS=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/looks
	SONIX_UI_TEST_LOOKS=text bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/looks-text
	SONIX_UI_TEST_LOOKS=player bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/looks-player
	SONIX_UI_TEST_SHADE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/shade
	SONIX_UI_TEST_COVER_SWIPE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/cover-swipe
	SONIX_UI_TEST_THROWS=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/throws
	SONIX_UI_TEST_MOTION=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/motion
	SONIX_UI_TEST_POWER_MENU=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/power-menu
	SONIX_UI_TEST_UPSTREAM=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/upstream
	SONIX_UI_TEST_YANDEX_COVERS=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/stream-covers
	SONIX_UI_TEST_ZVUK_WAVE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/zvuk-wave
	SONIX_UI_TEST_PLAYER_LOOK=1 SONIX_UI_TEST_YANDEX_COVERS=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/stream-covers-extended
	set -e; for service in yandex zvuk tidal qobuz subsonic podcasts radio; do \
		SONIX_UI_TEST_SERVICE=$$service SONIX_UI_TEST_SERVICES=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/service-$$service; \
	done
	SONIX_UI_TEST_PLAYER_LOOK=1 SONIX_UI_TEST_COVER_SWIPE=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/cover-swipe-extended
	SONIX_UI_TEST_PLAYER_LOOK=1 bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/default-extended
	bash tests/run_graphite_ui.sh $(UI_TEST_OUT)/default

# The bundled libraries and their extracted sources. The downloaded tarballs stay.
.PHONY: libs-clean
libs-clean:
	rm -rf $(FREETYPE_PREFIX) $(AUDIO_PREFIX) $(FFMPEG_PREFIX) $(FREETYPE_SRC) $(OGG_SRC) $(OPUS_SRC) $(OPUSFILE_SRC) $(WAVPACK_SRC)

# Make sure the cross compiler is built before trying to make any of the target
# objects with it.
$(TARGET_OBJS): $(CROSS_CC) $(FREETYPE_PREFIX)/lib/libfreetype.a $(AUDIO_LIBS) $(TARGET_VIDEO_LIBS)
$(TARGET_BIN): $(FREETYPE_PREFIX)/lib/libfreetype.a $(AUDIO_LIBS) $(TARGET_VIDEO_LIBS)
$(FREETYPE_PREFIX)/lib/libfreetype.a $(AUDIO_LIBS): Makefile

$(CROSS_CC):
	@echo "Building Rockbox toolchain..."
	./rockboxdev/rockboxdev.sh

# The flags FreeType and the audio libraries are built with. -march and -mplt as
# in TARGET_CFLAGS: they are static, so they end up in the same executable. They
# are built once: `make libs-clean` removes them, with their extracted sources,
# so the next `make target` builds them again.
LIB_CFLAGS = -O2 -march=mips32r2 -mplt
OPUS_CONFIGURE = --enable-fixed-point --disable-doc --disable-extra-programs --disable-deep-plc --disable-dred --disable-osce
WAVPACK_CONFIGURE = --disable-apps --disable-man --disable-asm --disable-threads --enable-dsd --enable-legacy --without-libiconv-prefix
# The MIPS headers in Opus define helpers unused by the 24-bit path. Keep
# warnings enabled for the player; scope this upstream-only warning here.
OPUS_CFLAGS = $(LIB_CFLAGS) -Wno-unused-function
FREETYPE_FLAGS_STAMP = $(FREETYPE_PREFIX)/.flags
AUDIO_FLAGS_STAMP = $(AUDIO_PREFIX)/.flags
$(FREETYPE_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(CROSS_CC) | $(LIB_CFLAGS)' | cmp -s - $@ || echo '$(CROSS_CC) | $(LIB_CFLAGS)' > $@
$(AUDIO_FLAGS_STAMP): FORCE
	@mkdir -p $(dir $@)
	@echo '$(CROSS_CC) | $(LIB_CFLAGS) | $(OPUS_CFLAGS) | $(OPUS_CONFIGURE) | $(WAVPACK_CONFIGURE)' | cmp -s - $@ || \
		echo '$(CROSS_CC) | $(LIB_CFLAGS) | $(OPUS_CFLAGS) | $(OPUS_CONFIGURE) | $(WAVPACK_CONFIGURE)' > $@

# Cross-build FreeType, once. configure needs the toolchain on PATH for
# ranlib/ar to be found under their host-triplet names.
$(FREETYPE_PREFIX)/lib/libfreetype.a: $(CROSS_CC) $(FREETYPE_FLAGS_STAMP)
	@echo "Building static FreeType $(FREETYPE_VER) for the target..."
	@if [ ! -f $(FREETYPE_TARBALL) ]; then \
		wget -O $(FREETYPE_TARBALL) $(FREETYPE_URL) || \
		wget -O $(FREETYPE_TARBALL) $(FREETYPE_URL_MIRROR); \
	fi
	@echo '$(FREETYPE_SHA256)  $(FREETYPE_TARBALL)' | sha256sum -c -
	rm -rf $(FREETYPE_SRC) && tar xf $(FREETYPE_TARBALL)
	cd $(FREETYPE_SRC) && PATH="$(ROCKBOX_TOOLCHAIN_DIR)/bin:$$PATH" ./configure \
		--host=mipsel-rockbox-linux-gnu \
		--prefix=$(FREETYPE_PREFIX) \
		--disable-shared --enable-static \
		--with-zlib=no --with-bzip2=no --with-png=no \
		--with-harfbuzz=no --with-brotli=no \
		CC=$(CROSS_CC) CFLAGS="$(LIB_CFLAGS)" \
		AR=$(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-ar \
		RANLIB=$(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-ranlib
	PATH="$(ROCKBOX_TOOLCHAIN_DIR)/bin:$$PATH" $(MAKE) -C $(FREETYPE_SRC)
	PATH="$(ROCKBOX_TOOLCHAIN_DIR)/bin:$$PATH" $(MAKE) -C $(FREETYPE_SRC) install

# ---------------------------------------------------------------------------
# Downloaded, configured with the toolchain on PATH (configure looks for ar and
# ranlib under the triplet name) and installed into AUDIO_PREFIX. The .a is the
# make target, so each is built once.
# ---------------------------------------------------------------------------

CROSS_PATH = PATH="$(ROCKBOX_TOOLCHAIN_DIR)/bin:$$PATH"
CROSS_TOOLS = CC=$(CROSS_CC) CFLAGS="$(LIB_CFLAGS)" \
			  AR=$(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-ar \
			  RANLIB=$(ROCKBOX_TOOLCHAIN_DIR)/bin/mipsel-rockbox-linux-gnu-ranlib
CROSS_COMMON = --host=mipsel-rockbox-linux-gnu --prefix=$(AUDIO_PREFIX) --disable-shared --enable-static

$(OGG_LIB): $(CROSS_CC) $(AUDIO_FLAGS_STAMP)
	@echo "Building static libogg $(OGG_VER) for the target..."
	@if [ ! -f $(OGG_TARBALL) ]; then \
		wget -O $(OGG_TARBALL) $(OGG_URL) || wget -O $(OGG_TARBALL) $(OGG_URL_MIRROR); \
	fi
	@echo '$(OGG_SHA256)  $(OGG_TARBALL)' | sha256sum -c -
	rm -rf $(OGG_SRC) && tar xf $(OGG_TARBALL)
	cd $(OGG_SRC) && $(CROSS_PATH) ./configure $(CROSS_COMMON) $(CROSS_TOOLS)
	$(CROSS_PATH) $(MAKE) -C $(OGG_SRC)
	$(CROSS_PATH) $(MAKE) -C $(OGG_SRC) install

# --enable-fixed-point: integer decoder, bit-exact across platforms. The float
# API stays compiled in -- removing it would take --disable-float-api.
$(OPUS_LIB): $(CROSS_CC) $(AUDIO_FLAGS_STAMP)
	@echo "Building static libopus $(OPUS_VER) for the target..."
	@if [ ! -f $(OPUS_TARBALL) ]; then \
		wget -O $(OPUS_TARBALL) $(OPUS_URL) || wget -O $(OPUS_TARBALL) $(OPUS_URL_MIRROR); \
	fi
	@echo '$(OPUS_SHA256)  $(OPUS_TARBALL)' | sha256sum -c -
	rm -rf $(OPUS_SRC) && tar xf $(OPUS_TARBALL)
	cd $(OPUS_SRC) && $(CROSS_PATH) ./configure $(CROSS_COMMON) \
		$(OPUS_CONFIGURE) $(CROSS_TOOLS) CFLAGS="$(OPUS_CFLAGS)"
	$(CROSS_PATH) $(MAKE) -C $(OPUS_SRC)
	$(CROSS_PATH) $(MAKE) -C $(OPUS_SRC) install

# DEPS_CFLAGS/DEPS_LIBS by hand: opusfile's configure finds ogg and opus with
# PKG_CHECK_MODULES, and no pkg-config here knows the cross sysroot. Passing
# them skips the search. --disable-http drops the stream support that would
# pull in OpenSSL.
$(OPUSFILE_LIB): $(CROSS_CC) $(OGG_LIB) $(OPUS_LIB) $(AUDIO_FLAGS_STAMP)
	@echo "Building static opusfile $(OPUSFILE_VER) for the target..."
	@if [ ! -f $(OPUSFILE_TARBALL) ]; then \
		wget -O $(OPUSFILE_TARBALL) $(OPUSFILE_URL) || wget -O $(OPUSFILE_TARBALL) $(OPUSFILE_URL_MIRROR); \
	fi
	@echo '$(OPUSFILE_SHA256)  $(OPUSFILE_TARBALL)' | sha256sum -c -
	rm -rf $(OPUSFILE_SRC) && tar xf $(OPUSFILE_TARBALL)
	cd $(OPUSFILE_SRC) && $(CROSS_PATH) ./configure $(CROSS_COMMON) \
		--disable-http --disable-examples --disable-doc \
		DEPS_CFLAGS="-I$(AUDIO_PREFIX)/include -I$(AUDIO_PREFIX)/include/opus" \
		DEPS_LIBS="-L$(AUDIO_PREFIX)/lib -lopus -logg" \
		$(CROSS_TOOLS)
	$(CROSS_PATH) $(MAKE) -C $(OPUSFILE_SRC)
	$(CROSS_PATH) $(MAKE) -C $(OPUSFILE_SRC) install

# --enable-legacy: also reads the .wv written by WavPack 4.0 and earlier, which
# costs a few kilobytes. --enable-dsd keeps DSD inside WavPack, which the
# wrapper opens with OPEN_DSD_AS_PCM. --disable-asm because the assembly wavpack
# ships is for x86 and ARM.
$(WAVPACK_LIB): $(CROSS_CC) $(AUDIO_FLAGS_STAMP)
	@echo "Building static libwavpack $(WAVPACK_VER) for the target..."
	@if [ ! -f $(WAVPACK_TARBALL) ]; then \
		wget -O $(WAVPACK_TARBALL) $(WAVPACK_URL) || wget -O $(WAVPACK_TARBALL) $(WAVPACK_URL_MIRROR); \
	fi
	@echo '$(WAVPACK_SHA256)  $(WAVPACK_TARBALL)' | sha256sum -c -
	rm -rf $(WAVPACK_SRC) && tar xf $(WAVPACK_TARBALL)
	cd $(WAVPACK_SRC) && $(CROSS_PATH) ./configure $(CROSS_COMMON) \
		$(WAVPACK_CONFIGURE) $(CROSS_TOOLS)
	$(CROSS_PATH) $(MAKE) -C $(WAVPACK_SRC)
	$(CROSS_PATH) $(MAKE) -C $(WAVPACK_SRC) install

# Header dependencies recorded by -MMD (see CFLAGS). The dashes keep make quiet
# on the first build, when no .d files exist yet. The C++ objects end in .opp
# so the two compile rules cannot overlap, which is why both suffixes are
# substituted -- otherwise make reads an object file as a makefile.
-include $(patsubst %.opp,%.d,$(patsubst %.o,%.d,$(HOST_OBJS)))
-include $(patsubst %.opp,%.d,$(patsubst %.o,%.d,$(TARGET_OBJS)))
