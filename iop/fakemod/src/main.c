#include <cdvdman.h>
#include <intrman.h>
#include <loadcore.h>
#include <sifcmd.h>
#include <stdio.h>
#include <sysclib.h>
#include <xmodload.h>

#include "../../cdvdman_emu/include/cdvdman_emu.h"
#include "cdvd_modules.h"
#include "fakemod_config.h"
#include "ioplib.h"
#include "elf.h"
#include "mprintf.h"

#define MODNAME "fakemod"
IRX_ID(MODNAME, 1, 1);

struct fakemod_data fmd = {MODULE_SETTINGS_MAGIC};

// MODLOAD's exports pointers
static int (*org_LoadStartModule)(char *modpath, int arg_len, char *args, int *modres);
static int (*org_StartModule)(int id, char *modname, int arg_len, char *args, int *modres);
static int (*org_LoadModuleBuffer)(void *ptr);
static int (*org_StopModule)(int id, int arg_len, char *args, int *modres);
static int (*org_UnloadModule)(int id);
static int (*org_SearchModuleByName)(const char *modname);
static int (*org_ReferModuleStatus)(int mid, ModuleStatus *status);

#if 0 //def DEBUG // Too much text output, enable when needed
//--------------------------------------------------------------
static void print_libs()
{
    ModuleInfo_t *m = GetLoadcoreInternalData()->image_info;
    M_DEBUG("Module list:\n");
    M_DEBUG("  name                   |    start |   text |  data |   bss\n");
    while (m != NULL) {
        M_DEBUG("  %-22s | 0x%6x | %6d | %5d | %5d\n", m->name, m->text_start, m->text_size, m->data_size, m->bss_size);
        m = m->next;
    }
}
#else
static inline void print_libs() {}
#endif

#ifdef DEBUG
//--------------------------------------------------------------
static void print_args(int arg_len, char *args)
{
    // Multiple null terminated strings together
    int args_idx = 0;
    int was_null = 1;

    if (arg_len == 0)
        return;

    M_DEBUG("Module arguments (arg_len=%d):\n", arg_len);

    // Search strings
    while(args_idx < arg_len) {
        if (args[args_idx] == 0) {
            if (was_null == 1) {
                M_DEBUG("- args[%d]=0\n", args_idx);
            }
            was_null = 1;
        }
        else if (was_null == 1) {
            M_DEBUG("- args[%d]='%s'\n", args_idx, &args[args_idx]);
            was_null = 0;
        }
        args_idx++;
    }
}
#else
static inline void print_args(int arg_len, char *args) {}
#endif

//--------------------------------------------------------------
static struct FakeModule *checkFakemodByFile(const char *path, struct FakeModule *fakemod_list)
{
    // check if module is in the list
    while (fakemod_list->fname != NULL) {
        if (strstr(path, fakemod_list->fname)) {
            return fakemod_list;
        }
        fakemod_list++;
    }

    return NULL;
}

//--------------------------------------------------------------
static struct FakeModule *checkFakemodByName(const char *modname, struct FakeModule *fakemod_list)
{
    // check if module is in the list
    while (fakemod_list->fname != NULL) {
        if (strstr(modname, fakemod_list->name)) {
            return fakemod_list;
        }
        fakemod_list++;
    }

    return NULL;
}

//--------------------------------------------------------------
static struct FakeModule *checkFakemodById(int id, struct FakeModule *fakemod_list)
{
    // check if module is in the list
    while (fakemod_list->fname != NULL) {
        if (id == fakemod_list->id) {
            return fakemod_list;
        }
        fakemod_list++;
    }

    return NULL;
}

//--------------------------------------------------------------
// Some games pass arguments whose last string is not terminated within
// arg_len (SOCOM II passes "-o\01\0-n\03" for HDD.IRX: arg_len 9). MODLOAD
// copies only arg_len bytes, so the module reads that string on into
// whatever is on MODLOAD's stack, and what it gets depends on the code that
// ran there before. Such arguments are passed with their terminating zero.
#define ARGS_MAX 256
static inline int args_unterminated(int arg_len, const char *args)
{
    return arg_len > 0 && arg_len < ARGS_MAX && args[arg_len - 1] != '\0';
}

