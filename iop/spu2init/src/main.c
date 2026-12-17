#include <loadcore.h>
#include <tamtypes.h>
#include <thbase.h>

#include "irx_imports.h"

IRX_ID("spu2init", 1, 0);

/*
 * The SPU2 as a game finds it after a boot from disc
 * --------------------------------------------------
 * An IOP reboot does not reset the SPU2. Started from disc, a game finds it as
 * PS2LOGO left it: initialized by libsd, with PS2LOGO's reverb in core 0.
 * Started from a launcher it finds the launcher's settings, or an SPU2 that was
 * never initialized. Games with a driver that calls sceSdInit with
 * SD_INIT_HOT (Half-Life) keep those settings, with the effects turned on: an
 * effect area in the middle of the memory then overwrites their samples.
 *
 * The register values were read with lab/iop/spustate (ROM 2.00).
 *
 * rom0:CLEARSPU is no alternative: it clears 9 KiB past its own memory. That is
 * harmless only with nothing loaded after it.
 */

#define REG32(a) (*(volatile u32 *)(a))
#define SPU2(a)  (*(volatile u16 *)(0xBF900000 + (a)))

// Per core: CORE for the voices, the switches and the addresses, PARAM for the volumes
#define CORE(c, r)  SPU2((c) * 0x400 + (r))
#define PARAM(c, r) SPU2((c) * 0x28 + (r))

#define VOICE(v)   ((v) * 16)         // VOLL, VOLR, PITCH, ADSR1, ADSR2
#define VOICE_A(v) (0x1C0 + (v) * 12) // SSA, LSAX, NAX
#define PMON       0x180
#define NON        0x184
#define VMIXL      0x188 // VMIXL, VMIXEL, VMIXR, VMIXER
#define MMIX       0x198
#define ATTR       0x19A
#define KON        0x1A0
#define KOFF       0x1A4
#define TSA        0x1A8
#define STD        0x1AC
#define ADMAS      0x1B0
#define ESA        0x2E0
#define DELAYS     0x2E4 // 22 addresses, high and low
#define EEA        0x33C
#define ENDX       0x340
#define STATX      0x344
#define MVOLL      0x760 // MVOL, EVOL, AVOL, BVOL: left and right
#define COEFS      0x774 // 10 coefficients
#define SPDIF_OUT  0x7C0
#define SPDIF_MODE 0x7C6
#define SPDIF_CPY  0x7C8
#define SPDIF_7CA  0x7CA

#define ATTR_ON     0x8000
#define ATTR_UNMUTE 0x4000
#define ATTR_FX     0x0080
#define ATTR_DMA_IO 0x0010
#define ATTR_EXTIN  0x0001

#define SILENCE 0x2800 // libsd's silent sample, at 0x5000 (addresses are in halfwords)

static const u16 volumes[2][8] = {
    {0x3FFF, 0x3FFF, 0x1428, 0x1428, 0, 0, 0, 0},
    {0x3FFF, 0x3FFF, 0, 0, 0x7FFF, 0x7FFF, 0, 0}, // AVOL: core 0's output
};
static const u32 esa[2] = {0xFC810, 0xEFFF8};
static const u32 eea[2] = {0xFFFFF, 0xEFFFF};

// Core 0's reverb: libsd's SD_REV_MODE_STUDIO_3. Core 1 has none: all 0.
static const u16 coefs[10] = {0x6F60, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0xA680, 0x5680, 0x52C0, 0x8000, 0x8000};
static const u16 delays[22] = {
    0x038C, 0x02A4, 0x37EC, 0x2D60, 0x3424, 0x28F0, 0x2F64, 0x25CC, 0x2D64, 0x2368, 0x2364,
    0x17A4, 0x1FB0, 0x12C0, 0x1BBC, 0x0F48, 0x17A8, 0x0C74, 0x0C70, 0x08E0, 0x0550, 0x02A8};

static void set_addr(int c, int reg, u32 addr)
{
    CORE(c, reg)     = addr >> 16;
    CORE(c, reg + 2) = addr;
}

static void set_switch(int c, int reg, u16 high, u16 low)
{
    CORE(c, reg)     = high;
    CORE(c, reg + 2) = low;
}

