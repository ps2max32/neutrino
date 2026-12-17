/*
 * Leaves the SPU2 as a program with sound and reverb can leave it: noise in the
 * sample memory, effects on in both cores, all voices into the effects. A game
 * that only sets what it uses (Half-Life) then plays with these settings.
 */

#include "irx_imports.h"

IRX_ID("spudirty", 1, 0);

#define CHUNK 0x4000
static unsigned int noise[CHUNK / 4] __attribute__((aligned(64)));

int _start(int argc, char *argv[])
{
    static sceSdEffectAttr attr = {0, SD_EFFECT_MODE_HALL, 0x3fff, 0x3fff, 0, 0};
    unsigned int x = 1;

    sceSdInit(0);
    for (unsigned int a = 0x5010; a < 0x200000; a += CHUNK) {
        for (int i = 0; i < CHUNK / 4; i++)
            noise[i] = x = x * 1664525 + 1013904223;
        sceSdVoiceTrans(0, SD_TRANS_WRITE | SD_TRANS_MODE_DMA, (u8 *)noise, (u32 *)a, (a + CHUNK > 0x200000) ? 0x200000 - a : CHUNK);
        sceSdVoiceTransStatus(0, 1);
    }
    for (int c = 0; c < 2; c++) {
        sceSdSetAddr(c | SD_ADDR_EEA, 0x1fffff);
        sceSdSetEffectAttr(c, &attr);
        sceSdSetSwitch(c | SD_SWITCH_VMIXEL, 0xffffff);
        sceSdSetSwitch(c | SD_SWITCH_VMIXER, 0xffffff);
        sceSdSetParam(c | SD_PARAM_EVOLL, 0x3fff);
        sceSdSetParam(c | SD_PARAM_EVOLR, 0x3fff);
        sceSdSetParam(c | SD_PARAM_MMIX, 0xfff);
        sceSdSetCoreAttr(c | SD_CORE_EFFECT_ENABLE, 1);
    }
    printf("SPU2 left dirty\n");
    return MODULE_NO_RESIDENT_END;
}
