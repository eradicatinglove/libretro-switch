# SPDX-License-Identifier: MIT
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

#---------------------------------------------------------------------------------
# SWITCH2=0 : build for Switch 1 (OLED/Erista) against stock libnx  [default]
# SWITCH2=1 : build for Switch 2 against libounce (needs ounce-devkit installed)
#---------------------------------------------------------------------------------
SWITCH2 ?= 0

TOPDIR ?= $(CURDIR)

ifeq ($(strip $(SWITCH2)),0)
include $(DEVKITPRO)/libnx/switch_rules
else
include $(DEVKITPRO)/libounce/switch2_rules
endif

#---------------------------------------------------------------------------------
# CORE selects the libretro core, the output NRO name, and (via -DCORE_*) the
# rom subfolder + extensions the picker uses. Add a core: a branch here plus a
# matching block in source/main.cpp. Drop its _libnx.a in this folder first.
#   make                 -> genesis   (sdmc:/roms/genesis)
#   make CORE=snes9x     -> snes      (sdmc:/roms/snes)
#   make CORE=nes        -> nes       (sdmc:/roms/nes)
#   make CORE=gb         -> gb        (sdmc:/roms/gb)
#---------------------------------------------------------------------------------
CORE ?= genesis

ifeq ($(CORE),genesis)
TARGET   := genesis
CORE_LIB := $(TOPDIR)/genesis_plus_gx_libretro_libnx.a
CORE_DEF := -DCORE_GENESIS
else ifeq ($(CORE),snes9x)
TARGET   := snes
CORE_LIB := $(TOPDIR)/snes9x_libretro_libnx.a
CORE_DEF := -DCORE_SNES9X
else ifeq ($(CORE),nes)
TARGET   := nes
CORE_LIB := $(TOPDIR)/fceumm_libretro_libnx.a
CORE_DEF := -DCORE_NES
else ifeq ($(CORE),gb)
TARGET   := gb
CORE_LIB := $(TOPDIR)/gambatte_libretro_libnx.a
CORE_DEF := -DCORE_GB
else ifeq ($(CORE),fbneo)
TARGET   := arcade
CORE_LIB := $(TOPDIR)/fbneo_libretro_libnx.a
CORE_DEF := -DCORE_FBNEO
else
$(error Unknown CORE '$(CORE)'. Use one of: genesis snes9x nes gb fbneo)
endif

BUILD		:=	build
SOURCES		:=	source
DATA		:=	data
INCLUDES	:=	include

#---------------------------------------------------------------------------------
# hbmenu metadata (icon is icon.jpg in this folder, if present)
#---------------------------------------------------------------------------------
APP_TITLE	:=	$(TARGET) (libretro)
APP_AUTHOR	:=	TheOTherSide
APP_VERSION	:=	1.0.0

#---------------------------------------------------------------------------------
# core + file-stream libs are common to both targets; only GL/CPU differ
#---------------------------------------------------------------------------------
CORELIBS := $(CORE_LIB) $(TOPDIR)/libretro_common_fs.a

ifeq ($(strip $(SWITCH2)),0)
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
GLLIBS	:=	-lGLESv2 -lEGL -lglapi -ldrm_nouveau       # Switch 1: GL from switch-mesa
else
ARCH	:=	$(SWITCH2_CPU) -mtp=soft -fPIE
GLLIBS	:=	-lEGL                                       # Switch 2: OunceVK is self-contained
endif

LIBS	:=	$(CORELIBS) $(GLLIBS) -lnx -lm

CFLAGS	:=	-g -Wall -O2 -ffunction-sections $(ARCH) $(DEFINES)
CFLAGS	+=	$(INCLUDE) -D__SWITCH__ $(CORE_DEF)
CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++17
ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBDIRS	:= $(PORTLIBS) $(LIBNX)

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------
export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
	export LD	:=	$(CC)
else
	export LD	:=	$(CXX)
endif

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

# per-core hbmenu icon: icons/<target>.jpg (icons/genesis.jpg, icons/snes.jpg, ...),
# falling back to icon.jpg, then to no icon.
APP_ICON := $(TOPDIR)/icons/$(TARGET).jpg
ifeq ($(wildcard $(APP_ICON)),)
	APP_ICON := $(TOPDIR)/icon.jpg
endif
export APP_ICON
ifeq ($(wildcard $(APP_ICON)),)
	NROFLAGS :=
else
	NROFLAGS := --icon=$(APP_ICON)
endif
export NROFLAGS += --nacp=$(CURDIR)/$(TARGET).nacp

.PHONY: $(BUILD) clean all
#---------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf

#---------------------------------------------------------------------------------
else
.PHONY:	all
DEPENDS	:=	$(OFILES:.o=.d)

all	:	$(OUTPUT).nro
$(OUTPUT).nro	:	$(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf	:	$(OFILES)
$(OFILES_SRC)	: $(HFILES_BIN)

%.bin.o	%_bin.h :	%.bin
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
