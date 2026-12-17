/*
 * spustate.elf: prints the SPU2's registers as the program finds them
 * (iop/spustate, inside the ELF). As the boot file of a disc it shows what a
 * game gets: from disc, by the system's browser and PS2LOGO, and by neutrino.
 */

#include <iopheap.h>
#include <kernel.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>

extern unsigned char spustate_irx[];
extern unsigned int size_spustate_irx;

int main(void)
{
    int r;

    SifInitRpc(0);
    sbv_patch_enable_lmb();
    SifExecModuleBuffer(spustate_irx, size_spustate_irx, 0, NULL, &r);
    SleepThread();
    return 0;
}
