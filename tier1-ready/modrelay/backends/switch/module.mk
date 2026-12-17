.DEFAULT_GOAL := all
ifeq ($(strip $(PROGRAM_ID)),)
$(error Declare PROGRAM_ID in the mod's build configuration)
endif
NAME ?= $(notdir $(CURDIR))
# Output root (make.ps1 -Dist). A mod that builds several variants gives each
# its own; the mod's OUT may refer to $(DIST), defined with "=".
DIST ?= $(if $(MODRELAY_DIST),$(MODRELAY_DIST),$(CURDIR)/dist)
OUT ?= $(DIST)/$(NAME)/exefs
# Recompiled games: <dist>/Recomp/<mod>/ holds exefs/subsdk9 and modrelay-patch.json.
# The game and mod versions come from the mod's profile (mod.json).
RECOMP_OUT := $(DIST)/Recomp/$(NAME)
LOAD_KIND ?= Module
MODRELAY_SWITCH := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
MODRELAY_ROOT := $(abspath $(MODRELAY_SWITCH)/../..)
MK_PATH := $(MODRELAY_SWITCH)
SPECS_PATH := $(MODRELAY_SWITCH)/misc/specs
SPECS_NAME := module.specs
EXL_CFLAGS := $(C_FLAGS) -DEXL_LOAD_KIND=$(LOAD_KIND) -DEXL_LOAD_KIND_ENUM=2 \
    -DEXL_PROGRAM_ID=0x$(PROGRAM_ID) -DMODRELAY_MODULE_NAME=\"$(NAME)\"
EXL_CXXFLAGS := $(CXX_FLAGS)
export
include $(MODRELAY_SWITCH)/rules.mk