// Writes halfwords to the sample memory through the FIFO, 32 at a time
static void fill(u32 addr, u32 end, u16 value, int count)
{
    int i, wait;

    while (addr < end) {
        set_addr(0, TSA, addr);
        for (i = 0; i < 32; i++)
            CORE(0, STD) = (i < count) ? value : 0;
        CORE(0, ATTR) = ATTR_ON | ATTR_DMA_IO;
        for (wait = 0; wait < 100 && (CORE(0, STATX) & 0x400); wait++)
            DelayThread(100);
        CORE(0, ATTR) = ATTR_ON;
        addr += 32;
    }
}

int _start(int argc, char **argv)
{
    u32 bus[4];
    int c, i;

    (void)argc;
    (void)argv;

    // The bus settings for the SPU2, as libsd makes them. An IOP reboot does set
    // these back, so the game does not find them
    bus[0]            = REG32(0xBF801404);
    bus[1]            = REG32(0xBF80140C);
    bus[2]            = REG32(0xBF801014);
    bus[3]            = REG32(0xBF801414);
    REG32(0xBF801404) = 0xBF900000;
    REG32(0xBF80140C) = 0xBF900800;
    REG32(0xBF801014) = 0x200B31E1;
    REG32(0xBF801414) = 0x200B31E1;

    // Reset both cores
    SPU2(SPDIF_OUT) = 0;
    DelayThread(1000);
    SPU2(SPDIF_OUT) = 0x8000;
    DelayThread(1000);
    for (c = 0; c < 2; c++) {
        CORE(c, ADMAS) = 0;
        CORE(c, ATTR)  = 0;
    }
    DelayThread(1000);
    for (c = 0; c < 2; c++) {
        CORE(c, ATTR) = ATTR_ON; // muted
        set_switch(c, KOFF, 0xFFFF, 0xFF);
        set_switch(c, PMON, 0, 0);
        set_switch(c, NON, 0, 0);
        for (i = 0; i < 8; i++)
            PARAM(c, MVOLL + 2 * i) = 0;
    }

    // Silence: the sample all voices start on, and the effects' memory
    fill(SILENCE, SILENCE + 32, 0x0707, 8);
    for (c = 0; c < 2; c++)
        fill(esa[c], eea[c], 0, 0);

    for (c = 0; c < 2; c++) {
        for (i = 0; i < 24; i++) {
            CORE(c, VOICE(i) + 0) = 0;
            CORE(c, VOICE(i) + 2) = 0;
            CORE(c, VOICE(i) + 4) = 0x3FFF;
            CORE(c, VOICE(i) + 6) = 0;
            CORE(c, VOICE(i) + 8) = 0;
            set_addr(c, VOICE_A(i), SILENCE);
        }
        set_switch(c, KON, 0xFFFF, 0xFF);
    }
    DelayThread(1000);
    for (c = 0; c < 2; c++)
        set_switch(c, KOFF, 0xFFFF, 0xFF);
    DelayThread(1000);

    for (c = 0; c < 2; c++) {
        set_switch(c, ENDX, 0, 0);
        for (i = 0; i < 4; i++)
            set_switch(c, VMIXL + 4 * i, 0xFFFF, 0xFF);
        CORE(c, MMIX) = 0xFFF;
        set_addr(c, ESA, esa[c]);
        CORE(c, EEA) = eea[c] >> 16;
        for (i = 0; i < 22; i++)
            set_addr(c, DELAYS + 4 * i, (c == 0) ? delays[i] : 0);
        for (i = 0; i < 10; i++)
            PARAM(c, COEFS + 2 * i) = (c == 0) ? coefs[i] : 0;
        for (i = 0; i < 8; i++)
            PARAM(c, MVOLL + 2 * i) = volumes[c][i];
    }
    CORE(0, ATTR) = ATTR_ON | ATTR_UNMUTE | ATTR_FX;
    CORE(1, ATTR) = ATTR_ON | ATTR_UNMUTE | ATTR_FX | ATTR_EXTIN;

    SPU2(SPDIF_MODE) = 0x900;
    SPU2(SPDIF_CPY)  = 0x200;
    SPU2(SPDIF_7CA)  = 8;
    SPU2(SPDIF_OUT)  = 0xC032;

    REG32(0xBF801404) = bus[0];
    REG32(0xBF80140C) = bus[1];
    REG32(0xBF801014) = bus[2];
    REG32(0xBF801414) = bus[3];

    return MODULE_NO_RESIDENT_END;
}
