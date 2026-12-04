/*
 * sio2man hook: all transfers of the other SIO2 drivers (pad, memory card,
 * multitap, remote) go through our semaphores, so the MX4SIO driver can take
 * the SIO2 for itself between them (sio2man_hook_sio2_lock).
 *
 * From ps2sdk's mx4sio_bd before commit b55d76425, which works with any
 * sio2man from 1.2 on: the ROM's (rom0:XSIO2MAN 1.x, rom1:SIO2MAN 2.x) and
 * the ones games load. Unlike that version, every library called "sio2man"
 * is hooked, one of each major version: ps2sdk's sio2man registers itself
 * twice (2.x and, for older modules, 1.x), and a driver on the table that
 * was not hooked would use the SIO2 behind our back. A sio2man loaded later
 * is hooked when it registers, and unhooked again when that is refused.
 */
#include <stdio.h>
#include <string.h>
#include <thsemap.h>

#include "ioplib.h"
#include "sio2man.h"
#include "sio2man_hook.h"

// #define DEBUG  //comment out this line when not debugging
#include "module_debug.h"

#define PORT_NR 3

static int lock_sema  = -1;
static int lock_sema2 = -1;

// sio2man function typedefs
typedef void (*psio2_transfer_init)(void);
typedef int (*psio2_transfer)(sio2_transfer_data_t *td);
typedef void (*psio2_transfer_reset)(void);

/*
 * The exports hooked, by major version (index 0: 1.x, 1: 2.x):
 *   both: 23 pad_transfer_init, 24 mc_transfer_init, 25 transfer, 26 transfer_reset,
 *         46 pad_transfer_init, 47 mc_transfer_init, 48 mtap_transfer_init
 *   1.x (rom0:XSIO2MAN):  49 transfer, 50 transfer_reset
 *   2.x (rom1:SIO2MAN):   49 rm_transfer_init, 50 unk_transfer_init, 51 transfer, 52 transfer_reset
 */
#define MAX_EXPORT 53
static iop_library_t *hooked_lib[2];
static void *orig[2][MAX_EXPORT];

// Generic sio2man init function
static void _sio2_transfer_init(psio2_transfer_init init_func)
{
    WaitSema(lock_sema);
    init_func();
}

// Generic sio2man transfer function
static int _sio2_transfer(psio2_transfer transfer_func, sio2_transfer_data_t *td)
{
    int rv, i;

    // Do not allow transfers to/from our used port
    for (i = 0; i < 16; i++) {
        // Last transfer, we're ok.
        if (td->regdata[i] == 0)
            break;

        // Wrong port, abort.
        if ((td->regdata[i] & 3) == PORT_NR)
            return 1;
    }

    WaitSema(lock_sema2);
    rv = transfer_func(td);
    SignalSema(lock_sema2);

    return rv;
}

// Generic sio2man transfer_reset function
static void _sio2_transfer_reset(psio2_transfer_reset reset_func)
{
    reset_func();
    SignalSema(lock_sema);
}

// Hooked sio2man functions, one of each for both major versions
#define INIT(v, n)  static void init_##v##_##n(void) { _sio2_transfer_init((psio2_transfer_init)orig[v][n]); }
#define XFER(v, n)  static int xfer_##v##_##n(sio2_transfer_data_t *td) { return _sio2_transfer((psio2_transfer)orig[v][n], td); }
#define RESET(v, n) static void reset_##v##_##n(void) { _sio2_transfer_reset((psio2_transfer_reset)orig[v][n]); }
INIT(0, 23) INIT(0, 24) INIT(0, 46) INIT(0, 47) INIT(0, 48) XFER(0, 25) XFER(0, 49) RESET(0, 26) RESET(0, 50)
INIT(1, 23) INIT(1, 24) INIT(1, 46) INIT(1, 47) INIT(1, 48) INIT(1, 49) INIT(1, 50)
XFER(1, 25) XFER(1, 51) RESET(1, 26) RESET(1, 52)

struct hook_entry
{
    unsigned int nr;
    void *func;
};

static const struct hook_entry hooks_v1[] = {
    {23, init_0_23}, {24, init_0_24}, {25, xfer_0_25}, {26, reset_0_26}, {46, init_0_46},
    {47, init_0_47}, {48, init_0_48}, {49, xfer_0_49}, {50, reset_0_50}, {0, NULL}};
static const struct hook_entry hooks_v2[] = {
    {23, init_1_23}, {24, init_1_24}, {25, xfer_1_25}, {26, reset_1_26}, {46, init_1_46}, {47, init_1_47},
    {48, init_1_48}, {49, init_1_49}, {50, init_1_50}, {51, xfer_1_51}, {52, reset_1_52}, {0, NULL}};

