# The MMCE modules, from ps2-mmce's mmceman (the submodule mmceman, a branch
# with mmcefhi, neutrino's file handle interface), on maxsdk's sio2hub:
#   make            mmceman.irx (the full driver, for the loader)
#   make MMCE_FHI=1 mmcefhi.irx (the FHI, for neutrino's emulation)
MMCE_DIR ?= mmceman
MMCE_FHI ?= 0

IOP_SRC_DIR = $(MMCE_DIR)/mmceman/src/
# its own sources, whose warnings are not ours
IOP_CFLAGS += -I$(IOP_SRC_DIR) -I$(MMCE_DIR)/mmceman/include -Wno-pointer-sign
# its SIO2 waits sleep on sio2hub's interrupt (mmce_sio2.c)
IOP_CFLAGS += -DSIO2HUB

ifeq ($(MMCE_FHI),1)
  IOP_CFLAGS += -DMMCEDRV -DFHI
  IOP_OBJS = ioplib.o sio2hub_hook.o mmce_sio2.o mmcedrv.o mmce_fhi.o fhi_stubs.o
  IOP_EXPORTS = fhi.ilb
  IOP_BIN = mmcefhi.irx
else
  IOP_CFLAGS += -DIOMANX_OLD_NAME_COMPATIBILITY=0 -DIOMANX_OLD_NAME_ADDDELDRV=0
  IOP_OBJS = ioplib.o sio2hub_hook.o mmce_sio2.o mmce_cmds.o mmce_fs.o mmceman.o
  IOP_IMPORTS_FIRST = iomanx
  IOP_BIN = mmceman.irx
endif

include ../Rules.make

$(IOP_OBJS_DIR)fhi_stubs.o: fhi_stubs.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@

# the SIO2 lock is maxsdk's sio2hub, not mmceman's sio2man_hook.c
$(IOP_OBJS_DIR)sio2hub_hook.o: sio2hub_hook.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@