// Separate, so that the buffer is only on the stack when it is needed
static __attribute__((noinline)) int start_terminated(int id, char *name, int arg_len, char *args, int *modres)
{
    char buf[ARGS_MAX];

    memcpy(buf, args, arg_len);
    buf[arg_len] = '\0';
    M_DEBUG("- argument not terminated, passing %d bytes\n", arg_len + 1);
    if (id < 0)
        return org_LoadStartModule(name, arg_len + 1, buf, modres);
    return org_StartModule(id, name, arg_len + 1, buf, modres);
}

//--------------------------------------------------------------
static int Hook_LoadStartModule(char *modpath, int arg_len, char *args, int *modres)
{
    struct FakeModule *mod;

    print_libs();
    M_DEBUG("%s(%s, %d, ...)\n", __FUNCTION__, modpath, arg_len);
    print_args(arg_len, args);

    mod = checkFakemodByFile(modpath, fmd.fake);
    if (mod != NULL) {
        int rv;

        if (mod->returnLoad == 0) {
            // Fake module succesfully started
            *modres = mod->returnStart;
            rv = mod->id;
        }
        else {
            // Fake module load error
            rv = mod->returnLoad;
        }

        M_DEBUG("- FAKING! id=0x%x, rv=%d(0x%x), modres=%d\n", mod->id, rv, rv, *modres);
        return rv;
    }

    if (args_unterminated(arg_len, args))
        return start_terminated(-1, modpath, arg_len, args, modres);
    return org_LoadStartModule(modpath, arg_len, args, modres);
}

//--------------------------------------------------------------
static int Hook_StartModule(int id, char *modname, int arg_len, char *args, int *modres)
{
    struct FakeModule *mod;

    M_DEBUG("%s(0x%x, %s, %d, ...)\n", __FUNCTION__, id, modname, arg_len);
    print_args(arg_len, args);

    mod = checkFakemodById(id, fmd.fake);
    if (mod != NULL) {
        int rv;

        if (mod->returnLoad == 0) {
            // Fake module succesfully started
            *modres = mod->returnStart;
            rv = mod->id;
        }
        else {
            // Fake cannot start a module that is not loaded
            rv = -202; // KE_UNKNOWN_MODULE
        }

        M_DEBUG("- FAKING! id=0x%x, rv=%d(0x%x), modres=%d\n", mod->id, rv, rv, *modres);
        return rv;
    }

    if (args_unterminated(arg_len, args))
        return start_terminated(id, modname, arg_len, args, modres);
    return org_StartModule(id, modname, arg_len, args, modres);
}

//--------------------------------------------------------------
static int Hook_LoadModuleBuffer(void *ptr)
{
    struct FakeModule *mod;
    elf_header_t *eh = (elf_header_t *)ptr;
    elf_pheader_t *eph = (elf_pheader_t *)(ptr + eh->phoff);
    const char *modname = (const char *)ptr + eph->offset + 0x1a;

    print_libs();
    M_DEBUG("%s(0x%x) modname = '%s'\n", __FUNCTION__, ptr, modname);

    mod = checkFakemodByName(modname, fmd.fake);
    if (mod != NULL) {
        int rv;

        if (mod->returnLoad == 0) {
            // Fake module succesfully started
            rv = mod->id;
        }
        else {
            // Fake module load error
            rv = mod->returnLoad;
        }

        M_DEBUG("- FAKING! id=0x%x, rv=%d(0x%x)\n", mod->id, rv, rv);
        return rv;
    }

    return org_LoadModuleBuffer(ptr);
}

//--------------------------------------------------------------
// Capcom's LOADHIGH.IRX loads modules with this, then starts them with StartModule
static int (*org_LoadModuleWithOption)(const char *modpath, const LMWOoption *option);
static int Hook_LoadModuleWithOption(const char *modpath, const LMWOoption *option)
{
    struct FakeModule *mod;

    M_DEBUG("%s(%s, ...)\n", __FUNCTION__, modpath);

    mod = checkFakemodByFile(modpath, fmd.fake);
    if (mod != NULL) {
        int rv = (mod->returnLoad == 0) ? mod->id : mod->returnLoad;
        M_DEBUG("- FAKING! id=0x%x, rv=%d(0x%x)\n", mod->id, rv, rv);
        return rv;
    }

    return org_LoadModuleWithOption(modpath, option);
}