static int is_sio2man(const iop_library_t *lib)
{
    static const char name[8] = "sio2man";
    return memcmp(lib->name, name, 8) == 0;
}

static void _sio2man_unhook(int v)
{
    const struct hook_entry *h;
    iop_library_t *lib = hooked_lib[v];

    if (lib == NULL)
        return;

    for (h = v ? hooks_v2 : hooks_v1; h->func != NULL; h++)
        ioplib_hookExportEntry(lib, h->nr, orig[v][h->nr]);
    ioplib_relinkExports(lib);
    hooked_lib[v] = NULL;
}

static void _sio2man_hook(iop_library_t *lib)
{
    const struct hook_entry *h;
    unsigned int major = lib->version >> 8;
    int v;

    // Only the newer sio2man libraries (with reset functions) are supported
    if (lib->version <= IRX_VER(1, 1) || major < 1 || major > 2) {
        M_DEBUG("ERROR: sio2man version 0x%x not supported\n", lib->version);
        return;
    }
    v = major - 1;
    if (hooked_lib[v] != NULL) {
        if (hooked_lib[v] != lib) {
            M_DEBUG("Warning: trying to hook sio2man version 0x%x\n", lib->version);
            M_DEBUG("         while version 0x%x already hooked\n", hooked_lib[v]->version);
        }
        return;
    }

    M_DEBUG("Installing sio2man hooks for version 0x%x\n", lib->version);

    // Lock sio2 to prevent race conditions with MC/PAD libraries
    orig[v][23] = ioplib_hookExportEntry(lib, 23, v ? (void *)init_1_23 : (void *)init_0_23);
    ((psio2_transfer_init)orig[v][23])();

    for (h = v ? hooks_v2 : hooks_v1; h->func != NULL; h++)
        if (h->nr != 23)
            orig[v][h->nr] = ioplib_hookExportEntry(lib, h->nr, h->func);

    // Unlock sio2
    ((psio2_transfer_reset)orig[v][26])();

    hooked_lib[v] = lib;
}

int (*pRegisterLibraryEntries)(iop_library_t *lib);
static int hookRegisterLibraryEntries(iop_library_t *lib)
{
    int rv;

    M_DEBUG("RegisterLibraryEntries: %s 0x%x\n", lib->name, lib->version);

    // Hooked before it is registered (modules that import it link to the
    // hooks), and unhooked again when it is refused (a duplicate)
    if (!is_sio2man(lib))
        return pRegisterLibraryEntries(lib);

    _sio2man_hook(lib);
    rv = pRegisterLibraryEntries(lib);
    if (rv != 0) {
        int v = (lib->version >> 8) - 1;
        if (v >= 0 && v <= 1 && hooked_lib[v] == lib)
            _sio2man_unhook(v);
    }

    return rv;
}

int sio2man_hook_init()
{
    iop_sema_t sema;
    iop_library_t *lib;

    M_DEBUG("%s\n", __FUNCTION__);

    // Create semaphore for locking sio2man exclusively
    sema.attr    = 1;
    sema.initial = 1;
    sema.max     = 1;
    sema.option  = 0;
    lock_sema    = CreateSema(&sema);
    lock_sema2   = CreateSema(&sema);

    // Hook into 'loadcore' so we know when sio2man is loaded in the future
    lib = ioplib_getByName("loadcore");
    if (lib == NULL) {
        DeleteSema(lock_sema);
        DeleteSema(lock_sema2);
        return -1;
    }
    pRegisterLibraryEntries = ioplib_hookExportEntry(lib, 6, hookRegisterLibraryEntries);

    // Hook into every 'sio2man' library that is loaded already
    for (lib = GetLoadcoreInternalData()->let_next; lib != NULL; lib = lib->prev) {
        if (is_sio2man(lib)) {
            _sio2man_hook(lib);
            ioplib_relinkExports(lib);
        }
    }

    return 0;
}

void sio2man_hook_deinit()
{
    iop_library_t *lib;

    M_DEBUG("%s\n", __FUNCTION__);

    // Unhook 'sio2man'
    _sio2man_unhook(0);
    _sio2man_unhook(1);

    // Unhook 'loadcore'
    lib = ioplib_getByName("loadcore");
    if (lib != NULL)
        ioplib_hookExportEntry(lib, 6, pRegisterLibraryEntries);

    // Delete locking semaphore
    DeleteSema(lock_sema);
    DeleteSema(lock_sema2);
}

void sio2man_hook_sio2_lock()
{
    // Lock sio2man driver so we can use it exclusively
    WaitSema(lock_sema);
    WaitSema(lock_sema2);
}

void sio2man_hook_sio2_unlock()
{
    // Unlock sio2man driver
    SignalSema(lock_sema2);
    SignalSema(lock_sema);
}
