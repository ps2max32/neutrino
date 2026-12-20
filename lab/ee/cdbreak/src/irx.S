// cdbreak.irx, built by ../../iop/cdbreak, inside the ELF: one file to run
    .section .rodata
    .balign 64
    .globl cdbreak_irx
cdbreak_irx:
    .incbin IRX_PATH
    .globl cdbreak_irx_end
cdbreak_irx_end:
