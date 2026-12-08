# cdseek.irx: measures the disc drive (see ../../SEEK.md), with LLVM as
# neutrino's IOP modules (../../../iop/Rules.make)
#
#   make [OUT=<dir>]    <dir>/irx/cdseek.irx

PS2MAX ?= $(abspath $(CURDIR)/../../../../..)
OUT    ?= $(PS2MAX)/build/apps/neutrino/lab
IOP_OBJS = cdseek.o

include ../../../iop/Rules.make
