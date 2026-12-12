# Building an IOP module with LLVM: clang for mipsel-none-irx and ld.lld --irx,
# set up by maxsdk's iop.mk. Each module's Makefile sets
#
#   IOP_OBJS     its objects
#   IOP_EXPORTS  its exports, an ILB file (src/exports.ilb), if it has any:
#                ld.lld writes an export table per library in it (_exp_<name>)
#   IOP_IMPORTS_FIRST  ps2sdk's libraries to take a name from before any other
#                that has it too (iomanX: AddDrv, open, ... and not ioman's)
#   IOP_BIN      the .irx, if not called as the directory
#   IOP_CFLAGS   anything more
#
#   make [DEBUG=1] [OUT=<dir>]    <dir>/irx/<module>.irx
#
# Imports: a module calls the functions of other modules as their headers
# declare them, and ld.lld makes the import tables from ILB files: the first one
# that lists a name provides it. In this order: IOP_IMPORTS_FIRST, the exports
# of neutrino's modules (iop/*/src/exports.ilb), then ps2sdk's IOP headers
# (made by maxsdk's mkilb.py into <OUT>/ilb), then the maxsdk modules neutrino
# loads (sio2hub).
#
# PS2MAX is the ps2max tree: its LLVM and maxsdk, and ps2sdk's IOP headers.

NEUTRINO_IOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PS2MAX ?= $(abspath $(NEUTRINO_IOP)/../../..)
OUT    ?= $(PS2MAX)/build/apps/neutrino
MAXSDK ?= $(PS2MAX)/libs/maxsdk

IOP_SRC_DIR ?= src/
IOP_BIN     ?= $(notdir $(CURDIR)).irx

# maxsdk's IOP_CFLAGS replace what is there
MODULE_CFLAGS := $(IOP_CFLAGS)
IOP_ILB_DIR   := $(OUT)/ilb
include $(MAXSDK)/iop/iop.mk

# neutrino's headers first: some have the same name as ps2sdk's
IOP_CFLAGS := -D_IOP $(filter-out -std=%,$(IOP_CFLAGS)) -std=gnu17 -Wno-c23-extensions -Os $(if $(filter 1,$(DEBUG)),-DDEBUG) \
              -Iinclude -Isrc -I../common -I../../common/include $(MODULE_CFLAGS) $(IOP_INCS)
IOP_C_COMPILE = $(IOP_CC) $(IOP_CFLAGS) -MMD -MP

# a directory of its own for each variant of a module
IOP_IRX       = $(OUT)/irx/$(IOP_BIN)
IOP_OBJS_DIR := $(OUT)/obj/$(IOP_BIN:.irx=)$(if $(filter 1,$(DEBUG)),.debug)/
DIR_GUARD     = @mkdir -p $(@D)

IOP_LINK      := $(addprefix $(IOP_OBJS_DIR),$(IOP_OBJS))
NEUTRINO_ILBS := $(sort $(wildcard $(NEUTRINO_IOP)/*/src/exports.ilb)) $(MAXSDK)/iop/sio/sio2hub/src/exports.ilb
IOP_ILBS       = $(IOP_IMPORTS_FIRST:%=$(IOP_ILB_DIR)/%.ilb) @$(IOP_ILB_RSP) $(NEUTRINO_ILBS)
IOP_LINK_FLAGS = -Wl,--gc-sections $(IOP_LDFLAGS) $(if $(IOP_EXPORTS),-Wl$(iop_comma)--irx-export=$(abspath $(IOP_EXPORTS))) $(IOP_ILBS)
BUILD_DEPS     = Makefile $(NEUTRINO_IOP)/Rules.make $(MAXSDK)/iop/iop.mk

all: $(IOP_IRX)

$(IOP_LINK): $(BUILD_DEPS)

$(IOP_OBJS_DIR)%.o: $(IOP_SRC_DIR)%.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@

# $(IOP_OBJS_DIR)module.irx keeps the symbols, for looking up addresses
$(IOP_IRX): $(IOP_LINK) $(IOP_EXPORTS) $(NEUTRINO_ILBS) $(IOP_ILB_RSP)
	@mkdir -p $(@D)
	$(IOP_CC) -o $(IOP_OBJS_DIR)module.irx $(IOP_LINK) $(IOP_LINK_FLAGS)
	$(IOP_CC) -s -o $@ $(IOP_LINK) $(IOP_LINK_FLAGS)

clean:
	rm -rf $(IOP_OBJS_DIR) $(IOP_IRX)

-include $(IOP_LINK:.o=.d)

.PHONY: all clean
.SECONDARY:
