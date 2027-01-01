# The project's own plugins (docs/guides/PLUGINS.md), apart from Spotify's engine, which
# is in Rust and has its own build in spotify-engine/.
#
#   make -C plugins          for this computer, build_plugins/host/<id>/
#   make -C plugins device   for the player, build_plugins/device/<id>/
#
# What comes out is a plugin's folder as tools/plugin_pack.py takes it: plugin.json, the
# icon, files/. For the player it is the player's own compiler and flags, for the same
# reasons (../Makefile): the C library of the device, found there and no newer than 2.22.

ROOT := ..
OUT := $(ROOT)/build_plugins
TOOLS := $(abspath $(ROOT))/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-
FFMPEG := $(abspath $(ROOT))/ffmpeg-plugin

WARN := -Wall -Wextra -Wno-missing-field-initializers -Wno-format-truncation
COMMON := -g -MMD -MP -D_FILE_OFFSET_BITS=64 -I$(ROOT) -ffunction-sections -fdata-sections
GB_FLAGS := -DGEARBOY_DISABLE_DISASSEMBLER -fno-exceptions -fno-rtti -Wno-attributes -Igameboy/core -Igameboy/miniz

host_CC := $(CC)
host_CXX := $(CXX)
host_CFLAGS := -O2 $(COMMON)
host_LDFLAGS := -Wl,--gc-sections -lm -lpthread
device_CC := $(TOOLS)gcc
device_CXX := $(TOOLS)g++
device_CFLAGS := -O3 $(COMMON) -march=mips32r2 -mno-madd4 -mplt -flto -include $(ROOT)/src/system/core/glibc_compat.h
device_LDFLAGS := -flto=4 -flto-partition=one -O3 -march=mips32r2 -mno-madd4 -mplt -static-libstdc++ -static-libgcc -Wl,--gc-sections -lm -lpthread

SDK := sdk/common.c sdk/screen.c sdk/draw.c

# --- Game Boy
gameboy_FILES := gameboy_page gameboy_play names.bin LICENSE.txt
gameboy_page_SRC := gameboy/page.c console/games.c console/zip.c console/settings.c sdk/common.c
gameboy_play_SRC := gameboy/play.c console/console.c console/settings.c console/zip.c $(SDK) gameboy/gbcore.cpp $(shell find gameboy/core gameboy/miniz -name '*.cpp' -o -name '*.c')

