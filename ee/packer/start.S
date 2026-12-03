// Part of neutrino: the packer's stub. Its own stack, unpack, start the
// program: its crt0 sets the main thread up again.
    .set    noreorder
    .section .text.start, "ax", @progbits
    .globl  _start
_start:
    la      $29, _stack_top
    jal     unpack
    nop
    jr      $2          // the program's entry
    nop
