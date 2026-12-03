/* Part of neutrino: the packer's stub, at ps2-packer's address. Its stack
   and the decoder's work memory are below 0x1e00000. */
ENTRY(_start)
SECTIONS {
    . = 0x01d00000;
    .text : { *(.text.start) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) *(.sdata .sdata.*) *(.got) }
    .bss : { *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON) }
    ASSERT(SIZEOF(.bss) == 0, "the stub has no .bss")
    . = ALIGN(16);
    _payload = .;
    _work = 0x01df0000;
    _stack_top = 0x01df0000;
    ASSERT(_payload < 0x01d80000, "the program does not fit")
    /DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.pdr) *(.comment) *(.gnu.attributes) *(.mdebug.*) }
}
