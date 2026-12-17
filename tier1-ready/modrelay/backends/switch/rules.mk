#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
#
# CONFIG_JSON is the filename of the NPDM config file (.json), relative to the project folder.
#   If not set, it attempts to use one of the following (in this order):
#     - <Project name>.json
#     - config.json
#---------------------------------------------------------------------------------
export TARGET := $(NAME)
# Intermediate files (make.ps1 -BuildDir): one directory per variant.
MODRELAY_BUILD_DIR ?= build
ifeq ($(MODRELAY_RECOMP),1)
# Recompiled games: static hooks, built apart from the exlaunch module.
BUILD		:=	$(MODRELAY_BUILD_DIR)/recomp
else
BUILD		:=	$(MODRELAY_BUILD_DIR)
endif
ROOT_SOURCE := $(MODRELAY_SWITCH)/source
MODULES := $(shell find "$(ROOT_SOURCE)" -mindepth 1 -maxdepth 1 -type d)
SOURCES := $(shell find "$(ROOT_SOURCE)" "$(TOPDIR)/source" -type d)

DATA		:=	data
INCLUDES	:=	include

# Extra compiler definitions of the mod (make.ps1 -Defines).
DEFINES += $(MODRELAY_DEFINES)

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIC -fvisibility=hidden

CFLAGS	:=	-g -Wall -Werror -O3 \
			-ffunction-sections \
			-Wno-format-zero-length \
			-fdata-sections \
			$(ARCH) \
			$(DEFINES)

CFLAGS	+=	$(INCLUDE) -D__SWITCH__ -D__RTLD_6XX__

CFLAGS	+= $(EXL_CFLAGS) -I"$(DEVKITPRO)/libnx/include" -I$(ROOT_SOURCE) -I$(MODRELAY_ROOT)/include $(addprefix -I,$(MODULES))

CXXFLAGS	:= $(CFLAGS) $(EXL_CXXFLAGS) -fno-rtti -fno-exceptions -fno-asynchronous-unwind-tables -fno-unwind-tables -std=gnu++23

ASFLAGS	:=	-g $(ARCH)
LINKER_MISC := $(shell if command -v cygpath >/dev/null 2>&1; then cygpath -m "$(MODRELAY_SWITCH)/misc"; else printf '%s' "$(MODRELAY_SWITCH)/misc"; fi)
LDFLAGS	:=  -specs=$(SPECS_PATH)/$(SPECS_NAME) -g $(ARCH) -Wl,-Map,$(notdir $*.map) -nostartfiles \
            -Wl,-T,"$(LINKER_MISC)/link.ld",--version-script="$(LINKER_MISC)/module.ver"

LIBS	:=

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS :=
ifeq ($(MODRELAY_RECOMP),1)
SOURCES += $(MODRELAY_SWITCH)/recomp
CFLAGS += -DMODRELAY_RECOMP
CXXFLAGS += -DMODRELAY_RECOMP
# MOD0 points at .eh_frame_hdr: a well-formed one (with the functions that have
# unwind tables) for the recompiler, which reads it for function starts.
LDFLAGS += -Wl,--eh-frame-hdr
# A recompiled game reaches the network through the Hub, over the memory
# buses: its module has no native transport, whatever the mod asks for, and
# keeps the system services of a native mod (save data, keyboard, settings).
ifeq ($(MODRELAY_NATIVE_TRANSPORT),1)
MODRELAY_SYSTEM := 1
MODRELAY_NATIVE_TRANSPORT := 0
endif
endif
ifeq ($(MODRELAY_NATIVE_TRANSPORT),1)
MODRELAY_SYSTEM := 1
SOURCES += $(MODRELAY_SWITCH)/native
CFLAGS += -DMODRELAY_NATIVE_TRANSPORT
CXXFLAGS += -DMODRELAY_NATIVE_TRANSPORT
LIBDIRS += $(DEVKITPRO)/libnx
LIBS += -lnx
endif
ifeq ($(MODRELAY_SYSTEM),1)
SOURCES += $(MODRELAY_ROOT)/src $(MODRELAY_SWITCH)/system
# The chat (include/modrelay/chat.h): the native transport carries it, or the
# Hub DLL through memory where there is none (a recompiled game).
CFLAGS += -DMODRELAY_CHAT=1
CXXFLAGS += -DMODRELAY_CHAT=1
endif
# Dear ImGui over the game's NVN frames (include/modrelay/imgui.hpp), with the
# Hub's copy of ImGui. MODRELAY_IMGUI_HEAP: bytes of the module's own heap for
# ImGui, 0 for a mod that gives its memory.
ifeq ($(MODRELAY_IMGUI),1)
MODRELAY_IMGUI_DIR := $(MODRELAY_ROOT)/host/third_party/imgui
MODRELAY_IMGUI_HEAP ?= 0x200000
# src/ui: the Hub drawn in the game (ui/game_hub.hpp).
SOURCES += $(MODRELAY_SWITCH)/imgui $(MODRELAY_ROOT)/src/imgui $(MODRELAY_ROOT)/src/ui $(MODRELAY_IMGUI_DIR)
IMGUI_FLAGS := -DMODRELAY_IMGUI -DMODRELAY_IMGUI_HEAP=$(MODRELAY_IMGUI_HEAP) \
    -DIMGUI_DISABLE_FILE_FUNCTIONS -DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS \
    -I$(MODRELAY_IMGUI_DIR) -I$(MODRELAY_ROOT)/third_party -I$(MODRELAY_ROOT)/src
