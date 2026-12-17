/*
 * Conformance tests for lab/STREAMING.md.
 *
 * The IOP stream is driven through STSPEC.IRX (SIF RPC), the EE stream through
 * cdvdfsv's stream RPC (ps2sdk's sceCdStream, which sends the request as it is,
 * without the EE library's own stream state). Every result is one line starting
 * with "ST ", printed on the EE and on the IOP, so runs of different IOPRP
 * versions (and of neutrino) can be compared line by line.
 */

#include <kernel.h>
#include <delaythread.h>
#include <sifrpc.h>
#include <iopheap.h>
#include <loadfile.h>
#include <libcdvd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../stspec.h"

// ps2sdk EE libcdvd: the stream RPC as it is (lbn, sectors, buffer, cmd, mode)
extern int sceCdStream(u32 lbn, u32 nsectors, void *buf, int cmd, sceCdRMode *rm);
enum { EST_START = 1, EST_READ, EST_STOP, EST_SEEK, EST_INIT, EST_STAT, EST_PAUSE, EST_RESUME, EST_SEEKF };

#define REF_SECTORS 192

static SifRpcClientData_t g_cd __attribute__((aligned(64)));
static stspec_in_t g_in __attribute__((aligned(64)));
static stspec_out_t g_out __attribute__((aligned(64)));
static unsigned int g_ref[REF_SECTORS];
static unsigned char g_eebuf[64 * 2048] __attribute__((aligned(64)));
static int g_bound;

static stspec_out_t *iop(int cmd, int a0, int a1, int a2)
{
    g_in.cmd = cmd;
    g_in.a0 = a0;
    g_in.a1 = a1;
    g_in.a2 = a2;
    if (SifCallRpc(&g_cd, 0, 0, &g_in, sizeof(g_in), &g_out, sizeof(g_out), NULL, NULL) < 0)
        memset(&g_out, 0, sizeof(g_out));
    return &g_out;
}

static void out(const char *fmt, ...)
{
    char line[112];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    // once bound, the IOP prints it (on the PS2 its TTY is what reaches the host)
    if (!g_bound)
        _print("%s", line);
    else {
        g_in.cmd = STSPEC_PRINT;
        strcpy(g_in.text, line);
        SifCallRpc(&g_cd, 0, 0, &g_in, sizeof(g_in), NULL, 0, NULL, NULL);
    }
}

static unsigned int sector_sum(const void *p)
{
    const unsigned int *w = p;
    unsigned int s = 0;
    for (int i = 0; i < 512; i++)
        s += w[i];
    return s;
}

// Index in the reference of a sector sum, or -1
static int ref_index(unsigned int sum)
{
    for (int i = 0; i < REF_SECTORS; i++)
        if (g_ref[i] == sum)
            return i;
    return -1;
}

// Compare sums with the reference from position pos; returns the mismatches
static int check_sums(const unsigned int *sums, int n, int pos)
{
    int bad = 0;
    for (int i = 0; i < n; i++)
        if (pos + i >= REF_SECTORS || sums[i] != g_ref[pos + i])
            bad++;
    return bad;
}

static void delay_ms(int ms)
{
    iop(STSPEC_DELAY, ms * 1000, 0, 0);
}

static int ee_read(int sectors, int *err, unsigned int *sums)
{
    int r;

    SifWriteBackDCache(g_eebuf, sectors * 2048);
    r = sceCdStream(0, sectors, g_eebuf, EST_READ, NULL);
    *err = (unsigned int)r >> 16;
    r &= 0xFFFF;
    for (int i = 0; i < r; i++)
        sums[i] = sector_sum((void *)((u32)g_eebuf + i * 2048 + 0x20000000));
    return r;
}

static void cb_report(const char *name)
{
    stspec_out_t *o = iop(STSPEC_CB_GET, 0, 0, 0);
    char s[64];
    int n = o->r < 16 ? o->r : 16, p = 0;

    s[0] = 0;
    for (int i = 0; i < n && p < (int)sizeof(s) - 4; i++)
        p += sprintf(s + p, "%d", o->sums[i]);
    out("ST %s cb=%d reasons=%s\n", name, o->r, s);
}

