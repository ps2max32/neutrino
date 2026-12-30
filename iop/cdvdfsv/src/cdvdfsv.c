/*
  Copyright 2009, jimmikaelkael
  Licenced under Academic Free License version 3.0
  Review open-ps2-loader README & LICENSE files for further details.
*/

#include "cdvdfsv-internal.h"

IRX_ID(MODNAME, 2, 2);

typedef struct
{
    int func_ret;
    int cdvdfsv_ver;
    int cdvdman_ver;
    int debug_mode;
} cdvdinit_res_t;

// internal prototypes
static void init_thread(void *args);
static void cdvdfsv_startrpcthreads(void);
static void cdvdfsv_rpc0_th(void *args);
static void cdvdfsv_rpc1_th(void *args);
static void cdvdfsv_rpc2_th(void *args);
static void shutdown_storage(void);
static void *cbrpc_cdinit(int fno, void *buf, int size);
static void *cbrpc_cddiskready(int fno, void *buf, int size);
static void *cbrpc_S596(int fno, void *buf, int size);

u8 *cdvdfsv_buf;
int cdvdfsv_size;
int cdvdfsv_sectors;

static SifRpcDataQueue_t rpc0_DQ;
static SifRpcDataQueue_t rpc1_DQ;
static SifRpcDataQueue_t rpc2_DQ;
static SifRpcServerData_t cdinit_rpcSD, cddiskready_rpcSD, cddiskready2_rpcSD;
static SifRpcServerData_t S596_rpcSD;

static u8 cdinit_rpcbuf[16];
static u8 cddiskready_rpcbuf[16];
static u8 cddiskready2_rpcbuf[16];
static u8 S596_rpcbuf[16];

static int rpc0_thread_id, rpc1_thread_id, rpc2_thread_id, rpc_sd_thread_id;

// The module version of the CDVDFSV neutrino replaces: each IOPRP has the same
// version of CDVDMAN and CDVDFSV. The RPC servers differ per version, see
// lab/CDVDFSV.md.
int fsv_ver;
#define FSV_HAS_S596 ((fsv_ver >= 0x020b) && (fsv_ver <= 0x0214)) // IOPRP 1.65 - 2.24
#define FSV_HAS_S59C (fsv_ver >= 0x0220)                          // IOPRP 2.60 and later

extern struct irx_export_table _exp_cdvdfsv;

//-------------------------------------------------------------------------
iop_library_t *ioplib_getByName(const char *name)
{
    iop_library_t *libptr;
    int i;

    // Get first loaded library
    libptr = GetLoadcoreInternalData()->let_next;
    // Loop through all loaded libraries
    while (libptr != NULL) {
        // Compare library name only
        for (i = 0; i < 8; i++) {
            if (libptr->name[i] != name[i])
                break;
        }

        // Return if match
        if (i == 8)
            return libptr;

        // Next library
        libptr = libptr->prev;
    }

    return NULL;
}

//-------------------------------------------------------------------------
int module_start(int argc, char *argv[])
{
    iop_library_t *lib_modload;
    iop_thread_t thread_param;

    M_DEBUG("%s\n", __FUNCTION__);

    RegisterLibraryEntries(&_exp_cdvdfsv);

    thread_param.attr = TH_C;
    thread_param.option = 0;
    thread_param.thread = &init_thread;
    thread_param.stacksize = 0x1000;
    thread_param.priority = 0x50;

    StartThread(CreateThread(&thread_param), NULL);

    lib_modload = ioplib_getByName("modload\0");
    if (lib_modload != NULL) {
        M_DEBUG("modload 0x%x detected\n", lib_modload->version);
        // Newer modload versions allow modules to be unloaded
        // Let modload know we support unloading
        if (lib_modload->version > 0x102)
            return MODULE_REMOVABLE_END;
    } else {
        M_DEBUG("modload not detected!\n");
    }

    return MODULE_RESIDENT_END;
}