CFLAGS += $(IMGUI_FLAGS)
# The Hub's typefaces (imgui/fonts.s).
ASFLAGS += -Wa,-I$(MODRELAY_ROOT)/host/assets
# The guards of function-local statics wait through libstdc++'s threads,
# which abort in a module; ImGui only starts on the render thread.
CXXFLAGS += $(IMGUI_FLAGS) -fno-threadsafe-statics
endif

#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(notdir $(BUILD)),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(BUILD)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(SOURCES) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
ifeq ($(MODRELAY_RECOMP),1)
# No code is mapped or patched at run time: recomp/ replaces these.
CPPFILES	:=	$(filter-out hook_impl.cpp inline_impl.cpp mem_layout.cpp,$(CPPFILES))
SFILES		:=	$(filter-out inline_asm.s,$(SFILES))
endif
ifneq ($(MODRELAY_NATIVE_TRANSPORT),1)
# The native transport and its Connect button logic.
CFILES		:=	$(filter-out transport.c link.c,$(CFILES))
endif
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export MODRELAY_PROFILE_JSON ?= $(abspath ../mod.json)
export MODRELAY_PYTHON ?= python
export OFILES := $(OFILES_BIN) $(OFILES_SRC) $(if $(wildcard $(MODRELAY_PROFILE_JSON)),modrelay_profile.o)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD) -I$(ROOT_SOURCE)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CONFIG_JSON)),)
	jsons := $(wildcard *.json)
	ifneq (,$(findstring $(TARGET).json,$(jsons)))
		export APP_JSON := $(TOPDIR)/$(TARGET).json
	else
		ifneq (,$(findstring config.json,$(jsons)))
			export APP_JSON := $(TOPDIR)/config.json
		endif
	endif
else
	export APP_JSON := $(TOPDIR)/$(CONFIG_JSON)
endif

.PHONY: $(BUILD) clean all

#---------------------------------------------------------------------------------
all: $(BUILD)

# Every Switch module holds exlaunch, its Atmosphère, libnx (source/lib/nx)
# and And64InlineHook parts, and rtld.
MODRELAY_LICENSES := exlaunch-GPL-2.0.txt Atmosphere-NOTICE.txt libnx-ISC.txt And64InlineHook-MIT.txt rtld-ISC.txt \
    $(if $(filter 1,$(MODRELAY_IMGUI)),DearImGui-MIT.txt nvn-headers-MIT.txt Cinzel-OFL-1.1.txt Manrope-OFL-1.1.txt)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(MK_PATH)/rules.mk
ifeq ($(MODRELAY_RECOMP),1)
	@[ -n "$(MODRELAY_GAME_MAIN)" ] || { echo "MODRELAY_GAME_MAIN: the game's main is required"; exit 1; }
	@$(MODRELAY_PYTHON) "$(MODRELAY_ROOT)/backends/recomp/modrelay-recomp.py" make-switch \
		--elf "$(OUTPUT).elf" --nso "$(OUTPUT).nso" --main "$(MODRELAY_GAME_MAIN)" --out "$(RECOMP_OUT)" \
		--mod-name "$(NAME)" --profile "$(MODRELAY_PROFILE_JSON)"
	@$(MODRELAY_PYTHON) "$(MODRELAY_ROOT)/tools/licenses.py" "$(RECOMP_OUT)/../licenses" $(MODRELAY_LICENSES)
else
	@mkdir -p "$(OUT)"
	@cp "$(BUILD)/$(TARGET).nso" "$(OUT)/subsdk9"
	@$(MODRELAY_PYTHON) "$(MODRELAY_ROOT)/tools/licenses.py" "$(OUT)/../../licenses" $(MODRELAY_LICENSES)
endif

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD)


#---------------------------------------------------------------------------------
else
.PHONY:	all 

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------

all	:	$(OUTPUT).nso

$(OUTPUT).nso	:	$(OUTPUT).elf

$(OUTPUT).elf	:	$(OFILES)

$(OFILES_SRC)	: $(HFILES_BIN)

# The compiler flags of the last build: a change (a define the SDK or the mod
# adds) rebuilds every object, which make would otherwise keep.
MODRELAY_FLAGS := $(CC) $(CFLAGS) | $(CXX) $(CXXFLAGS) | $(ASFLAGS)
$(OFILES_SRC) : modrelay.flags
modrelay.flags: FORCE
	@printf '%s\n' '$(subst ','\'',$(MODRELAY_FLAGS))' | cmp -s - $@ || \
		printf '%s\n' '$(subst ','\'',$(MODRELAY_FLAGS))' > $@
.PHONY: FORCE
FORCE:

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

modrelay_profile.bin: $(MODRELAY_PROFILE_JSON) $(MODRELAY_ROOT)/tools/embed_profile.py
	$(MODRELAY_PYTHON) "$(MODRELAY_ROOT)/tools/embed_profile.py" blob "$@" "$<"

modrelay_profile.o: modrelay_profile.bin $(MODRELAY_SWITCH)/profile.s
	$(CC) $(ASFLAGS) -c "$(MODRELAY_SWITCH)/profile.s" -o "$@"

-include $(DEPENDS)

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------

