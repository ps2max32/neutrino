/*
 * What a game finds of CDVDFSV and SIFRPC after an IOP reboot, per IOPRP
 * version (lab/CDVDFSV.md, "RPC servers per version"). Every result is one line
 * starting with "RPC ", so runs of different versions (and of neutrino) can be
 * compared line by line.
 */

#include <kernel.h>
#include <delaythread.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <debug.h>
#include <stdio.h>
#include <string.h>
#include <loadfile.h>

static SifRpcClientData_t g_cd __attribute__((aligned(64)));
static unsigned int g_buf[16] __attribute__((aligned(64)));

// Bind as libcdvd does: some tries, the server may still be starting
static int bind_client(SifRpcClientData_t *cd, unsigned int id)
{
    for (int tries = 0; tries < 10; tries++) {
        memset(cd, 0, sizeof(*cd));
        if (SifBindRpc(cd, id, 0) >= 0 && cd->server != NULL)
            return 1;
        DelayThread(2000);
    }
    return 0;
}

static int bind(unsigned int id)
{
    return bind_client(&g_cd, id);
}

void section_rpc_spec(void)
{
    // Set by the IOP when sceSifInitRpc did its handshake after the reboot
    _print("RPC sreg0=%d\n", sceSifGetSreg(0));

    _print("RPC servers=");
    for (unsigned int id = 0x80000590; id < 0x800005a0; id++)
        if (bind(id))
            _print(" %03x", id & 0xfff);
    _print("\n");

    // CD init: result, CDVDFSV's version, CDVDMAN's version, debug mode
    if (bind(0x80000592)) {
        memset(g_buf, 0xee, sizeof(g_buf));
        g_buf[0] = 0; // SCECdINIT
        if (SifCallRpc(&g_cd, 0, 0, g_buf, 4, g_buf, 16, NULL, NULL) >= 0)
            _print("RPC cdinit=%x fsv=%x man=%x debug=%x\n", g_buf[0], g_buf[1], g_buf[2], g_buf[3]);
    }
}

//--------------------------------------------------------------
// sceCdDiskReady, as the EE library sends it: the mode in 4 bytes, to 0x8000059a
// or (libcdvd 2.6 and later) 0x8000059c. Called while a read is busy and while
// the drive is idle: "mode:result while reading/when it came back/result when idle".
// "wait" = it came back only when the read was done.
#define READY_SECTORS 128
static unsigned char g_rdbuf[READY_SECTORS * 2048] __attribute__((aligned(64)));

static SifRpcClientData_t g_rd __attribute__((aligned(64)));
static unsigned int g_rdarg[16] __attribute__((aligned(64)));
static unsigned int g_rdres[16] __attribute__((aligned(64)));
static unsigned char g_rdintr[256] __attribute__((aligned(64)));
static unsigned int g_rdpos[16] __attribute__((aligned(64)));

static int read_start_to(u32 lsn, int sectors, void *dst);
static int g_pattern; // sectors of 2048, 2328 or 2340 bytes

// The read as sceCdRead sends it, without waiting. Not with sceCdRead itself:
// that does not start a read while libcdvd finds the drive not ready.
static int read_start(u32 lsn)
{
    return read_start_to(lsn, READY_SECTORS, g_rdbuf);
}

static int read_start_to(u32 lsn, int sectors, void *dst)
{
    g_rdarg[0] = lsn;
    g_rdarg[1] = sectors;
    g_rdarg[2] = (unsigned int)dst;
    g_rdarg[3] = g_pattern << 16; // trycount, spindlctrl, datapattern
    g_rdarg[4] = (unsigned int)g_rdintr;
    g_rdarg[5] = (unsigned int)g_rdpos;
    SifWriteBackDCache(g_rdbuf, sizeof(g_rdbuf));
    SifWriteBackDCache(g_rdintr, sizeof(g_rdintr));
    SifWriteBackDCache(g_rdpos, sizeof(g_rdpos));
    return SifCallRpc(&g_rd, 1, SIF_RPC_M_NOWAIT, g_rdarg, 24, g_rdres, 4, NULL, NULL) >= 0;
}

static void read_wait(void)
{
    while (SifCheckStatRpc(&g_rd))
        DelayThread(1000);
}

// 0 when the read does not end within the time: some real modules stop for good
static int read_wait_max(int ms)
{
    while (SifCheckStatRpc(&g_rd)) {
        if (ms-- == 0)
            return 0;
        DelayThread(1000);
    }
    return 1;
}

static void read_wait_fast(void)
{
    while (SifCheckStatRpc(&g_rd))
        DelayThread(50);
}

static inline unsigned int cop0_count(void)
{
    unsigned int c;
    __asm__ volatile("mfc0 %0, $9" : "=r"(c));
    return c;
}

static int ready(unsigned int fno, int mode)
{
    memset(g_buf, 0, sizeof(g_buf));
    g_buf[0] = mode;
    if (SifCallRpc(&g_cd, fno, 0, g_buf, 4, g_buf, 4, NULL, NULL) < 0)
        return -1;
    return g_buf[0];
}