// sceCdSync(1) / sceCdDiskReady(1) / sceCdStatus / sceCdSync(17). The old versions
// take mode 17 for a wait, which never ends during their streams ("w").
static int state(const char *when, int sync17)
{
    stspec_out_t *o = iop(STSPEC_STATE, sync17, 0, 0);
    out("ST state %s=%d/%d/%02x/%c\n", when, o->sums[0], o->sums[1], o->r,
        sync17 ? (char)('0' + o->sums[2]) : 'w');
    return o->sums[2];
}

void section_st_spec(u32 lsn)
{
    stspec_out_t *o;
    int r, err, pos, bad;
    unsigned int sums[64];
    sceCdRMode mode = {0, SCECdSpinNom, SCECdSecS2048, 0};

    int rv = SifLoadModule("cdrom0:\\STSPEC.IRX;1", 0, NULL);
    if (rv < 0) {
        _print("ST load STSPEC.IRX failed %d\n", rv);
        return;
    }
    g_bound = 0;
    memset(&g_cd, 0, sizeof(g_cd));
    for (int tries = 0;; tries++) {
        int b = SifBindRpc(&g_cd, STSPEC_RPC_ID, 0);
        if (b >= 0 && g_cd.server != NULL)
            break;
        if (tries == 200) {
            _print("ST bind failed b=%d\n", b);
            return;
        }
        DelayThread(10000);
    }
    g_bound = 1;
    _print("ST bound\n");

    out("[ST_SPEC]\n");
    o = iop(STSPEC_EXPORTS, 0, 0, 0);
    int slots = o->r;
    out("ST exports cdvdman_slots=%d\n", slots);

    // Reference: plain sceCdRead on the IOP
    for (pos = 0; pos < REF_SECTORS; pos += 64) {
        o = iop(STSPEC_READ_PLAIN, lsn + pos, 64, 0);
        memcpy(&g_ref[pos], o->sums, 64 * 4);
    }

    // T0 the state a game polls: around a read, and during a stream with room in
    // its buffer and with a full one (B=32 K=4)
    state("idle", 1);
    iop(STSPEC_READ_ASYNC, lsn, 64, 0);
    delay_ms(3);
    int polls = state("read", 1);
    delay_ms(300);
    state("read_done", 1);
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    delay_ms(3);
    state("stream_fill", polls);
    delay_ms(300);
    state("stream_full", polls);
    iop(STSPEC_STOP, 0, 0, 0);
    delay_ms(50);
    state("stream_stopped", 1);

    // T1 data: IOP stream, 8 blocking reads of 16 sectors, B=32 K=4
    iop(STSPEC_CB_RESET, 0, 0, 0);
    o = iop(STSPEC_INIT, 32, 4, 0);
    out("ST iop_data init=%d\n", o->r);
    o = iop(STSPEC_START, lsn, 0, 0);
    out("ST iop_data start=%d\n", o->r);
    for (pos = 0, bad = 0; pos < 128;) {
        o = iop(STSPEC_READ, 16, 1, 0);
        int b = check_sums(o->sums, o->r, pos);
        if (b != 0 && bad == 0)
            out("ST iop_data first_bad@%d idx=%d,%d,%d,%d\n", pos, ref_index(o->sums[0]), ref_index(o->sums[1]),
                ref_index(o->sums[2]), ref_index(o->sums[3]));
        bad += b;
        if (o->r <= 0) {
            out("ST iop_data read@%d r=%d err=%d\n", pos, o->r, o->err);
            break;
        }
        pos += o->r;
    }
    out("ST iop_data got=%d bad=%d\n", pos, bad);
    o = iop(STSPEC_STOP, 0, 0, 0);
    out("ST iop_data stop=%d\n", o->r);
    cb_report("iop_data");

    // T2 stat: full buffer, then while reading through the first bank (8 sectors)
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    delay_ms(300);
    int s0 = iop(STSPEC_STAT, 0, 0, 0)->r;
    iop(STSPEC_READ, 1, 1, 0);
    int s1 = iop(STSPEC_STAT, 0, 0, 0)->r;
    iop(STSPEC_READ, 7, 1, 0);
    int s2 = iop(STSPEC_STAT, 0, 0, 0)->r;
    iop(STSPEC_READ, 1, 1, 0);
    int s3 = iop(STSPEC_STAT, 0, 0, 0)->r;
    delay_ms(300);
    int s4 = iop(STSPEC_STAT, 0, 0, 0)->r;
    iop(STSPEC_STOP, 0, 0, 0);
    int s5 = iop(STSPEC_STAT, 0, 0, 0)->r;
    out("ST iop_stat full=%d r1=%d r8=%d r9=%d later=%d stopped=%d\n", s0, s1, s2, s3, s4, s5);

    // T3 non-blocking read (mode 0) right after Start: blocks or not?
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    o = iop(STSPEC_READ, 16, 0, 0);
    out("ST iop_nblk r=%d err=%d usec=%u bad=%d\n", o->r, o->err, o->usec, check_sums(o->sums, o->r, 0));
    iop(STSPEC_STOP, 0, 0, 0);

    // T4 nothing written into the buffer after Stop (stopped during the first fills)
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    delay_ms(2);
    o = iop(STSPEC_STOP, 0, 0, 0);
    unsigned int stop_us = o->usec;
    iop(STSPEC_FILL, 0, 32 * 2048, 0xA5A5A5A5);
    delay_ms(300);
    o = iop(STSPEC_CHECK, 0, 32 * 2048, 0xA5A5A5A5);
    out("ST iop_stopwrite stop_usec=%u changed_words=%d\n", stop_us, o->r);

    // T5 Init during a stream: does it reset the read position?
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    o = iop(STSPEC_READ, 4, 1, 0);
    int i0 = o->r > 0 ? ref_index(o->sums[0]) : -2;
    iop(STSPEC_INIT, 32, 4, 0);
    o = iop(STSPEC_READ, 4, 1, 0);
    int i1 = o->r > 0 ? ref_index(o->sums[0]) : -2;
    out("ST iop_initmid first=%d after_init=%d r=%d err=%d\n", i0, i1, o->r, o->err);
    iop(STSPEC_STOP, 0, 0, 0);

    // T6 Seek and SeekF
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    iop(STSPEC_READ, 8, 1, 0);
    o = iop(STSPEC_SEEK, lsn + 100, 0, 0);
    int seek_r = o->r;
    unsigned int seek_us = o->usec;
    o = iop(STSPEC_READ, 8, 1, 0);
    out("ST iop_seek r=%d usec=%u read=%d bad=%d\n", seek_r, seek_us, o->r, check_sums(o->sums, o->r, 100));
    if (slots <= STSPEC_SLOT_STSEEKF)
        out("ST iop_seekf none\n");
    else {
    o = iop(STSPEC_SEEKF, lsn + 150, 0, 0);
    int seekf_r = o->r;
    int seekf_stat = iop(STSPEC_STAT, 0, 0, 0)->r;
    delay_ms(300);
    o = iop(STSPEC_READ, 8, 1, 0);
    out("ST iop_seekf r=%d stat_now=%d read=%d bad=%d\n", seekf_r, seekf_stat, o->r, check_sums(o->sums, o->r, 150));
    }
    iop(STSPEC_STOP, 0, 0, 0);

    // T7 Pause / Resume: data continues without a gap
    if (slots <= STSPEC_SLOT_STRESUME)
        out("ST iop_pause none\n");
    else {
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    iop(STSPEC_READ, 8, 1, 0);
    o = iop(STSPEC_PAUSE, 0, 0, 0);
    int pause_r = o->r;
    delay_ms(100);
    int pause_stat = iop(STSPEC_STAT, 0, 0, 0)->r;
    int resume_r = iop(STSPEC_RESUME, 0, 0, 0)->r;
    o = iop(STSPEC_READ, 32, 1, 0);
    out("ST iop_pause pause=%d stat=%d resume=%d read=%d bad=%d\n", pause_r, pause_stat, resume_r, o->r, check_sums(o->sums, o->r, 8));
    iop(STSPEC_STOP, 0, 0, 0);
    }

    // T8 EE stream: data, non-blocking reads collected until 64 sectors
    int heap = (int)SifAllocIopHeap(32 * 2048);
    r = sceCdStream(32, 4, (void *)heap, EST_INIT, &mode);
    out("ST ee_data heap=%s init=%d\n", heap ? "ok" : "none", r);
    if (r == 0) {
        // this CDVDFSV has no EE stream (or refuses it): T8 and T9 need it
        sceCdStream(0, 0, NULL, EST_STOP, NULL);
        SifFreeIopHeap((void *)heap);
        out("[/ST_SPEC]\n");
        return;
    }
    r = sceCdStream(lsn + 64, 0, NULL, EST_START, &mode);
    out("ST ee_data start=%d\n", r);
    int calls = 0, zero = 0;
    for (pos = 0, bad = 0; pos < 64 && calls < 2000; calls++) {
        r = ee_read(16, &err, sums);
        if (r == 0) {
            zero++;
            delay_ms(5);
            continue;
        }
        bad += check_sums(sums, r, 64 + pos);
        pos += r;
    }
    out("ST ee_data got=%d bad=%d calls=%d zero=%d\n", pos, bad, calls, zero);
    out("ST ee_data stat=%d\n", sceCdStream(0, 0, NULL, EST_STAT, NULL));
    out("ST ee_data stop=%d\n", sceCdStream(0, 0, NULL, EST_STOP, NULL));
    r = ee_read(16, &err, sums);
    out("ST ee_stopped read=%d err=%d\n", r, err);

    // T9 #145: IOP stream, then EE stream with another buffer, then the IOP
    // stream again without a new Init. The IOP stream must use its own buffer.
    iop(STSPEC_INIT, 32, 4, 0);
    iop(STSPEC_START, lsn, 0, 0);
    o = iop(STSPEC_READ, 16, 1, 0);
    out("ST two_iop1 read=%d bad=%d\n", o->r, check_sums(o->sums, o->r, 0));
    iop(STSPEC_STOP, 0, 0, 0);
    sceCdStream(32, 4, (void *)heap, EST_INIT, &mode);
    sceCdStream(lsn + 64, 0, NULL, EST_START, &mode);
    for (pos = 0, calls = 0; pos < 16 && calls < 2000; calls++) {
        r = ee_read(16 - pos, &err, sums);
        if (r == 0) {
            delay_ms(5);
            continue;
        }
        pos += r;
    }
    sceCdStream(0, 0, NULL, EST_STOP, NULL);
    out("ST two_ee read=%d\n", pos);
    o = iop(STSPEC_FILL, 0, 32 * 2048, 0x5A5A5A5A);
    unsigned int own = o->addr;
    iop(STSPEC_FILL, heap, 32 * 2048, 0x3C3C3C3C);
    iop(STSPEC_START, lsn, 0, 0);
    o = iop(STSPEC_READ, 16, 1, 0);
    out("ST two_iop2 read=%d bad=%d\n", o->r, check_sums(o->sums, o->r, 0));
    iop(STSPEC_STOP, 0, 0, 0);
    int own_changed = iop(STSPEC_CHECK, 0, 32 * 2048, 0x5A5A5A5A)->r;
    int ee_changed = iop(STSPEC_CHECK, heap, 32 * 2048, 0x3C3C3C3C)->r;
    out("ST two_bufs iop_buf_written=%s ee_buf_written=%s\n", own_changed ? "yes" : "no", ee_changed ? "yes" : "no");
    (void)own;
    SifFreeIopHeap((void *)heap);

    out("[/ST_SPEC]\n");
}