//-------------------------------------------------------------------------
int module_stop(int argc, char *argv[])
{
    M_DEBUG("%s\n", __FUNCTION__);

    DeleteThread(rpc_sd_thread_id);
    if (rpc0_thread_id > 0)
        DeleteThread(rpc0_thread_id);
    DeleteThread(rpc2_thread_id);
    DeleteThread(rpc1_thread_id);
    ReleaseLibraryEntries(&_exp_cdvdfsv);

    return 0;
}

//-------------------------------------------------------------------------
int _start(int argc, char *argv[])
{
    M_DEBUG("%s\n", __FUNCTION__);

    if (argc >= 0)
        return module_start(argc, argv);
    else
        return module_stop(-argc, argv);
}

//-------------------------------------------------------------------------
static void init_thread(void *args)
{
    int cdvdman_intr_ef, dummy = 0;
    u32 stat;

    M_DEBUG("%s\n", __FUNCTION__);

    sceSifInitRpc(0);

    fsv_ver = sceCdSC(CDSC_GET_VERSION, &dummy);
    cdvdfsv_buf = sceGetFsvRbuf2(&cdvdfsv_size);
    cdvdfsv_sectors = cdvdfsv_size / 2048;
    cdvdfsv_startrpcthreads();

    // The IOP interrupt remains available even if a game replaces EE hooks.
    // Give this sleeping thread enough priority to handle the button promptly.
    ChangeThreadPriority(GetThreadId(), 1);
    cdvdman_intr_ef = sceCdSC(CDSC_GET_INTRFLAG, &dummy);
    ClearEventFlag(cdvdman_intr_ef, ~CDVDEF_POWER_OFF);
    WaitEventFlag(cdvdman_intr_ef, CDVDEF_POWER_OFF, WEF_AND, NULL);

    // Acknowledge the interrupt; the actual power-off command comes later.
    CDVDreg_PWOFF = CDL_DATA_END;

    // Stop new disc reads and drain the active request before touching the
    // backing HDD. The DEV9 callback then parks the drive before power is cut.
    sceCdSC(CDSC_NEUTRINO_SHUTDOWN, &dummy);
    shutdown_storage();
    sceCdPowerOff(&stat);

    ExitDeleteThread();
}

//-------------------------------------------------------------------------
static void shutdown_storage(void)
{
    iop_library_t *atad = ioplib_getByName("atad\0\0\0\0");
    iop_library_t *dev9 = ioplib_getByName("dev9\0\0\0\0");

    // ATAD export 17 flushes the drive's write cache. The subsequent DEV9
    // shutdown callback issues ATA STANDBY IMMEDIATE before removing power.
    if (atad != NULL && atad->version >= 0x103 && atad->exports[17] != NULL) {
        int (*flush_cache)(int) = atad->exports[17];
        flush_cache(0);
        flush_cache(1);
    }

    if (dev9 != NULL) {
        if (dev9->version >= 0x10a && dev9->exports[16] != NULL) {
            void (*physical_poweroff)(void) = dev9->exports[16];
            physical_poweroff();
        } else if (dev9->exports[6] != NULL) {
            // Compatibility with an older DEV9 module without export 16.
            void (*shutdown)(void) = dev9->exports[6];
            shutdown();
        }
    }
}

