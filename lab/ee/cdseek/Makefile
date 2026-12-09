# cdseek.elf: loads cdseek.irx (inside it) with its arguments (see ../../SEEK.md), with
# LLVM, picolibc and neutrino's ../../../ee/mini, as neutrino's loader
#
#   make [OUT=<dir>]    <dir>/cdseek.elf

PS2MAX ?= $(abspath $(CURDIR)/../../../../..)
OUT    ?= $(PS2MAX)/build/apps/neutrino/lab
PS2MAX_LLVM_BIN ?= $(PS2MAX)/build/toolchain/llvm/feature/bin
PICOLIBC    ?= $(PS2MAX)/build/libs/picolibc/install
RT_BUILTINS ?= $(PS2MAX)/build/libs/maxsdk/librt.a
MINI = ../../../ee/mini

OBJS      = main.o irx.o
IRX       = $(OUT)/irx/cdseek.irx
MINI_OBJS = crt0.o syscalls.o kernel.o sifrpc.o iopheap.o sbv.o fio.o fileXio.o posix.o loadfile.o atomic.o

EE_OBJS_DIR = $(OUT)/obj/cdseek
EE_OBJS     = $(MINI_OBJS:%=$(EE_OBJS_DIR)/mini/%) $(OBJS:%=$(EE_OBJS_DIR)/%)
EE_BIN      = $(OUT)/cdseek.elf

EE_CC     = $(PS2MAX_LLVM_BIN)/clang
EE_CFLAGS = --target=mips64el -mcpu=r5900 -mabi=n32 -fno-pic -mno-abicalls -G0 -std=gnu17 -Wno-c23-extensions \
            -fno-strict-aliasing -Os -Wall -Werror -ffunction-sections -fdata-sections -MMD -MP -D_EE \
            -I$(MINI)/include -isystem $(PICOLIBC)/include

all: $(EE_BIN)

$(EE_OBJS): Makefile

$(EE_OBJS_DIR)/mini/%.o: $(MINI)/src/%.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

$(EE_OBJS_DIR)/mini/%.o: $(MINI)/src/%.S
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

$(IRX): FORCE
	$(MAKE) -C ../../iop/cdseek OUT=$(OUT)

$(EE_OBJS_DIR)/irx.o: src/irx.S $(IRX)
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -DIRX_PATH='"$(IRX)"' -c $< -o $@

$(EE_OBJS_DIR)/%.o: src/%.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

$(EE_BIN): $(EE_OBJS) $(MINI)/ld/program.ld
	$(PS2MAX_LLVM_BIN)/ld.lld -m elf32ltsmipn32 -T$(MINI)/ld/program.ld -z max-page-size=128 --gc-sections \
	  -o $@ $(EE_OBJS) $(PICOLIBC)/lib/libc.a $(RT_BUILTINS)

-include $(EE_OBJS:.o=.d)

.PHONY: all FORCE
