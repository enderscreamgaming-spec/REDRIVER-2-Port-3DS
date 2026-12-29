#---------------------------------------------------------------------------------
# REDRIVER2 3DS homebrew scaffold
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set. Please install devkitPro/devkitARM)
endif

ifeq ($(strip $(DEVKITARM)),)
$(error DEVKITARM is not set. Please install devkitARM)
endif

include $(DEVKITARM)/3ds_rules

TARGET      := redriver2_3ds
.DEFAULT_GOAL := all
BUILD       := build
ROOT        := ../..
GAME_REGION ?= NTSC_VERSION
SMOKE_TEST  ?= 0
QUICK_DRIVE ?= 0
DIAGNOSTICS ?= 0
GPU_CAPTURE ?= 0
SKIP_INTRO  ?= 1
SCALE_X10   ?= 20
N3DS_SCALE_X10 ?= 10
DRAW_DISTANCE ?= 96
MIN_DRAW_DISTANCE ?= 24
START_DRAW_DISTANCE ?= 36
ADAPTIVE_DISTANCE ?= 1
BENCHMARK ?= 0
SPOOL_BOUNDARY ?= 13
# Request the next area's textures/models earlier than the original boundary.
# This is independent from the visible draw distance.
TEXTURE_PRELOAD_MIN ?= 9
TEXTURE_PRELOAD_MAX ?= 23
TEXTURE_DETAIL ?= 0
FOG ?= 1
FOG_TOP_ALPHA ?= 156
FOG_R ?= 100
FOG_G ?= 100
FOG_B ?= 100
CAR_LOD_DISTANCE ?= 1800
# Use the Citro3D path by default; the software path remains available with
# RENDERER_BACKEND=0 for diagnostics on hardware without a working GPU setup.
RENDERER_BACKEND ?= 1
FRAMEBUFFER_READBACK ?= 0
VRAM_CACHE_SIZE ?= 128

APP_TITLE       := REDRIVER2 3DS
APP_DESCRIPTION := Driver 2 3DS - static banner v44
APP_AUTHOR      := Enderscream
APP_ICON        := assets/icon.png
APP_BANNER      := assets/banner-static.png
APP_BANNER_CGFX := assets/redriver2_logo.cgfx
APP_BANNER_AUDIO := assets/banner.wav
CIA_RSF         := packaging/$(TARGET).rsf
CIA_MICRO       ?= 15
BANNERTOOL      := bannertool
MAKEROM         := makerom
SMDHTOOL        := smdhtool
_3DSXTOOL       := 3dsxtool

ARCH        := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

rwildcard = $(foreach d,$(wildcard $1*),$(call rwildcard,$d/,$2) $(filter $(subst *,%,$2),$d))

