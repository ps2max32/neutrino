/*
 * Ratchet & Clank 3 / Up Your Arsenal
 *
 * The game loads an IOP module, IOP_stash_daemon, with a pointer to an IOP
 * buffer that the EE side allocated on the IOP just before. The
 * pointer is not the one the allocation returned, but a constant that is only
 * right on a retail PS2, scrambled by the modules that are loaded:
 *   - for each module without a name, and each "Deci*" module (DECI2, TOOL
 *     units only), it is shifted left once;
 *   - for each "cdvd*" module it is shifted right once (arithmetic).
 * A retail PS2 has two cdvd modules (cdvd_driver, cdvd_ee_driver) and no
 * others, so the pointer is shifted right twice:
 *   main game     (SCUS_973.53 etc.): 0x8012fc00 -> 0xe004bf00
 *   online part   (I5BOOTN.ELF):      0x00132400 -> 0x0004c900
 * Bit 29 of the result is a flag (set only by the main game) that makes the
 * daemon allocate the sound buffers it hands out later; the low 28 bits are
 * the address of the buffer. The daemon loads the game's IOP modules into
 * that buffer and frees it again.
 *
 * Under neutrino the IOP memory is laid out differently, so the buffer is
 * allocated elsewhere. The daemon then frees an address that was never
 * allocated, the 480 KiB buffer stays in use, and a later allocation of the
 * sound library fails: the game freezes after the first cutscene.
 *
 * Fix: put these two buffers where a retail PS2 puts them, so the game's
 * constants are right. This also needs neutrino's own modules to look like
 * a retail PS2's to the daemon: every module has a name, none starts with
 * "Deci", and exactly two start with "cdvd".
 */
#include <loadcore.h>
#include <sysmem.h>
#include <tamtypes.h>

#include "mprintf.h"
#include "ioplib.h"

#define MODNAME "rc_uya"
IRX_ID(MODNAME, 1, 2);

typedef void *(*fp_AllocSysMemory)(int mode, int size, void *ptr);
static fp_AllocSysMemory org_AllocSysMemory;

static const struct
{
    int size;
    void *addr;
} retail_alloc[] = {
    {0x78000, (void *)0x4bf00}, // main game
    {0x4e900, (void *)0x4c900}, // online part
};

static void *hooked_AllocSysMemory(int mode, int size, void *ptr)
{
    unsigned int i;

    for (i = 0; i < sizeof(retail_alloc) / sizeof(retail_alloc[0]); i++) {
        if (size == retail_alloc[i].size) {
            void *r = org_AllocSysMemory(ALLOC_ADDRESS, size, retail_alloc[i].addr);
            if (r != NULL)
                return r;
            M_PRINTF("0x%x bytes at %p are not free, the game will hang\n", size, retail_alloc[i].addr);
            break;
        }
    }

    return org_AllocSysMemory(mode, size, ptr);
}

int _start(int argc, char **argv)
{
    // hook AllocSysMemory
    iop_library_t *lib_sysmem = ioplib_getByName("sysmem");
    org_AllocSysMemory = ioplib_hookExportEntry(lib_sysmem, 4, hooked_AllocSysMemory);
    ioplib_relinkExports(lib_sysmem);

    return MODULE_RESIDENT_END;
}
