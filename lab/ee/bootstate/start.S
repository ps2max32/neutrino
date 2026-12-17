/*
 * The state a program finds at its first instruction: every register goes to
 * "state", then it waits for ever. Compare the savestates of a boot from disc
 * and one by neutrino (PCSX2).
 */
    .set noreorder
    .set noat
    .set nomacro
    .text
    .globl _start
    .ent _start
_start:
    lui   $1, %hi(state)
    addiu $1, $1, %lo(state)
    .irp n,0,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    sq    $\n, 16*\n($1)
    .endr
    mfhi  $2
    pcpyld $2, $0, $2
    sq    $2, 0x200($1)
    mflo  $2
    sq    $2, 0x210($1)
    mfsa  $2
    sq    $2, 0x220($1)
    cfc1  $2, $31
    sq    $2, 0x230($1)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    swc1  $f\n, 0x240+4*\n($1)
    sqc2  $vf\n, 0x400+16*\n($1)
    .endr
    .irp n,0,1,2,3,4,5,6,8,9,10,11,12,13,14,15,16,23,24,25,28,29,30
    mfc0  $2, $\n
    nop
    sw    $2, 0x300+4*\n($1)
    .endr
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,20,21,22,26,27,28,29,31
    cfc2  $2, $vi\n
    nop
    sw    $2, 0x380+4*\n($1)
    .endr
    sync.l
1:  nop
    nop
    nop
    b     1b
    nop
    .end _start
    .bss
    .align 6
    .globl state
state: .space 0x600
