/*
 * RDTRACE.IRX: records the reads that CDVDFSV asks of CDVDMAN, so that what
 * one read of the EE becomes on the drive can be compared between versions and
 * with neutrino (lab/CDVDFSV.md, "EE reads to unaligned buffers").
 *
 * It replaces the linked import stubs ("j function; li $0, ordinal") of the
 * read functions in all loaded modules. RPC RDTRACE_ID returns the record and
 * clears it: count, then lsn and sectors of each read.
 */

#include <loadcore.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <stdio.h>
#include <thbase.h>

IRX_ID("rdtrace", 1, 1);

#define RDTRACE_ID 0x4C414254 // "LABT"
#define MAX_READS  31

typedef int (*read_t)(int lsn, int sectors, int a2, int a3, int a4, int a5);

static volatile unsigned int g_log[1 + 2 * MAX_READS];
static read_t g_orig[3];

static void record(int lsn, int sectors)
{
    unsigned int n = g_log[0];
    if (n < MAX_READS) {
        g_log[1 + 2 * n] = lsn;
        g_log[2 + 2 * n] = sectors;
    }
    g_log[0] = n + 1;
}

// All of them take the lsn and the number of sectors first
#define HOOK(n)                                                      \
    static int hook##n(int a0, int a1, int a2, int a3, int a4, int a5) \
    {                                                                \
        record(a0, a1);                                              \
        return g_orig[n](a0, a1, a2, a3, a4, a5);                    \
    }
HOOK(0)
HOOK(1)
HOOK(2)

static const struct
{
    unsigned int ordinal;
    read_t hook;
} g_hooks[3] = {{6, hook0}, {62, hook1}, {114, hook2}}; // sceCdRead, sceCdRead0, sceCdRE

// Only import tables of cdvdman: header of 5 words, the name in words 3 and 4
static int is_cdvdman_stub(const unsigned int *w)
{
    for (int i = 0; i < 200; i += 2, w -= 2) {
        if (w[-2] == 0x64766463 && w[-1] == 0x006e616d) // "cdvdman"
            return 1;
        if ((w[1] & 0xffff0000) != 0x24000000)
            return 0;
    }
    return 0;
}

static int install(void)
{
    int patched = 0;

    for (unsigned int *w = (unsigned int *)0x1000; w < (unsigned int *)0x1ffff0; w++) {
        if ((w[0] >> 26) != 2)
            continue;
        for (int h = 0; h < 3; h++) {
            if (w[1] != (0x24000000 | g_hooks[h].ordinal) || !is_cdvdman_stub(w))
                continue;
            g_orig[h] = (read_t)((w[0] & 0x03ffffff) << 2);
            w[0] = 0x08000000 | ((unsigned int)g_hooks[h].hook >> 2);
            patched++;
        }
    }
    FlushDcache();
    FlushIcache();
    return patched;
}

static SifRpcDataQueue_t g_qd;
static SifRpcServerData_t g_sd;
static unsigned int g_rpcbuf[64] __attribute__((aligned(64)));

static void *rpc_handler(int fno, void *buffer, int length)
{
    unsigned int *out = buffer;

    (void)fno;
    (void)length;
    for (int i = 0; i < 1 + 2 * MAX_READS; i++)
        out[i] = g_log[i];
    g_log[0] = 0;
    return buffer;
}

static void rpc_thread(void *arg)
{
    (void)arg;
    sceSifInitRpc(0);
    sceSifSetRpcQueue(&g_qd, GetThreadId());
    sceSifRegisterRpc(&g_sd, RDTRACE_ID, rpc_handler, g_rpcbuf, NULL, NULL, &g_qd);
    sceSifRpcLoop(&g_qd);
}

int _start(int argc, char **argv)
{
    iop_thread_t t;

    (void)argc;
    (void)argv;
    printf("rdtrace: %d stubs\n", install());

    t.attr = TH_C;
    t.option = 0;
    t.thread = rpc_thread;
    t.stacksize = 0x800;
    t.priority = 40;
    StartThread(CreateThread(&t), NULL);
    return MODULE_RESIDENT_END;
}