DEFINES := \
  -D__3DS__ \
  -D$(GAME_REGION) \
  -DNDEBUG \
  -DBUILD_CONFIGURATION_STRING=\"3DS\" \
  -DGAME_VERSION_N=\"8.0-3ds\" \
  -DREDRIVER2_3DS_SMOKE_TEST=$(SMOKE_TEST) \
  -DREDRIVER2_3DS_QUICK_DRIVE=$(QUICK_DRIVE) \
  -DREDRIVER2_3DS_DIAGNOSTICS=$(DIAGNOSTICS) \
  -DREDRIVER2_3DS_GPU_CAPTURE=$(GPU_CAPTURE) \
  -DREDRIVER2_3DS_VRAM_CACHE_SIZE=$(VRAM_CACHE_SIZE) \
  -DREDRIVER2_3DS_SKIP_INTRO=$(SKIP_INTRO) \
  -DREDRIVER2_3DS_SCALE_X10=$(SCALE_X10) \
  -DREDRIVER2_3DS_N3DS_SCALE_X10=$(N3DS_SCALE_X10) \
  -DREDRIVER2_3DS_DRAW_DISTANCE=$(DRAW_DISTANCE) \
  -DREDRIVER2_3DS_MIN_DRAW_DISTANCE=$(MIN_DRAW_DISTANCE) \
  -DREDRIVER2_3DS_START_DRAW_DISTANCE=$(START_DRAW_DISTANCE) \
  -DREDRIVER2_3DS_ADAPTIVE_DISTANCE=$(ADAPTIVE_DISTANCE) \
  -DREDRIVER2_3DS_BENCHMARK=$(BENCHMARK) \
  -DREDRIVER2_3DS_SPOOL_BOUNDARY=$(SPOOL_BOUNDARY) \
  -DREDRIVER2_3DS_TEXTURE_PRELOAD_MIN=$(TEXTURE_PRELOAD_MIN) \
  -DREDRIVER2_3DS_TEXTURE_PRELOAD_MAX=$(TEXTURE_PRELOAD_MAX) \
  -DREDRIVER2_3DS_TEXTURE_DETAIL=$(TEXTURE_DETAIL) \
  -DREDRIVER2_3DS_FOG=$(FOG) \
  -DREDRIVER2_3DS_FOG_TOP_ALPHA=$(FOG_TOP_ALPHA) \
  -DREDRIVER2_3DS_FOG_R=$(FOG_R) \
  -DREDRIVER2_3DS_FOG_G=$(FOG_G) \
  -DREDRIVER2_3DS_FOG_B=$(FOG_B) \
  -DREDRIVER2_3DS_CAR_LOD_DISTANCE=$(CAR_LOD_DISTANCE) \
  -DREDRIVER2_3DS_FLIP_Y=1 \
  -DREDRIVER2_3DS_FAST_BLEND=0 \
  -DREDRIVER2_3DS_RENDERER_BACKEND=$(RENDERER_BACKEND) \
  -DREDRIVER2_3DS_FRAMEBUFFER_READBACK=$(FRAMEBUFFER_READBACK) \
  -DUSE_CD_FILESYSTEM=0 \
  -DUSE_EXTENDED_PRIM_POINTERS=1 \
  -DUSE_PGXP=0

INCLUDES := \
  -I$(CURDIR) \
  -I$(ROOT) \
  -I$(ROOT)/Game \
  -I$(ROOT)/PsyCross/include \
  -I$(ROOT)/PsyCross/include/psx \
  -I$(ROOT)/PsyCross/src \
  -I$(ROOT)/utils \
  -I$(CTRULIB)/include \
  -I$(CURDIR)/shims

# The bundled devkitARM ships the C++ compatibility math wrapper without
# <cmath>; use the matching C headers for this C/C++ mixed codebase.
# Psy-X GTE macros load packed short vectors/matrices through 32-bit pointers;
# they require the legacy aliasing semantics with -O3 and cross-file LTO.
CFLAGS   := -g -Wall -Wno-narrowing -O3 -fno-strict-aliasing -flto=4 -fomit-frame-pointer -mword-relocations -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-math-errno -fsigned-char -D_GLIBCXX_INCLUDE_NEXT_C_HEADERS=1 $(ARCH) $(DEFINES) $(INCLUDES)
CXXFLAGS := $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11
ASFLAGS  := -g $(ARCH)
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -flto=4 -Wl,--gc-sections
LIBS     := -lcitro3d -lctru -lm
LIBDIRS  := $(CTRULIB)
LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

APP_CPP := \
  redriver2_3ds.cpp \
  psyx_3ds_core.cpp \
  psyx_3ds_render_stub.cpp \
  psyx_3ds_c3d.cpp \
  renderer_backend.cpp \
  performance.c \
  runtime_control.cpp \
  mission_gps.cpp \
  psyx_3ds_spual_stub.cpp \
  psyx_3ds_pad.cpp \
  psyx_3ds_fs.cpp \
  pc_debug_stubs.cpp \
  fmv_stub.cpp

GAME_C   := $(call rwildcard,$(ROOT)/Game/,*.c)
GAME_CPP := $(call rwildcard,$(ROOT)/Game/,*.cpp)

