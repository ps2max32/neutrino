// Part of neutrino: the packer's stub. Its own stack, unpack, start the
// program: its crt0 sets the main thread up again. a0 goes to the program
// as it came: a loader that starts it as a thread (ps2link, mxlink) passes
// its argument block there.
    .set    noreorder
    .section .text.start, "ax", @progbits
    .globl  _start
_start:
    move    $16, $4     // a0, kept by unpack (s0 is callee-saved)
    la      $29, _stack_top
    jal     unpack
    nop
    jr      $2          // the program's entry
    move    $4, $16
