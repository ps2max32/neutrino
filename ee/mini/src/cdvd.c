// Part of neutrino: the EE side without an SDK. See README.md.
// The client of the IOP's cdvdfsv, as ps2sdk's libcdvd (Academic Free License
// version 2.0): only sceCdInit and sceCdApplySCmd (the loader's switch of a
// PSX DVR to PS2 mode). One call at a time: neutrino has one thread.
#include <iopcontrol.h>
#include <kernel.h>
#include <libcdvd.h>
#include <sifdma.h>
#include <sifrpc.h>
#include <string.h>

#define CD_SERVER_INIT 0x80000592
#define CD_SERVER_SCMD 0x80000593
#define CD_SCMD_SCMD   0x0B

static SifRpcClientData_t cd_init, cd_scmd;
static int bound_reboot = -1; // _iop_reboot_count when the clients were bound

static union
{
    s32 mode;
    struct
    {
        u16 cmdNum;
        u16 inBuffSize;
        u8 inBuff[16];
    } scmd;
} send ALIGNED(64);
static u32 recv[16] ALIGNED(64);

static void bind(SifRpcClientData_t *cd, u32 sid)
{
    if (bound_reboot != _iop_reboot_count) {
        bound_reboot = _iop_reboot_count;
        cd_init.server = NULL;
        cd_scmd.server = NULL;
    }
    if (cd->server != NULL)
        return;
    SifInitRpc(0);
    while (SifBindRpc(cd, sid, 0) < 0 || cd->server == NULL)
        nopdelay();
}

int sceCdInit(int mode)
{
    bind(&cd_init, CD_SERVER_INIT);
    send.mode = mode;
    SifWriteBackDCache(recv, sizeof(recv));
    if (SifCallRpc(&cd_init, 0, 0, &send, sizeof(send.mode), recv, 16, NULL, NULL) < 0)
        return 0;
    if (mode == SCECdEXIT) {
        cd_init.server = NULL;
        cd_scmd.server = NULL;
    }
    return 1;
}

int sceCdApplySCmd(u8 cmdNum, const void *inBuff, u16 inBuffSize, void *outBuff)
{
    if (inBuffSize > sizeof(send.scmd.inBuff))
        return 0;
    bind(&cd_scmd, CD_SERVER_SCMD);
    send.scmd.cmdNum     = cmdNum;
    send.scmd.inBuffSize = inBuffSize;
    memset(send.scmd.inBuff, 0, sizeof(send.scmd.inBuff));
    if (inBuff)
        memcpy(send.scmd.inBuff, inBuff, inBuffSize);
    SifWriteBackDCache(recv, sizeof(recv));
    if (SifCallRpc(&cd_scmd, CD_SCMD_SCMD, 0, &send, sizeof(send.scmd), recv, 16, NULL, NULL) < 0)
        return 0;
    if (outBuff)
        memcpy(outBuff, UNCACHED_SEG(recv), 16);
    return 1;
}