// What a read to an unaligned buffer leaves for the EE library to copy: the
// record at eeaddr1 (lengths, addresses and the bytes before and after the
// aligned part), its size, and whether all bytes are right.
#define FRAG_SECTORS 3
static unsigned char g_fragref[FRAG_SECTORS * 2048] __attribute__((aligned(64)));

static int find(const unsigned char *hay, int size, const unsigned char *needle, int n)
{
    for (int i = 16; n > 0 && i + n <= size; i++)
        if (memcmp(hay + i, needle, n) == 0)
            return i;
    return -1;
}

static void frag_spec(u32 lsn)
{
    static const int offs[] = {0, 4, 16, 60};
    unsigned char *un = (unsigned char *)((u32)g_rdbuf | 0x20000000);
    unsigned char *rec = (unsigned char *)((u32)g_rdintr | 0x20000000);
    unsigned int *w = (unsigned int *)rec;

    read_start_to(lsn, FRAG_SECTORS, g_rdbuf);
    read_wait();
    memcpy(g_fragref, un, sizeof(g_fragref));

    for (int o = 0; o < 4; o++) {
        int size = sizeof(g_rdintr), bytes = FRAG_SECTORS * 2048;

        SifWriteBackDCache(g_rdintr, sizeof(g_rdintr));
        SifWriteBackDCache(g_rdbuf, sizeof(g_rdbuf));
        memset(rec, 0xee, sizeof(g_rdintr));
        memset(un, 0xee, bytes + 128);
        read_start_to(lsn, FRAG_SECTORS, g_rdbuf + offs[o]);
        read_wait();

        while (size > 0 && rec[size - 1] == 0xee)
            size--;
        int b1 = w[0], b2 = w[1], ok = b1 >= 0 && b1 <= 64 && b2 >= 0 && b2 <= 64;
        int p1 = ok ? find(rec, sizeof(g_rdintr), g_fragref, b1) : -1;
        int p2 = ok ? find(rec, sizeof(g_rdintr), g_fragref + bytes - b2, b2) : -1;
        int mid = ok && memcmp(un + offs[o] + b1, g_fragref + b1, bytes - b1 - b2) == 0;
        // In parts: _print takes few arguments
        _print("RPC frag +%d: b1=%d b2=%d", offs[o], b1, b2);
        _print(" dst=%d,%d", (int)((w[2] & 0x1fffffff) - (u32)g_rdbuf), (int)((w[3] & 0x1fffffff) - (u32)g_rdbuf));
        _print(" at=%d,%d size=%d middle=%d\n", p1, p2, size, mid);
    }
}

// A read of the last sectors of the disc: the sector more that a read to an
// unaligned buffer takes is not there. sceCdGetError (S command 4) after each.
static void end_spec(void)
{
    static const int offs[] = {0, 16, 60};
    u32 last;

    read_start_to(16, 1, g_rdbuf);
    read_wait();
    last = *(volatile u32 *)(((u32)g_rdbuf | 0x20000000) + 80) - 1; // volume size
    if (!bind(0x80000593))
        return;
    _print("RPC end");
    for (int n = 1; n <= 2; n++) {
        for (int o = 0; o < 3; o++) {
            read_start_to(last + 1 - n, n, g_rdbuf + offs[o]);
            read_wait();
            g_buf[0] = 0;
            SifCallRpc(&g_cd, 4, 0, g_buf, 4, g_buf, 4, NULL, NULL);
            _print(" %d+%d:%x", n, offs[o], g_buf[0]);
        }
    }
    _print("\n");
}

// The reads that one read of the EE becomes: "lsn+sectors" from the first one
static void trace_spec(u32 lsn)
{
    static const int offs[] = {0, 4, 16};
    static const int sizes[] = {1, 2, 3, 16, 17, 40};
    static SifRpcClientData_t tr __attribute__((aligned(64)));
    static unsigned int log[64] __attribute__((aligned(64)));

    if (SifLoadModule("cdrom0:\\RDTRACE.IRX;1", 0, NULL) < 0 || !bind_client(&tr, 0x4C414254)) {
        _print("RPC reads: no RDTRACE.IRX\n");
        return;
    }
    for (int o = 0; o < 3; o++) {
        _print("RPC reads +%d:", offs[o]);
        for (int n = 0; n < 6; n++) {
            SifCallRpc(&tr, 0, 0, log, 4, log, 256, NULL, NULL);
            read_start_to(lsn, sizes[n], g_rdbuf + offs[o]);
            read_wait();
            SifCallRpc(&tr, 0, 0, log, 4, log, 256, NULL, NULL);
            _print(" %d=", sizes[n]);
            for (unsigned int i = 0; i < log[0] && i < 31; i++)
                _print("%s%d+%d", i ? "," : "", (int)(log[1 + 2 * i] - lsn), (int)log[2 + 2 * i]);
        }
        _print("\n");
    }
}