PSYX_C := \
  $(ROOT)/PsyCross/src/gpu/PsyX_GPU.cpp \
  $(ROOT)/PsyCross/src/gte/half_float.cpp \
  $(ROOT)/PsyCross/src/gte/PsyX_GTE.cpp \
  $(ROOT)/PsyCross/src/psx/ABS.C \
  $(ROOT)/PsyCross/src/psx/INLINE_C.C \
  $(ROOT)/PsyCross/src/psx/LIBAPI.C \
  $(ROOT)/PsyCross/src/psx/LIBCD.C \
  $(ROOT)/PsyCross/src/psx/LIBETC.C \
  $(ROOT)/PsyCross/src/psx/LIBGPU.C \
  $(ROOT)/PsyCross/src/psx/LIBGTE.C \
  $(ROOT)/PsyCross/src/psx/LIBMCRD.C \
  $(ROOT)/PsyCross/src/psx/LIBPAD.C \
  $(ROOT)/PsyCross/src/psx/LIBSN.C \
  $(ROOT)/PsyCross/src/psx/LIBSPU.C

UTIL_CPP := \
  $(ROOT)/utils/audio_source/snd_wav_cache.cpp \
  $(ROOT)/utils/audio_source/snd_wav_source.cpp \
  $(ROOT)/utils/audio_source/snd_al_source.cpp \
  $(ROOT)/utils/riff.cpp \
  $(ROOT)/utils/targa.cpp

SOURCES := $(APP_CPP) $(GAME_C) $(GAME_CPP) $(PSYX_C) $(UTIL_CPP)
OFILES  := $(addprefix $(BUILD)/,$(addsuffix .o,$(basename $(notdir $(SOURCES))))) $(BUILD)/psx_shader.o
VPATH   := $(sort $(dir $(SOURCES)))
DEPENDS := $(OFILES:.o=.d)

.PHONY: all clean rebuild cia FORCE

all: $(TARGET).3dsx

cia: $(TARGET).cia

$(BUILD):
	mkdir -p $@

# Changed options must rebuild objects; otherwise QUICK_DRIVE/DIAGNOSTICS and
# renderer settings silently reuse binaries built with previous flags.
$(BUILD)/config: FORCE | $(BUILD)
	@printf '%s\n' '$(CXXFLAGS)' '$(LDFLAGS)' '$(LIBS)' > $@.tmp
	@cmp -s $@.tmp $@ || cp $@.tmp $@
	@rm -f $@.tmp

$(OFILES): $(BUILD)/config

$(BUILD)/psx.shbin: shaders/psx.v.pica | $(BUILD)
	picasso -o $@ $<

$(BUILD)/psx_shader.o: $(BUILD)/psx.shbin
	bin2s $< | $(AS) -g -march=armv6k -o $@

$(BUILD)/%.o: %.c | $(BUILD)
	$(CXX) $(CXXFLAGS) -x c++ -MMD -MP -MF $(@:.o=.d) -c $< -o $@

$(BUILD)/%.o: %.C | $(BUILD)
	$(CXX) $(CXXFLAGS) -x c++ -MMD -MP -MF $(@:.o=.d) -c $< -o $@

$(BUILD)/%.o: %.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

$(BUILD)/%.o: %.s | $(BUILD)
	$(AS) $(ASFLAGS) -c $< -o $@

$(TARGET).elf: $(OFILES)
	$(CXX) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

$(TARGET).smdh: $(APP_ICON) Makefile
	$(SMDHTOOL) --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" "$(APP_ICON)" $@

$(TARGET).bnr: $(APP_BANNER) $(APP_BANNER_AUDIO)
	$(BANNERTOOL) makebanner -i "$(APP_BANNER)" -a "$(APP_BANNER_AUDIO)" -o $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	$(_3DSXTOOL) $< $@ --smdh=$(TARGET).smdh

$(TARGET).cia: $(TARGET).elf $(TARGET).smdh $(TARGET).bnr $(CIA_RSF) Makefile
	$(MAKEROM) -f cia -o $@ -target t -elf $< -rsf $(CIA_RSF) -desc app:4 -icon $(TARGET).smdh -banner $(TARGET).bnr -major 0 -minor 2 -micro $(CIA_MICRO)

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).3dsx $(TARGET).cia $(TARGET).smdh $(TARGET).bnr

rebuild: clean all

-include $(DEPENDS)
