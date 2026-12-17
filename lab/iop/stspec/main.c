/*
 * STSPEC.IRX: lets the EE drive the IOP stream (the IOP sceCdSt* calls) over
 * SIF RPC, for the conformance tests of lab/STREAMING.md. The EE program runs
 * the test sequences; this module only executes single steps and measures.
 *
 * Results that the EE sends with STSPEC_PRINT are printed here as well, so they
 * also reach the IOP console (or udptty when the lab runs under neutrino).
 */

#include <loadcore.h>
#include <sysclib.h>
#include <cdvdman.h>
#include <intrman.h>
#include <stdio.h>
#include <thbase.h>
#include <sifcmd.h>
#include <sifrpc.h>

#include "../../stspec.h"

#define MODNAME "stspec"
IRX_ID(MODNAME, 1, 1);

// The module's own stream buffer, and the destination of IOP stream reads
static unsigned char g_stbuf[STSPEC_BUF_SECTORS * 2048] __attribute__((aligned(64)));
static unsigned char g_dst[STSPEC_BUF_SECTORS * 2048] __attribute__((aligned(64)));

static SifRpcDataQueue_t g_qd;
static SifRpcServerData_t g_sd;
static unsigned int g_rpcbuf[512 / 4] __attribute__((aligned(64)));

#define CB_MAX STSPEC_MAX_SUMS
static volatile int g_cb_count;
static volatile int g_cb_reasons[CB_MAX];

static void user_cb(int reason)
{
    if (g_cb_count < CB_MAX)
        g_cb_reasons[g_cb_count] = reason;
    g_cb_count++;
}

static unsigned int sector_sum(const void *p)
{
    const unsigned int *w = p;
    unsigned int s = 0;
    int i;

    for (i = 0; i < 512; i++)
        s += w[i];
    return s;
}

static unsigned int usec_since(const iop_sys_clock_t *t0)
{
    iop_sys_clock_t t1;
    u32 sec, usec;
    u64 a, b;

    GetSystemTime(&t1);
    a = ((u64)t0->hi << 32) | t0->lo;
    b = ((u64)t1.hi << 32) | t1.lo;
    b -= a;
    t1.hi = b >> 32;
    t1.lo = b;
    SysClock2USec(&t1, &sec, &usec);
    return sec * 1000000 + usec;
}

