# The PSX DVR's file system (PSX DESR consoles), on ps2sdk's dvrdrv.irx (pvrdrv):
#   make DVRFILE_FS=1    dvrfile.irx      (an iomanX device, for the loader)
#   make DVRFILE_FHI=1   dvrfile_fhi.irx  (the FHI, for neutrino's emulation)
DVRFILE_FS  ?= 0
DVRFILE_FHI ?= 0

ifeq ($(DVRFILE_FS),1)
  IOP_OBJS     = dvrfile.o
  IOP_BIN      = dvrfile.irx
  IOP_CFLAGS  += -DDVRFILE_FS -DIOMANX_OLD_NAME_COMPATIBILITY=0 -DIOMANX_OLD_NAME_ADDDELDRV=0
  IOP_IMPORTS_FIRST = iomanx
else ifeq ($(DVRFILE_FHI),1)
  IOP_OBJS     = dvrfile_fhi.o
  IOP_EXPORTS  = src/exports.ilb
  IOP_BIN      = dvrfile_fhi.irx
  IOP_CFLAGS  += -DDVRFILE_FHI
endif

include ../Rules.make
