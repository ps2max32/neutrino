# cdbreak.irx: what sceCdBreak does with the cdvdman of each IOPRP (see
# ../../BREAK.md), with LLVM as neutrino's IOP modules (../../../iop/Rules.make)
#
#   make [OUT=<dir>]    <dir>/irx/cdbreak.irx

PS2MAX ?= $(abspath $(CURDIR)/../../../../..)
OUT    ?= $(PS2MAX)/build/apps/neutrino/lab
IOP_OBJS = cdbreak.o

include ../../../iop/Rules.make