//-------------------------------------------------------------------------
static void cdvdfsv_startrpcthreads(void)
{
    iop_thread_t thread_param;

    M_DEBUG("%s\n", __FUNCTION__);

    thread_param.attr = TH_C;
    thread_param.option = 0xABCD8001;
    thread_param.thread = (void *)cdvdfsv_rpc1_th;
    thread_param.stacksize = 0x1000; // Original: 0x1900. Its operations probably won't need so much space, since its functions will never trigger a callback.
    thread_param.priority = 0x51;

    rpc1_thread_id = CreateThread(&thread_param);
    StartThread(rpc1_thread_id, NULL);

    thread_param.attr = TH_C;
    thread_param.option = 0xABCD8002;
    thread_param.thread = (void *)cdvdfsv_rpc2_th;
    thread_param.stacksize = 0x1900;
    thread_param.priority = 0x51;

    rpc2_thread_id = CreateThread(&thread_param);
    StartThread(rpc2_thread_id, NULL);

    if (!FSV_HAS_S596 && !FSV_HAS_S59C)
        return; // No third RPC thread in this version

    thread_param.attr = TH_C;
    thread_param.option = 0xABCD8000;
    thread_param.thread = (void *)cdvdfsv_rpc0_th;
    thread_param.stacksize = 0x800; // Original: 0x800. Its operations probably won't need so much space, since its functions will never trigger a callback.
    thread_param.priority = 0x51;

    rpc0_thread_id = CreateThread(&thread_param);
    StartThread(rpc0_thread_id, NULL);
}

//-------------------------------------------------------------------------
static void cdvdfsv_rpc0_th(void *args)
{
    M_DEBUG("%s\n", __FUNCTION__);

    sceSifSetRpcQueue(&rpc0_DQ, GetThreadId());

    // A game binds to these to find out if they exist. An extra server is not
    // harmless: libcdvd's sceCdPOffCallback calls 0x80000596, which returns only
    // at power-off or sceCdInit. A second call queued behind it (Top Gear Daredevil
    // does that) makes the SIFCMD of old ROMs link the server to itself, and the next bind
    // to a server that does not exist then never ends.
    if (FSV_HAS_S596)
        sceSifRegisterRpc(&S596_rpcSD, 0x80000596, &cbrpc_S596, S596_rpcbuf, NULL, NULL, &rpc0_DQ);
    if (FSV_HAS_S59C)
        sceSifRegisterRpc(&cddiskready2_rpcSD, 0x8000059c, &cbrpc_cddiskready, cddiskready2_rpcbuf, NULL, NULL, &rpc0_DQ);

    sceSifRpcLoop(&rpc0_DQ);
}

//-------------------------------------------------------------------------
static void cdvdfsv_rpc1_th(void *args)
{
    // Starts cd Init rpc Server
    // Starts cd Disk ready rpc server
    // Starts SCMD rpc server;

    M_DEBUG("%s\n", __FUNCTION__);

    sceSifSetRpcQueue(&rpc1_DQ, GetThreadId());

    sceSifRegisterRpc(&cdinit_rpcSD, 0x80000592, &cbrpc_cdinit, cdinit_rpcbuf, NULL, NULL, &rpc1_DQ);
    cdvdfsv_register_scmd_rpc(&rpc1_DQ);
    sceSifRegisterRpc(&cddiskready_rpcSD, 0x8000059a, &cbrpc_cddiskready, cddiskready_rpcbuf, NULL, NULL, &rpc1_DQ);

    sceSifRpcLoop(&rpc1_DQ);
}

//-------------------------------------------------------------------------
static void cdvdfsv_rpc2_th(void *args)
{
    // Starts NCMD rpc server
    // Starts Search file rpc server

    M_DEBUG("%s\n", __FUNCTION__);

    sceSifSetRpcQueue(&rpc2_DQ, GetThreadId());

    cdvdfsv_register_ncmd_rpc(&rpc2_DQ);
    cdvdfsv_register_searchfile_rpc(&rpc2_DQ);

    sceSifRpcLoop(&rpc2_DQ);
}

//-------------------------------------------------------------------------
static void *cbrpc_cdinit(int fno, void *buf, int size)
{ // CD Init RPC callback
    cdvdinit_res_t *r = (cdvdinit_res_t *)buf;

    M_DEBUG("%s\n", __FUNCTION__);

    r->func_ret = sceCdInit(*(int *)buf);

    // Up to IOPRP 1.60 (0x20a) only the result is returned
    r->cdvdfsv_ver = (fsv_ver >= 0x020b) ? fsv_ver : 0;
    r->cdvdman_ver = (fsv_ver >= 0x020b) ? fsv_ver : 0;
    r->debug_mode  = 0;

    return buf;
}