// The data of long reads, put together as the EE library does, against the same
// read to an aligned buffer; per sector format a sum, the same in all versions
static void data_spec(u32 lsn, int from, int to)
{
    static const int offs[] = {4, 16, 36, 60};
    static const int sizes[] = {1, 2, 7, 8, 9, 15, 16, 17, 18, 40};
    static const int bytes[] = {2048, 2328, 2340};
    static unsigned char ref[41 * 2340] __attribute__((aligned(64)));
    unsigned char *un = (unsigned char *)((u32)g_rdbuf | 0x20000000);
    unsigned char *rec = (unsigned char *)((u32)g_rdintr | 0x20000000);
    unsigned int *w = (unsigned int *)rec;

    for (int p = from; p <= to; p++) {
        unsigned int sum = 0;
        int bad = 0;

        g_pattern = p;
        for (int n = 0; n < 10; n++) {
            int size = sizes[n] * bytes[p];

            for (int o = -1; o < 4; o++) {
                unsigned char *dst = un + (o < 0 ? 0 : offs[o]);

                SifWriteBackDCache(g_rdintr, sizeof(g_rdintr));
                SifWriteBackDCache(g_rdbuf, sizeof(g_rdbuf));
                memset(un, 0xee, size + 256);
                memset(rec, 0xee, sizeof(g_rdintr));
                read_start_to(lsn, sizes[n], g_rdbuf + (o < 0 ? 0 : offs[o]));
                if (!read_wait_max(3000)) {
                    _print("RPC data %d: hangs at %d+%d\n", bytes[p], sizes[n], o < 0 ? 0 : offs[o]);
                    g_pattern = 0;
                    return;
                }
                // Where the bytes after the aligned part are: the record of the
                // oldest versions is smaller
                int b1 = w[0], b2 = w[1], at2 = (b1 + b2 <= 16 && (((u32)dst + b1) & 63) != 0) || rec[48] == 0xee ? 32 : 80;
                if (b1 < 0 || b1 > 64 || b2 < 0 || b2 > 64) {
                    bad++;
                    continue;
                }
                memcpy(dst, rec + 16, b1);
                memcpy(dst + size - b2, rec + at2, b2);
                if (o < 0) {
                    memcpy(ref, dst, size);
                    if (n == 1) { // the second sector: before, in and after its 2048 bytes
                        u32 h[12];
                        memcpy(h, ref + bytes[p], 16);
                        memcpy(h + 4, ref + bytes[p] + 2048, 32);
                        _print("RPC dataw %d: %08x %08x %08x %08x\n", bytes[p], h[0], h[1], h[2], h[3]);
                        _print("RPC datax %d: %08x %08x %08x %08x\n", bytes[p], h[4], h[5], h[6], h[7]);
                    }
                    for (int i = 0; i < size; i++)
                        sum = sum * 31 + ref[i];
                } else if (memcmp(ref, dst, size) != 0)
                    bad++;
            }
        }
        _print("RPC data %d: bad=%d sum=%x\n", bytes[p], bad, sum);
    }
    g_pattern = 0;
}

void section_ready_spec(u32 lsn)
{
    static const unsigned int servers[] = {0x8000059a, 0x8000059c};
    static const int modes[] = {0, 1, 2, 8, -1};

    if (!bind_client(&g_rd, 0x80000595))
        return;

    for (unsigned int s = 0; s < 2; s++) {
        if (!bind(servers[s]))
            continue;
        _print("RPC ready %03x", servers[s] & 0xfff);
        for (unsigned int m = 0; m < 5; m++) {
            int r, busy;

            if (!read_start(lsn)) {
                _print(" read failed");
                continue;
            }
            DelayThread(5000);
            r    = ready(0, modes[m]);
            busy = SifCheckStatRpc(&g_rd);
            read_wait();
            DelayThread(2000);
            _print(" %d:%x/%s/%x", modes[m], r, busy ? "now" : "wait", ready(0, modes[m]));
        }
        _print("\n");
    }

    frag_spec(lsn);
    data_spec(lsn, 0, 1);
    end_spec();

    // Reads in sequence, to an aligned buffer and to others. A version that reads
    // a sector more than asked for has to go back one for the next read.
    static const int offs[] = {0, 16, 60};
    static const int sizes[] = {1, 20, 40};
    _print("RPC seq");
    for (int n = 0; n < 3; n++) {
        for (int o = 0; o < 3; o++) {
            unsigned int t0;
            int reads = 120 / sizes[n];

            read_start_to(lsn, 1, g_rdbuf);
            read_wait_fast();
            t0 = cop0_count();
            for (int i = 0; i < reads; i++) {
                read_start_to(lsn + 1 + i * sizes[n], sizes[n], g_rdbuf + offs[o]);
                read_wait_fast();
            }
            _print(" %d+%d:%dus", sizes[n], offs[o], (cop0_count() - t0) / 295 / reads);
        }
    }
    _print("\n");

    // The N command only while idle: its server is the one that reads
    if (bind(0x80000595))
        _print("RPC ready 595 0:%x 1:%x\n", ready(0xe, 0), ready(0xe, 1));

    // Last: the modules of 2.60 to 2.71 hang here (in PCSX2)
    data_spec(lsn, 2, 2);

    trace_spec(lsn);
}