//--------------------------------------------------------------
static int Hook_StopModule(int id, int arg_len, char *args, int *modres)
{
    struct FakeModule *mod;

    M_DEBUG("%s(0x%x, %d, ...)\n", __FUNCTION__, id, arg_len);
    print_args(arg_len, args);

    mod = checkFakemodById(id, fmd.fake);
    if (mod != NULL) {
        M_DEBUG("- FAKING! id=0x%x\n", mod->id);

        if ((mod->prop & FAKE_PROP_UNLOAD) == 0)
            *modres = MODULE_NO_RESIDENT_END;
        else
            org_StopModule(org_SearchModuleByName(mod->name), arg_len, args, modres);

        return mod->id;
    }

    return org_StopModule(id, arg_len, args, modres);
}

//--------------------------------------------------------------
static int Hook_UnloadModule(int id)
{
    struct FakeModule *mod;

    M_DEBUG("%s(0x%x)\n", __FUNCTION__, id);

    mod = checkFakemodById(id, fmd.fake);
    if (mod != NULL) {
        M_DEBUG("- FAKING! id=0x%x\n", mod->id);

        if ((mod->prop & FAKE_PROP_UNLOAD) != 0)
            org_UnloadModule(org_SearchModuleByName(mod->name));

        return mod->id;
    }

    return org_UnloadModule(id);
}

//--------------------------------------------------------------
static int Hook_SearchModuleByName(char *modname)
{
    struct FakeModule *mod;

    M_DEBUG("%s(%s)\n", __FUNCTION__, modname);

    mod = checkFakemodByName(modname, fmd.fake);
    if (mod != NULL) {
        int rv = mod->id;
        if (mod->returnLoad != 0 || mod->returnStart == MODULE_NO_RESIDENT_END)
            rv = -202; // KE_UNKNOWN_MODULE
        M_DEBUG("- FAKING! id=0x%x rv=%d(0x%x)\n", mod->id, rv, rv);
        return rv;
    }

    return org_SearchModuleByName(modname);
}

//--------------------------------------------------------------
// Report the version and sizes of Sony's CDVDMAN and CDVDFSV, not those of
// neutrino's. Capcom's collections compare the sizes, and hang if they differ
static void report_cdvd_module(ModuleStatus *status)
{
    const struct cdvd_modules *cdvd;
    int param = 0, i;

    if (!fmd.cdvd_emu)
        return;

    if (strcmp(status->name, "cdvd_driver") == 0)
        i = CDVD_MODULE_MAN;
    else if (strcmp(status->name, "cdvd_ee_driver") == 0)
        i = CDVD_MODULE_FSV;
    else
        return;

    sceCdSC(CDSC_NEUTRINO_MODULES, &param);
    cdvd = (const struct cdvd_modules *)param;
    if (cdvd->ver != 0)
        status->version = cdvd->ver;
    if (cdvd->size[i].text != 0) {
        status->text_size = cdvd->size[i].text;
        status->data_size = cdvd->size[i].data;
        status->bss_size  = cdvd->size[i].bss;
    }
}

//--------------------------------------------------------------
static int Hook_ReferModuleStatus(int id, ModuleStatus *status)
{
    struct FakeModule *mod;
    int rv;

    //M_DEBUG("%s(0x%x, ...)\n", __FUNCTION__, id);

    mod = checkFakemodById(id, fmd.fake);
    if (mod != NULL && mod->returnLoad == 0) {
        //M_DEBUG("- FAKING! id=0x%x\n", mod->id);
        // Flags, entry, gp, address and sizes: of neutrino's module with this name, if it has one
        rv = org_SearchModuleByName(mod->name);
        if (rv < 0 || org_ReferModuleStatus(rv, status) != 0)
            memset(status, 0, sizeof(ModuleStatus));
        strcpy(status->name, mod->name);
        status->version = mod->version;
        status->id = mod->id;
        report_cdvd_module(status);
        return 0;
    }

    rv = org_ReferModuleStatus(id, status);
    if (rv == 0)
        report_cdvd_module(status);
    return rv;
}