static void *rpc_handler(int fno, void *buffer, int length)
{
    stspec_in_t in = *(stspec_in_t *)buffer;
    stspec_out_t *out = buffer;
    sceCdRMode mode = {.trycount = 0, .spindlctrl = SCECdSpinNom, .datapattern = SCECdSecS2048, .pad = 0};
    iop_sys_clock_t t0;
    unsigned int *w;
    u32 err;
    int i, n;

    (void)fno;
    (void)length;

    out->r = 0;
    out->err = 0;
    out->usec = 0;
    out->addr = 0;

    switch (in.cmd) {
        case STSPEC_PRINT:
            in.text[sizeof(in.text) - 1] = 0;
            printf("%s", in.text);
            break;
        case STSPEC_INIT:
            out->r = sceCdStInit(in.a0, in.a1, in.a2 ? (void *)in.a2 : g_stbuf);
            out->addr = in.a2 ? (unsigned int)in.a2 : (unsigned int)g_stbuf;
            break;
        case STSPEC_START:
            out->r = sceCdStStart(in.a0, &mode);
            break;
        case STSPEC_READ:
            n = in.a0 > STSPEC_BUF_SECTORS ? STSPEC_BUF_SECTORS : in.a0;
            err = 0;
            GetSystemTime(&t0);
            out->r = sceCdStRead(n, (u32 *)g_dst, in.a1, &err);
            out->usec = usec_since(&t0);
            out->err = err;
            for (i = 0; i < out->r && i < STSPEC_MAX_SUMS; i++)
                out->sums[i] = sector_sum(g_dst + i * 2048);
            break;
        case STSPEC_STOP:
            GetSystemTime(&t0);
            out->r = sceCdStStop();
            out->usec = usec_since(&t0);
            break;
        case STSPEC_STAT:
            out->r = sceCdStStat();
            break;
        case STSPEC_PAUSE:
            GetSystemTime(&t0);
            out->r = sceCdStPause();
            out->usec = usec_since(&t0);
            break;
        case STSPEC_RESUME:
            out->r = sceCdStResume();
            break;
        case STSPEC_SEEK:
            GetSystemTime(&t0);
            out->r = sceCdStSeek(in.a0);
            out->usec = usec_since(&t0);
            break;
        case STSPEC_SEEKF:
            out->r = sceCdStSeekF(in.a0);
            break;
        case STSPEC_FILL:
            w = in.a0 ? (unsigned int *)in.a0 : (unsigned int *)g_stbuf;
            for (i = 0; i < in.a1 / 4; i++)
                w[i] = in.a2;
            out->addr = (unsigned int)w;
            break;
        case STSPEC_CHECK:
            w = in.a0 ? (unsigned int *)in.a0 : (unsigned int *)g_stbuf;
            for (i = 0, n = 0; i < in.a1 / 4; i++)
                if (w[i] != (unsigned int)in.a2)
                    n++;
            out->r = n;
            out->addr = (unsigned int)w;
            break;
        case STSPEC_CB_RESET:
            g_cb_count = 0;
            out->r = sceCdCallback(user_cb) != NULL;
            break;
        case STSPEC_CB_GET:
            out->r = g_cb_count;
            for (i = 0; i < g_cb_count && i < CB_MAX; i++)
                out->sums[i] = g_cb_reasons[i];
            break;
        case STSPEC_DELAY:
            DelayThread(in.a0);
            break;
        case STSPEC_EXPORTS: {
            iop_library_t lib;
            void **tab;
            int n = 0;

            memset(&lib, 0, sizeof(lib));
            memcpy(lib.name, "cdvdman\0", 8);
            lib.version = 0x101;
            tab = QueryLibraryEntryTable(&lib);
            if (tab != NULL)
                while (tab[n] != NULL)
                    n++;
            out->r = n;
            out->err = tab != NULL;
            break;
        }
        case STSPEC_STATE:
            out->sums[0] = sceCdSync(1);
            out->sums[1] = sceCdDiskReady(1);
            out->r = sceCdStatus();
            out->sums[2] = in.a0 ? sceCdSync(17) : -1;
            break;
        case STSPEC_READ_ASYNC:
            n = in.a1 > STSPEC_BUF_SECTORS ? STSPEC_BUF_SECTORS : in.a1;
            out->r = sceCdRead(in.a0, n, g_dst, &mode);
            break;
        case STSPEC_READ_PLAIN:
            n = in.a1 > STSPEC_BUF_SECTORS ? STSPEC_BUF_SECTORS : in.a1;
            out->r = sceCdRead(in.a0, n, g_dst, &mode);
            if (out->r)
                sceCdSync(0);
            out->err = sceCdGetError();
            for (i = 0; out->r && i < n && i < STSPEC_MAX_SUMS; i++)
                out->sums[i] = sector_sum(g_dst + i * 2048);
            break;
    }

    return buffer;
}

static void rpc_thread(void *arg)
{
    (void)arg;

    printf("stspec: thread\n");
    sceSifInitRpc(0);
    sceSifSetRpcQueue(&g_qd, GetThreadId());
    sceSifRegisterRpc(&g_sd, STSPEC_RPC_ID, rpc_handler, g_rpcbuf, NULL, NULL, &g_qd);
    printf("stspec: registered\n");
    sceSifRpcLoop(&g_qd);
}

int _start(int argc, char **argv)
{
    iop_thread_t t;
    int id;

    (void)argc;
    (void)argv;

    t.attr = TH_C;
    t.option = 0;
    t.thread = rpc_thread;
    t.stacksize = 0x1000;
    t.priority = 40;
    id = CreateThread(&t);
    if (id <= 0)
        return MODULE_NO_RESIDENT_END;
    StartThread(id, NULL);

    return MODULE_RESIDENT_END;
}