# --- NES
EXTRA_nes := -Ines/core
nes_FILES := nes_page nes_play LICENSE.txt
nes_page_SRC := nes/page.c console/games.c console/zip.c console/settings.c sdk/common.c
nes_play_SRC := nes/play.c console/console.c console/settings.c console/picture.c console/zip.c $(SDK) $(wildcard nes/core/*.c)

# --- Mega Drive
MD := megadrive/core
MD_FLAGS := -Imegadrive/shim -I$(MD) -I$(MD)/cpu -DEMU_F68K -D_USE_CZ80
# One function with a label for every instruction there is: as its makers build it. With
# more than this the compiler is at it for tens of minutes.
MD_famec.c := -g0 -O2 -fno-expensive-optimizations -fno-lto
EXTRA_megadrive := $(subst -I,-isystem ,$(MD_FLAGS))
megadrive_FILES := megadrive_page megadrive_play LICENSE.txt
megadrive_page_SRC := megadrive/page.c console/games.c console/zip.c console/settings.c sdk/common.c
megadrive_play_SRC := megadrive/play.c console/console.c console/settings.c console/picture.c console/zip.c $(SDK) \
	$(addprefix $(MD)/pico/,pico.c cart.c memory.c state.c sek.c z80if.c videoport.c draw2.c draw.c mode4.c misc.c eeprom.c patch.c debug.c media.c sms.c) \
	$(addprefix $(MD)/pico/cd/,mcd.c memory.c sek.c cdc.c cdd.c cd_image.c cd_parse.c gfx.c gfx_dma.c misc.c pcm.c megasd.c) \
	$(addprefix $(MD)/pico/32x/,32x.c memory.c draw.c sh2soc.c pwm.c) $(addprefix $(MD)/pico/pico/,pico.c memory.c xpcm.c) \
	$(addprefix $(MD)/pico/carthw/,carthw.c eeprom_spi.c svp/svp.c svp/memory.c svp/ssp16.c) \
	$(addprefix $(MD)/pico/sound/,sound.c resampler.c sn76496.c ym2612.c ym2413.c vgm.c mix.c) \
	$(addprefix $(MD)/cpu/,fame/famec.c cz80/cz80.c drc/cmn.c sh2/sh2.c sh2/mame/sh2pico.c)

# --- SNES
SNES_FLAGS := -Isnes/core -Isnes/core/source -DLOAD_FROM_MEMORY -DLAGFIX -DRIGHTSHIFT_IS_SAR
EXTRA_snes := -isystem snes/core/libretro-common/include
snes_FILES := snes_page snes_play LICENSE.txt
snes_page_SRC := snes/page.c console/games.c console/zip.c console/settings.c sdk/common.c
snes_play_SRC := snes/play.c console/console.c console/settings.c console/picture.c console/zip.c $(SDK) \
	snes/core/libretro.c $(filter-out %/dsp1emu.c %/dsp2emu.c %/dsp4emu.c,$(wildcard snes/core/source/*.c)) # those three are parts of dsp1.c

# --- what was listened to
listening_FILES := listening_page
listening_page_SRC := listening/page.c listening/data.c listening/words.c sdk/common.c

# --- tags and covers
tags_FILES := tags_page
tags_page_SRC := $(addprefix tags/,page.c lines.c found.c work.c names.c wordpages.c words.c file.c length.c bytes.c text.c id3.c xiph.c mp4.c ape.c) $(ROOT)/src/system/core/json.c sdk/common.c

# --- the metronome
metronome_FILES := metronome
metronome_SRC := metronome/main.c metronome/click.c $(SDK)

# --- the check of headphones
phones_FILES := phones
phones_SRC := phones/main.c phones/tone.c $(SDK)

# --- films; ffmpeg's part for the player is built by video/ffmpeg.sh
FF_LIBS := libavformat libavcodec libswresample libavutil
EXTRA_video_host := $(shell pkg-config --cflags $(FF_LIBS) 2>/dev/null)
EXTRA_video_device := -isystem $(FFMPEG)/include
video_FILES := video_page video_play LICENSE.txt
video_page_SRC := video/page.c video/shelf.c video/notes.c video/psp.c sdk/common.c
video_play_SRC := video/play.c video/film.c video/paint.c video/subs.c video/shelf.c video/notes.c video/psp.c $(SDK)
video_play_host_LIBS := $(shell pkg-config --libs $(FF_LIBS) 2>/dev/null)
video_play_device_LIBS := $(FF_LIBS:lib%=$(FFMPEG)/lib/lib%.a) -lm

PLUGINS := gameboy nes megadrive snes listening tags metronome phones video
# Films need a library that is not kept here; without it there are the others.
PLUGINS_host := $(if $(video_play_host_LIBS),$(PLUGINS),$(filter-out video,$(PLUGINS)))
PLUGINS_device := $(if $(wildcard $(FFMPEG)/lib/libavcodec.a),$(PLUGINS),$(filter-out video,$(PLUGINS)))
PROGRAMS := video_page video_play metronome phones gameboy_page gameboy_play nes_page nes_play megadrive_page megadrive_play snes_page snes_play listening_page tags_page

# The consoles without a player, for many games at once: tests/console_probe.c.
CONSOLES := gameboy nes megadrive snes
$(foreach c,$(CONSOLES),$(eval $(c)_probe_SRC := $(filter-out console/console.c sdk/screen.c sdk/draw.c,$($(c)_play_SRC)) $(ROOT)/tests/console_probe.c))

.PHONY: host device clean probes probes-device
all: host

define program # target, name
$(1)_$(2)_OBJ := $$(patsubst %,$$(OUT)/$(1)/obj/%.o,$$($(2)_SRC))
-include $$($(1)_$(2)_OBJ:.o=.d)
$$(OUT)/$(1)/bin/$(2): $$($(1)_$(2)_OBJ)
	@mkdir -p $$(@D)
	$$(if $$(filter %.cpp,$$($(2)_SRC)),$$($(1)_CXX),$$($(1)_CC)) -o $$@ $$($(1)_$(2)_OBJ) $$($(1)_LDFLAGS) $$($(2)_$(1)_LIBS)
endef

define rules # target
$$(OUT)/$(1)/obj/gameboy/core/%.o: gameboy/core/%
	@mkdir -p $$(@D)
	$$(if $$(filter %.cpp,$$<),$$($(1)_CXX) $$(GB_FLAGS),$$($(1)_CC)) $$($(1)_CFLAGS) -w -c $$< -o $$@
$$(OUT)/$(1)/obj/gameboy/miniz/%.o: gameboy/miniz/%
	@mkdir -p $$(@D)
	$$(if $$(filter %.cpp,$$<),$$($(1)_CXX) $$(GB_FLAGS),$$($(1)_CC)) $$($(1)_CFLAGS) -w -c $$< -o $$@
$$(OUT)/$(1)/obj/gameboy/gbcore.cpp.o: gameboy/gbcore.cpp
	@mkdir -p $$(@D)
	$$($(1)_CXX) $$(GB_FLAGS) $$($(1)_CFLAGS) $$(WARN) -c $$< -o $$@
$$(OUT)/$(1)/obj/nes/core/%.o: nes/core/%
	@mkdir -p $$(@D)
	$$($(1)_CC) -std=gnu11 -Ines/core $$($(1)_CFLAGS) -w -c $$< -o $$@
$$(OUT)/$(1)/obj/megadrive/core/%.o: megadrive/core/%
	@mkdir -p $$(@D)
	$$($(1)_CC) -std=gnu11 -fcommon $$(MD_FLAGS) $$($(1)_CFLAGS) -fno-strict-aliasing $$(MD_$$(notdir $$<)) -w -c $$< -o $$@
$$(OUT)/$(1)/obj/snes/core/%.o: snes/core/%
	@mkdir -p $$(@D)
	$$($(1)_CC) -std=gnu11 -fcommon $$(SNES_FLAGS) $$(EXTRA_snes) $$($(1)_CFLAGS) -fno-strict-aliasing -w -c $$< -o $$@
$$(OUT)/$(1)/obj/%.c.o: %.c
	@mkdir -p $$(@D)
	$$($(1)_CC) -std=gnu11 $$($(1)_CFLAGS) $$(WARN) $$(EXTRA_$$(firstword $$(subst /, ,$$<))) $$(EXTRA_$$(firstword $$(subst /, ,$$<))_$(1)) -c $$< -o $$@
$(1): $$(PLUGINS_$(1):%=$$(OUT)/$(1)/%/plugin.json)
	$$(if $$(filter-out $$(PLUGINS_$(1)),$$(PLUGINS)),@echo "left out for want of ffmpeg (video/README.md): $$(filter-out $$(PLUGINS_$(1)),$$(PLUGINS))")
endef

define folder # target, plugin
$$(OUT)/$(1)/$(2)/plugin.json: $(2)/plugin.json $$(wildcard $(2)/icon*.png) $$(foreach f,$$($(2)_FILES),$$(firstword $$(if $$($$(f)_SRC),$$(OUT)/$(1)/bin/$$(f)) $$(wildcard $(2)/$$(f)) $$(OUT)/$$(f)))
	@rm -rf $$(@D) && mkdir -p $$(@D)/files
	@cp $$(filter-out $$<,$$(filter %.png,$$^)) $$(@D)/
	@cp $$(filter-out %.png %.json,$$^) $$(@D)/files/
	$$(if $$(filter device,$(1)),@for f in $$(foreach f,$$($(2)_FILES),$$(if $$($$(f)_SRC),$$(@D)/files/$$(f))); do $$(TOOLS)strip $$$$f && sh ./abi.sh $$(TOOLS)readelf $$$$f || exit 1; done)
	@cp $$< $$@
	@echo "$$(@D): $$$$(du -cb $$(@D)/files/* | tail -1 | cut -f1) bytes"
endef

$(foreach t,host device,$(foreach p,$(PROGRAMS) $(CONSOLES:%=%_probe),$(eval $(call program,$(t),$(p)))))
$(foreach t,host device,$(eval $(call rules,$(t))))
$(foreach t,host device,$(foreach p,$(PLUGINS),$(eval $(call folder,$(t),$(p)))))

probes: $(CONSOLES:%=$(OUT)/host/bin/%_probe)
probes-device: $(CONSOLES:%=$(OUT)/device/bin/%_probe)

$(OUT)/names.bin: gameboy/names.py gameboy/GB-Database.dat gameboy/GBC-Database.dat
	@mkdir -p $(@D)
	python3 $< $@ $(filter %.dat,$^)

clean:
	rm -rf $(OUT)