//-------------------------------------------------------------------------
static void *cbrpc_cddiskready(int fno, void *buf, int size)
{ // CD Disk Ready RPC callback, of both servers (lab/CDVDFSV.md)
    int mode = *(int *)buf;
    int rv;

    if (mode == 0 && fsv_ver < 0x0210 && sceCdDiskReady(1) != SCECdComplete) {
        // Up to IOPRP 2.10 it sees the drive ready between two parts of a read
        // of the EE. Later versions sleep 2 ms first and miss that.
        int dummy;
        WaitEventFlag(sceCdSC(CDSC_GET_INTRFLAG, &dummy), CDVDEF_MAN_UNLOCKED, WEF_AND, NULL);
        rv = SCECdComplete;
    } else {
        rv = sceCdDiskReady(mode);
    }

    M_DEBUG("%s(%d, 0x%x, %d) = %d\n", __FUNCTION__, fno, buf, size, rv);

    *(int *)buf = rv;

    return buf;
}

//--------------------------------------------------------------
static void *cbrpc_S596(int fno, void *buf, int size)
{
    int cdvdman_intr_ef, dummy;

    M_DEBUG("%s(%d, 0x%x, %d)\n", __FUNCTION__, fno, buf, size);

    if (fno == 1) {
        cdvdman_intr_ef = sceCdSC(CDSC_GET_INTRFLAG, &dummy);
        ClearEventFlag(cdvdman_intr_ef, ~CDVDEF_FSV_S596);
        WaitEventFlag(cdvdman_intr_ef, CDVDEF_FSV_S596, WEF_AND, NULL);
    }

    *(int *)buf = 1;
    return buf;
}

//--------------------------------------------------------------
static void sysmemSendEE_do(SifDmaTransfer_t *dmat, int count)
{
    int oldstate, id;

    do {
        CpuSuspendIntr(&oldstate);
        id = sceSifSetDma(dmat, count);
        CpuResumeIntr(oldstate);
        if (id)
            break;
        DelayThread(500);
    } while (!id);

    while (sceSifDmaStat(id) >= 0)
        ;
}

//--------------------------------------------------------------
void sysmemSendEE2(void *src0, void *dst0, int size0, void *src1, void *dst1, int size1)
{
    SifDmaTransfer_t dmat[2];

    M_DEBUG("%s(0x%x, 0x%x, %d, 0x%x, 0x%x, %d)\n", __FUNCTION__, src0, dst0, size0, src1, dst1, size1);

    dmat[0].dest = dst0;
    dmat[0].size = size0;
    dmat[0].src = src0;
    dmat[0].attr = 0;

    dmat[1].dest = dst1;
    dmat[1].size = size1;
    dmat[1].src = src1;
    dmat[1].attr = 0;

    sysmemSendEE_do(dmat, 2);
}

//--------------------------------------------------------------
void sysmemSendEE(void *src0, void *dst0, int size0)
{
    SifDmaTransfer_t dmat;

    M_DEBUG("%s(0x%x, 0x%x, %d)\n", __FUNCTION__, src0, dst0, size0);

    dmat.dest = dst0;
    dmat.size = size0;
    dmat.src = src0;
    dmat.attr = 0;

    sysmemSendEE_do(&dmat, 1);
}

//-------------------------------------------------------------------------
int sceCdChangeThreadPriority(int priority)
{
    M_DEBUG("%s(%d)\n", __FUNCTION__, priority);

    if ((u32)(priority - 9) < 0x73) {
        if (priority == 9)
            priority = 10;

        if (rpc0_thread_id > 0)
            ChangeThreadPriority(rpc0_thread_id, priority);
        ChangeThreadPriority(rpc2_thread_id, priority);
        ChangeThreadPriority(rpc1_thread_id, priority);

        return 0;
    }

    return -403;
}

// in the export table (src/exports.ilb)
int _dummy(void)
{
    return 0;
}
