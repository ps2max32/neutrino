/*
 * Prints all the SPU2's registers, 16 per line, as they are at this moment.
 * Core 0 is 000-3ff, core 1 400-7ff, the volumes and the effects' coefficients of
 * both are at 760-7af.
 */

#include "irx_imports.h"

IRX_ID("spustate", 1, 0);

#define REG32(a) (*(volatile u32 *)(a))

static u16 r[0x400];

int _start(int argc, char *argv[])
{
    u32 bus[4] = {REG32(0xBF801404), REG32(0xBF80140C), REG32(0xBF801014), REG32(0xBF801414)};

    REG32(0xBF801404) = 0xBF900000;
    REG32(0xBF80140C) = 0xBF900800;
    REG32(0xBF801014) = 0x200B31E1;
    REG32(0xBF801414) = 0x200B31E1;
    for (int i = 0; i < 0x400; i++) // without the data ports, 1ac and 5ac
        r[i] = ((i & 0x1ff) == 0x1ac / 2) ? 0 : *(volatile u16 *)(0xBF900000 + 2 * i);
    REG32(0xBF801404) = bus[0];
    REG32(0xBF80140C) = bus[1];
    REG32(0xBF801014) = bus[2];
    REG32(0xBF801414) = bus[3];
    printf("SPU2 bus %08x %08x %08x %08x\n", bus[0], bus[1], bus[2], bus[3]);
    for (int i = 0; i < 0x400; i += 16)
        printf("SPU2 %03x: %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x\n", 2 * i,
               r[i], r[i + 1], r[i + 2], r[i + 3], r[i + 4], r[i + 5], r[i + 6], r[i + 7],
               r[i + 8], r[i + 9], r[i + 10], r[i + 11], r[i + 12], r[i + 13], r[i + 14], r[i + 15]);
    printf("SPU2 end\n");
    return MODULE_NO_RESIDENT_END;
}
