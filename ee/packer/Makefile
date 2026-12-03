# The packer (pack.py) and its stub, with LLVM:
#
#   make [OUT=<dir>]    <dir>/obj/packer/stub.elf

PS2MAX ?= $(abspath $(CURDIR)/../../../..)
OUT    ?= $(PS2MAX)/build/apps/neutrino
PS2MAX_LLVM_BIN ?= $(PS2MAX)/build/toolchain/llvm/feature/bin

OBJ    = $(OUT)/obj/packer
CFLAGS = --target=mips64el -mcpu=r5900 -mabi=n32 -fno-pic -mno-abicalls -G0 -std=gnu17 -Os -Wall -Werror \
         -ffreestanding -fno-builtin -ffunction-sections -fdata-sections

all: $(OBJ)/stub.elf

$(OBJ)/%.o: %.c lzma.h Makefile
	@mkdir -p $(@D)
	$(PS2MAX_LLVM_BIN)/clang $(CFLAGS) -c $< -o $@

$(OBJ)/%.o: %.S Makefile
	@mkdir -p $(@D)
	$(PS2MAX_LLVM_BIN)/clang $(CFLAGS) -c $< -o $@

$(OBJ)/stub.elf: $(OBJ)/start.o $(OBJ)/stub.o $(OBJ)/lzma.o stub.ld
	$(PS2MAX_LLVM_BIN)/ld.lld -m elf32ltsmipn32 -Tstub.ld --gc-sections -o $@ $(filter %.o,$^)

clean:
	rm -rf $(OBJ)

.PHONY: all clean