//--------------------------------------------------------------
/*
 * The EE's sceSifInitRpc after an IOP reboot: it sends SIF_CMD_INIT_CMD with
 * opt = 1 and waits until the IOP has set its software register 0. The IOP's
 * SIFCMD does that once, when its sceSifInitRpc starts, and after a reboot by
 * ee_core that went to ee_core. This handler does it again for the game.
 *
 * Only for opt = 1: opt = 0 (the EE's packet buffer) is not sent, because
 * ee_core leaves SIF_SYSREG_SUBADDR set; the EE then sends SIF_CMD_CHANGE_SADDR.
 * SIFCMD's own handler only sets an event flag, which was already set.
 */
#define SIFCMD_SET_SREG 0x80000001
#define SIFCMD_INIT     0x80000002

static void sif_init_cmd_handler(void *packet, void *harg)
{
    static struct
    {
        SifCmdHeader_t header;
        int sreg, value;
    } set_sreg __attribute__((aligned(16)));

    if (((SifCmdHeader_t *)packet)->opt == 0)
        return;

    set_sreg.sreg  = 0; // SIF_SREG_RPCINIT
    set_sreg.value = 1;
    isceSifSendCmd(SIFCMD_SET_SREG, &set_sreg, sizeof(set_sreg), NULL, NULL, 0);
}

//--------------------------------------------------------------
int _start(int argc, char **argv)
{
    int i;

    print_libs();

    // Change string index to string pointers
    M_DEBUG("Fake module list:\n");
    M_DEBUG("         fname | name           | vers. |  rl | rs | prop\n");
    for (i = 0; i < MODULE_SETTINGS_MAX_FAKE_COUNT; i++) {
        struct FakeModule *fm = &fmd.fake[i];

        // Transform file name index to pointer
        if ((unsigned int)fm->fname >= 0x80000000) {
            unsigned int idx = (unsigned int)fm->fname - 0x80000000;
            fm->fname = (char *)&fmd.data[idx];
        }

        // Transform module name index to pointer
        if ((unsigned int)fm->name >= 0x80000000) {
            unsigned int idx = (unsigned int)fm->name - 0x80000000;
            fm->name = (char *)&fmd.data[idx];
        }

        if (fm->fname != NULL) {
            M_DEBUG("  %12s | %-14s | 0x%3x | %3d | %2d | 0x%x\n", fm->fname, fm->name, fm->version, fm->returnLoad, fm->returnStart, fm->prop);
        }
    }

    // ee_core has initialised SIFCMD and SIFRPC: the next one is the game
    int oldstate;
    CpuSuspendIntr(&oldstate);
    sceSifAddCmdHandler(SIFCMD_INIT, sif_init_cmd_handler, NULL);
    CpuResumeIntr(oldstate);

    iop_library_t * lib_modload = ioplib_getByName("modload\0");
    org_LoadStartModule  = ioplib_hookExportEntry(lib_modload,  7, Hook_LoadStartModule);
    org_StartModule      = ioplib_hookExportEntry(lib_modload,  8, Hook_StartModule);
    org_LoadModuleBuffer = ioplib_hookExportEntry(lib_modload, 10, Hook_LoadModuleBuffer);
    // check modload version
    if (lib_modload->version > 0x102) {
        org_ReferModuleStatus  = ioplib_hookExportEntry(lib_modload, 17, Hook_ReferModuleStatus);
        org_LoadModuleWithOption = ioplib_hookExportEntry(lib_modload, 19, Hook_LoadModuleWithOption);
        org_StopModule         = ioplib_hookExportEntry(lib_modload, 20, Hook_StopModule);
        org_UnloadModule       = ioplib_hookExportEntry(lib_modload, 21, Hook_UnloadModule);
        org_SearchModuleByName = ioplib_hookExportEntry(lib_modload, 22, Hook_SearchModuleByName);
    } else {
        struct FakeModule *modlist;
        // Change all REMOVABLE END values to RESIDENT END, if modload is old.
        for (modlist = fmd.fake; modlist->fname != NULL; modlist++) {
            if (modlist->returnStart == MODULE_REMOVABLE_END)
                modlist->returnStart = MODULE_RESIDENT_END;
        }
    }

    ioplib_relinkExports(lib_modload);

    return MODULE_RESIDENT_END;
}
