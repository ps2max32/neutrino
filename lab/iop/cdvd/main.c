#include <loadcore.h>
#include <cdvdman.h>
#include <intrman.h>
#include <ioman.h>
#include <stdio.h>
#include <sysmem.h>
#include <thbase.h>
#include <thsemap.h>

#define MODNAME "cdvdtest"
IRX_ID(MODNAME, 1, 1);

//--------------------------------------------------------------
// Test selection — set to 0 to skip a section
//--------------------------------------------------------------
#define IOP_RUN_MEM      0  // QueryTotalFreeMemSize / QueryMaxFreeMemSize
#define IOP_RUN_CALLBACK 0  // sceCdRead / sceCdSearchFile / ioman callback tests
#define IOP_RUN_CB_FUNCS 0  // which sceCd* commands fire the callback (ECS_EXTERNAL, IOP-direct)
#define IOP_RUN_CB_STREAM 0 // does the GENERAL user callback fire during streaming (ECS_STREAMING)
#define IOP_RUN_CC_STREAM 0 // concurrent sceCdRead WHILE streaming: reject/queue? data integrity? callbacks?
#define IOP_RUN_ST_STATUS 1 // status-query return values DURING streaming (sceCdSync/Status/ReadPos/Error)
#define IOP_RUN_SPEED    0  // read throughput: sceCdRead / fioRead / sceCdStRead
#define IOP_RUN_STREAM   0  // parameterized sceCdSt* sweep

// 5-second timeout for sceCdSync(1) polling (IOP sysclock ~36.864 MHz)
#define IOP_SYNC_TIMEOUT_USEC (5 * 1000 * 1000)

//--------------------------------------------------------------
// Classification helpers — compare measured values against the reference table
// collected across all known IOPRP firmware images (RESULTS.md).
// Returns "[OK]"          if the value matches ALL tested IOPRP images.
//         "[matches: …]"  if it matches only a specific firmware subset.
//         "[ERROR]"       if no known IOPRP firmware produces this value.
//--------------------------------------------------------------
static const char *iop_chk_mmode(int v)
{
    if (v == 18) return "[matches: bios,ioprp14-16]";
    if (v == 1)  return "[matches: ioprp165+]";
    return "[ERROR]";
}

static __attribute__((unused)) const char *iop_chk_open(int fd)
{
    if (fd >= 0)   return "[matches: most versions]";
    if (fd == -16) return "[matches: ioprp250,ioprp253,dnas280]";
    if (fd == -1)  return "[matches: ioprp210,ioprp213,ioprp224,ioprp234,ioprp255,ioprp260]";
    return "[ERROR]";
}

static __attribute__((unused)) const char *iop_chk_fio_bytes(int fd, int bytes)
{
    if (fd < 0)        return "[N/A: open failed]";
    if (bytes == 2048) return "[OK]";
    return "[ERROR]";
}

static int iop_cdvd_sync(void)
{
    iop_sys_clock_t start, now, limit;
    USec2SysClock(IOP_SYNC_TIMEOUT_USEC, &limit);
    GetSystemTime(&start);
    while (sceCdSync(1)) {
        GetSystemTime(&now);
        if ((now.lo - start.lo) >= limit.lo) {
            printf("  [SYNC_TIMEOUT]\n");
            sceCdStop();
            DelayThread(100 * 1000); // 100ms for stop to settle
            return -1;
        }
        DelayThread(1000); // 1ms poll
    }
    return 0;
}

// Returns microseconds elapsed since *start (uses lo field; wraps after ~116s)
static u32 __attribute__((unused)) iop_elapsed_usec(const iop_sys_clock_t *start)
{
    iop_sys_clock_t now, diff;
    GetSystemTime(&now);
    diff.lo = now.lo - start->lo;
    diff.hi = now.hi - start->hi - (now.lo < start->lo ? 1 : 0);
    u32 sec = 0, usec = 0;
    SysClock2USec(&diff, &sec, &usec);
    return sec * 1000000 + usec;
}

// Read buffers (max bufmax=128 sectors for streaming test)
#define BUF_SECTORS  (128)
#define BUF_SIZE     (BUF_SECTORS * 2048)
#define STREAM_READS (4)
static unsigned char g_buf[BUF_SIZE]    __attribute__((aligned(64)));
static unsigned char g_buf2[64*2048]    __attribute__((aligned(64)));

// Concurrency-test buffers (g_buf is reused as the streaming ring)
#define CC_STREAM_SECTORS 16
#define CC_NSEC           4
static unsigned char cc_ref[CC_STREAM_SECTORS * 2048] __attribute__((aligned(64)));
static unsigned char cc_got[CC_STREAM_SECTORS * 2048] __attribute__((aligned(64)));
static unsigned char cc_refprobe[2048] __attribute__((aligned(64)));
static unsigned char cc_probe[2048]    __attribute__((aligned(64)));

// memcmp without a sysclib import: 0 if equal, else (first-diff index + 1)
static int __attribute__((unused)) cc_diff(const void *a, const void *b, int n)
{
    const unsigned char *x = a, *y = b;
    for (int i = 0; i < n; i++)
        if (x[i] != y[i])
            return i + 1;
    return 0;
}

// IOP-side callback state
static volatile int g_cb_called;
static volatile int g_cb_reason;
static volatile int g_cb_intr_ctx;    // QueryIntrContext() from inside callback
static volatile int g_cb_thread_id;   // GetThreadId() from inside callback
static volatile int g_cb_sync_inside; // sceCdSync(1) from inside callback
static volatile int g_cb_reenter_ret; // sceCdRead() return value from inside callback

static int g_iop_lsn; // LSN for reentry test, set before read

// Streaming callback state (sceCdSt* API)
#define STREAM_CB_MAX 128
static volatile int g_stream_cb_count;
static volatile int g_stream_reasons[STREAM_CB_MAX];

// Streaming parameter sweep: bufmax x bankmax x sectors-per-read
static const int __attribute__((unused)) k_bufmax[]  = {32};
static const int __attribute__((unused)) k_bankmax[] = {4};
static const int __attribute__((unused)) k_sectors[] = {1, 2, 4, 8, 16, 32, 64};
#define N_BUFMAX  1
#define N_BANKMAX 1
#define N_SECTORS 7
// 1.5 MiB/s pacing: µs to wait after reading one sector (2048 B @ 1572864 B/s ≈ 1302 µs)
#define USEC_PER_SECTOR 1302

#define SPEED_RUNS 3

//--------------------------------------------------------------
static void __attribute__((unused)) iop_stream_callback(int reason)
{
    int i = g_stream_cb_count++;
    if (i < STREAM_CB_MAX)
        g_stream_reasons[i] = reason;
}

//--------------------------------------------------------------
static void __attribute__((unused)) iop_test_callback(int reason)
{
    int read_again = g_cb_called == 0; // First time callback is called during a read

    g_cb_called     = 1;
    g_cb_reason     = reason;
    g_cb_intr_ctx   = QueryIntrContext();
    g_cb_thread_id  = GetThreadId();
    g_cb_sync_inside = sceCdSync(1);

    // Test: can we issue a new read from inside the callback?
    sceCdRMode mode = {
        .trycount    = 0,
        .spindlctrl  = SCECdSpinNom,
        .datapattern = SCECdSecS2048,
        .pad         = 0
    };

    if (read_again) {
        g_cb_reenter_ret = sceCdRead(g_iop_lsn, 1, g_buf2, &mode);
    }
}

//--------------------------------------------------------------
// CB_FUNCS (IOP / ECS_EXTERNAL): which sceCd* commands fire the callback?
//
// This mirrors the EE-side CB_FUNCS test, but here the cdvdman library functions
// are called DIRECTLY from an IOP thread — the same path cdvdfsv uses to drive
// cdvdman, i.e. the neutrino ECS_EXTERNAL source. This is the IOP-side callback
// (cdvdman's own sceCdCallback), which reports the RAW cdvdman reason codes.
//
// MEASURED on PCSX2 against real Sony cdvdman (per IOPRP via UDNL):
//
//   command   callback?  reason     note
//   -------   ---------  ------     ----
//   Read      yes        1
//   GetToc    yes        3 or 7     3 on v1.40-v1.65, 7 (!) on v2.02+  <-- SDK-version split
//   Seek      yes        4
//   Standby   yes        5
//   Stop      yes        6
//   Pause     yes        7
//   Break     yes        8
//
// These match the ps2sdk SCECdvdCallbackReason enum exactly (Read=1..Break=8) and
// are what neutrino's cdvdman_emu already emits via cdvdman_cb_event().
//
// IMPORTANT — the IOP-side codes differ from the EE-side (libcdvd) callback that
// the EE CB_FUNCS test measures (Seek=5/Standby=6/Stop=7/Pause=8, GetToc=no-cb,
// Break=1). The +1 shift and GetToc/Break differences are introduced by cdvdfsv's
// EE callback delivery, NOT by cdvdman. So: cdvdman_emu's IOP-side reasons are
// correct as-is; any EE-visible remapping belongs in cdvdfsv.
//
// expect >=0: exact reason; IOP_CBF_NONE: no callback; IOP_CBF_INFO: observe only
// (used for GetToc, whose reason is firmware-dependent).
//--------------------------------------------------------------
#define IOP_CBF_NONE (-1)
#define IOP_CBF_INFO (-2)
static volatile int g_cbf_called;
static volatile int g_cbf_reason;

static void __attribute__((unused)) iop_cbf_cb(int reason)
{
    g_cbf_called = 1;
    g_cbf_reason = reason;
}

// Wait up to ~250ms for the callback, then drain the command.
static void __attribute__((unused)) iop_cbf_wait(void)
{
    iop_sys_clock_t start, now, lim;
    USec2SysClock(250 * 1000, &lim);
    GetSystemTime(&start);
    while (!g_cbf_called) {
        GetSystemTime(&now);
        if ((now.lo - start.lo) >= lim.lo)
            break;
        DelayThread(1000);
    }
    iop_cdvd_sync();
}

static void __attribute__((unused)) iop_cbf_report(const char *op, int call_ret, int expect_reason)
{
    const char *tag;
    if (expect_reason == IOP_CBF_INFO)
        tag = g_cbf_called ? "[INFO firmware-dependent]" : "[INFO no-cb]";
    else if (expect_reason == IOP_CBF_NONE)
        tag = g_cbf_called ? "[FAIL unexpected-cb]" : "[OK no-cb]";
    else if (!g_cbf_called)
        tag = "[FAIL no-cb]";
    else if (g_cbf_reason == expect_reason)
        tag = "[OK]";
    else
        tag = "[FAIL reason]";
    printf("  %s ret=%d cb=%d reason=%d expect=%d %s\n",
           op, call_ret, g_cbf_called, g_cbf_reason, expect_reason, tag);
}

#define IOP_CBF_PROBE(opname, expect, callexpr) \
    do {                                        \
        g_cbf_called = 0;                       \
        g_cbf_reason = -1;                      \
        int _r = (callexpr);                    \
        iop_cbf_wait();                         \
        iop_cbf_report(opname, _r, expect);     \
    } while (0)

//--------------------------------------------------------------
int _start()
{
    printf("[IOP_TESTS]\n");

#if IOP_RUN_MEM
    printf("[IOP_MEM]\n");
    printf("  total_free: %u\n", QueryTotalFreeMemSize());
    printf("  max_free: %u\n", QueryMaxFreeMemSize());
    printf("[/IOP_MEM]\n");
#endif

    // --- Setup ---
    sceCdRMode mode = {
        .trycount    = 0,
        .spindlctrl  = SCECdSpinNom,
        .datapattern = SCECdSecS2048,
        .pad         = 0
    };
    int init_ret   = sceCdInit(SCECdINIT);
    int disk_type  = sceCdGetDiskType();
    int mmode_ret  = sceCdMmode(SCECdMmodeCd);
    sceCdlFILE fp;
    int search_ret = sceCdSearchFile(&fp, "\\TEST.BIN;1");
    g_iop_lsn = fp.lsn;

    printf("[IOP_SETUP]\n");
    printf("  init_ret: %d %s err: %d\n", init_ret, init_ret == 1 ? "[OK]" : "[ERROR]", sceCdGetError());
    printf("  disk_type: %d mmode_ret: %d %s err: %d\n", disk_type, mmode_ret, iop_chk_mmode(mmode_ret), sceCdGetError());
    printf("  search_ret: %d lsn: %d err: %d\n", search_ret, fp.lsn, sceCdGetError());
    printf("[/IOP_SETUP]\n");

#if IOP_RUN_CB_FUNCS
    // --- Which commands fire the callback (ECS_EXTERNAL, cdvdman called directly) ---
    printf("[IOP_CB_FUNCS_TEST]\n");
    sceCdCallback(iop_cbf_cb);

    // Make sure the drive is spinning before the probes.
    sceCdStandby();
    iop_cdvd_sync();

    // expect = raw cdvdman reason (IOP-side); IOP_CBF_INFO = firmware-dependent
    IOP_CBF_PROBE("Read",    1,            sceCdRead(fp.lsn, 1, g_buf2, &mode));
    IOP_CBF_PROBE("GetToc",  IOP_CBF_INFO, sceCdGetToc(g_buf));  // 3 on v1.40-v1.65, 7 on v2.02+
    IOP_CBF_PROBE("Seek",    4,            sceCdSeek(fp.lsn));
    IOP_CBF_PROBE("Standby", 5,            sceCdStandby());
    IOP_CBF_PROBE("Pause",   7,            sceCdPause());
    IOP_CBF_PROBE("Stop",    6,            sceCdStop());

    // Break: abort an in-flight bulk read. IOP-side cdvdman fires reason 8 (Break).
    sceCdStandby();
    iop_cdvd_sync();
    g_cbf_called = 0;
    g_cbf_reason = -1;
    sceCdRead(fp.lsn, BUF_SECTORS, g_buf, &mode);
    int iop_br = sceCdBreak();
    iop_cbf_wait();
    iop_cbf_report("Break", iop_br, 8);

    // --- Does an INTERNAL operation fire the user callback? ---
    // These map to neutrino's ECS_SEARCHFILE / ECS_IOOPS sources. The question:
    // should cdvdman_emu suppress the callback for them (it does for the non-read
    // commands via `if (source == ECS_EXTERNAL)`, but NOT for reads). Whatever the
    // real cdvdman does here is the reference.
    sceCdStandby();
    iop_cdvd_sync();

    // ECS_SEARCHFILE: sceCdSearchFile does internal dir reads/seeks.
    // cdvdman caches directory/TOC sectors, so a repeat search may hit cache and do
    // NO disc read at all -> no callback for a reason unrelated to "reads don't call
    // back". Probe BOTH and TIME them so we can tell "cache hit, no read" (fast) from
    // "read happened but no callback" (slow):
    //   - warm: \TEST.BIN, whose root-dir sector was already read in setup
    //   - cold: \SUBDIR\TEST.BIN, forcing an as-yet-unread subdirectory sector
    {
        iop_sys_clock_t t0;
        sceCdlFILE fpx;

        g_cbf_called = 0; g_cbf_reason = -1;
        GetSystemTime(&t0);
        int sfw = sceCdSearchFile(&fpx, "\\TEST.BIN;1");
        u32 usw = iop_elapsed_usec(&t0);
        iop_cbf_wait();
        printf("  SearchFile_root(warm)   ret=%d usec=%u cb=%d reason=%d %s\n",
               sfw, usw, g_cbf_called, g_cbf_reason, g_cbf_called ? "[cb fired]" : "[no-cb]");

        g_cbf_called = 0; g_cbf_reason = -1;
        GetSystemTime(&t0);
        int sfc = sceCdSearchFile(&fpx, "\\SUBDIR\\TEST.BIN;1");
        u32 usc = iop_elapsed_usec(&t0);
        iop_cbf_wait();
        printf("  SearchFile_subdir(cold) ret=%d usec=%u cb=%d reason=%d %s\n",
               sfc, usc, g_cbf_called, g_cbf_reason, g_cbf_called ? "[cb fired]" : "[no-cb]");
    }

    // ECS_IOOPS: a cdrom0: file read goes through FILEIO -> cdvdman internal read.
    // Timed too, as a calibration baseline for "a real disc read happened".
    {
        iop_sys_clock_t t0;
        g_cbf_called = 0; g_cbf_reason = -1;
        GetSystemTime(&t0);
        int fd = open("cdrom0:\\TEST.BIN;1", 1 /* O_RDONLY */);
        int rb = -1;
        if (fd >= 0) { rb = read(fd, g_buf, 2048); close(fd); }
        u32 usr = iop_elapsed_usec(&t0);
        iop_cbf_wait();
        printf("  FileRead(cdrom0:) fd=%d bytes=%d usec=%u cb=%d reason=%d %s\n",
               fd, rb, usr, g_cbf_called, g_cbf_reason, g_cbf_called ? "[cb fired]" : "[no-cb]");
    }

    sceCdCallback(NULL);
    sceCdStandby();
    iop_cdvd_sync();
    printf("[/IOP_CB_FUNCS_TEST]\n");
#endif // IOP_RUN_CB_FUNCS

#if IOP_RUN_CB_STREAM
    // Test A: does the GENERAL user callback (sceCdCallback) fire during streaming?
    //
    // neutrino fires user_cb for ECS_STREAMING bank-fill reads (cdvdman_read.c ->
    // event_alarm_cb, unguarded), so a game with a callback registered would get a
    // Read(1) callback per bank-fill while streaming. This checks whether the real
    // Sony cdvdman does the same, or whether streaming bank-fills are silent on the
    // general callback (using only the internal stm0/stm1 path).
    //
    // Reports: total general-callback count during a streaming session + the reasons.
    //   total_cb == 0          -> streaming does NOT fire the general callback
    //                             (neutrino's unconditional user_cb is then WRONG)
    //   total_cb > 0, reason 1 -> it does fire per bank-fill (neutrino matches)
    printf("[IOP_CB_STREAM_TEST]\n");
    {
        int stbufmax = 64, bankmax = 4, nsec = 16;
        int init_ret = sceCdStInit(stbufmax, bankmax, g_buf);

        g_stream_cb_count = 0;
        for (int i = 0; i < STREAM_CB_MAX; i++) g_stream_reasons[i] = -1;
        sceCdCallback(iop_stream_callback);          // GENERAL callback (not stm0/stm1)

        int start_ret = sceCdStStart(fp.lsn, &mode);
        DelayThread(300 * 1000);                      // let several bank-fills happen
        int cb_after_fill = g_stream_cb_count;

        u32 st_err = 0; int reads = 0;
        for (int r = 0; r < 4; r++) {
            int rd = sceCdStRead(nsec, (u32 *)g_buf2, 1, &st_err); // STMBLK
            if (rd <= 0) break;
            reads++;
        }
        DelayThread(100 * 1000);                       // allow refill callbacks

        int stop_ret = sceCdStStop();
        sceCdCallback(NULL);

        int n = g_stream_cb_count; if (n > STREAM_CB_MAX) n = STREAM_CB_MAX;
        printf("  init=%d start=%d stop=%d reads=%d cb_after_fill=%d total_cb=%d %s reasons:",
               init_ret, start_ret, stop_ret, reads, cb_after_fill, g_stream_cb_count,
               g_stream_cb_count ? "[cb fires]" : "[no-cb]");
        for (int i = 0; i < n; i++) printf(" %d", g_stream_reasons[i]);
        printf("\n");
    }
    printf("[/IOP_CB_STREAM_TEST]\n");
#endif // IOP_RUN_CB_STREAM

#if IOP_RUN_CC_STREAM
    // Concurrency reference spec: issue a normal sceCdRead WHILE streaming.
    //
    // MEASURED (v1.40): real cdvdman REJECTS the read (ret 0, never serviced), the
    // stream stays intact (16/16, no corruption), and the rejected read fires NO
    // callback. So normal reads and streaming are mutually exclusive on real hardware.
    //
    // WARNING: this is DISRUPTIVE. Probing a read during streaming makes real cdvdman
    // jam ("Read Time Out 10000msec") and can freeze the emulator. Run one version at
    // a time; a single attempt is used (no retry hammering) to limit the damage.
    printf("[IOP_CC_STREAM_TEST]\n");
    {
        u32 probe_lsn = fp.lsn + 1000;   // a sector far from the streamed region
        u32 st_err = 0;
        int probe_first_ret = -99, probe_diff = -1;
        int got_sectors = 0, i;

        // References, read normally BEFORE streaming starts.
        while (sceCdRead(fp.lsn, CC_STREAM_SECTORS, cc_ref, &mode) == 0) DelayThread(10000);
        iop_cdvd_sync();
        while (sceCdRead(probe_lsn, 1, cc_refprobe, &mode) == 0) DelayThread(10000);
        iop_cdvd_sync();

        // Start streaming from fp.lsn.
        int init_ret  = sceCdStInit(64, 4, g_buf);
        g_stream_cb_count = 0;
        sceCdCallback(iop_stream_callback);
        int start_ret = sceCdStStart(fp.lsn, &mode);
        DelayThread(200 * 1000);          // pre-fill

        for (i = 0; i < CC_STREAM_SECTORS / CC_NSEC; i++) {
            int rd = sceCdStRead(CC_NSEC, (u32 *)&cc_got[got_sectors * 2048], 1, &st_err);
            if (rd > 0)
                got_sectors += rd;

            // On the 2nd chunk, interleave a normal read of a far sector.
            if (i == 1) {
                for (int k = 0; k < 2048; k++) cc_probe[k] = 0xAA;
                int r = sceCdRead(probe_lsn, 1, cc_probe, &mode);   // single attempt
                probe_first_ret = r;
                if (r == 1)         // only sync if the read was actually accepted
                    iop_cdvd_sync();
                probe_diff = cc_diff(cc_probe, cc_refprobe, 2048);
            }
        }

        int stop_ret = sceCdStStop();
        sceCdCallback(NULL);

        int stream_diff = (got_sectors == CC_STREAM_SECTORS)
                              ? cc_diff(cc_got, cc_ref, CC_STREAM_SECTORS * 2048)
                              : -1;

        printf("  init=%d start=%d stop=%d\n", init_ret, start_ret, stop_ret);
        printf("  concurrent_read: first_ret=%d data_diff=%d %s\n",
               probe_first_ret, probe_diff,
               probe_diff == 0 ? "[read OK]" : "[read WRONG/none]");
        printf("  stream: got=%d/%d data_diff=%d %s\n",
               got_sectors, CC_STREAM_SECTORS, stream_diff,
               stream_diff == 0 ? "[stream OK]" : "[STREAM CORRUPT]");
        {
            int n = g_stream_cb_count; if (n > STREAM_CB_MAX) n = STREAM_CB_MAX;
            printf("  cb_count=%d reasons:", g_stream_cb_count);
            for (int j = 0; j < n; j++) printf(" %d", g_stream_reasons[j]);
            printf("\n");
        }
    }
    printf("[/IOP_CC_STREAM_TEST]\n");
#endif // IOP_RUN_CC_STREAM

#if IOP_RUN_ST_STATUS
    // What do the STATUS queries return DURING active streaming? These are read-only
    // (they don't issue a disk command, so they don't jam like sceCdRead does). This
    // gives the reference for what neutrino should return while StStat==1 — neutrino
    // does NOT guard these, so it just returns its internal state, which may not match.
    //   sceCdSync(1)   : 0=idle/complete, 1=busy
    //   sceCdStatus()  : SCECdStat* (Stop=0,Spin=1,Read=2,Pause=4,Seek=8,...)
    //   sceCdGetReadPos: buffer position
    //   sceCdGetError  : last error
    printf("[IOP_ST_STATUS_TEST]\n");
    {
        sceCdStInit(64, 4, g_buf);
        int start_ret = sceCdStStart(fp.lsn, &mode);
        DelayThread(200 * 1000);   // pre-fill, stream actively running

        // Sample while streaming is active (no disk command issued).
        int  s_sync   = sceCdSync(1);
        int  s_status = sceCdStatus();
        u32  s_rpos   = sceCdGetReadPos();
        int  s_err    = sceCdGetError();
        printf("  during_stream: sync(1)=%d status=%d readpos=%u error=%d\n",
               s_sync, s_status, s_rpos, s_err);

        // Keep the stream alive a moment, sample again to see if values are stable.
        u32 e2; sceCdStRead(4, (u32 *)g_buf2, 1, &e2);
        int s_sync2 = sceCdSync(1);
        int s_status2 = sceCdStatus();
        printf("  during_stream2: sync(1)=%d status=%d\n", s_sync2, s_status2);

        sceCdStStop();

        // Sample after stop, for comparison.
        int a_sync   = sceCdSync(1);
        int a_status = sceCdStatus();
        int a_err    = sceCdGetError();
        printf("  after_stop:    sync(1)=%d status=%d error=%d  (start=%d)\n",
               a_sync, a_status, a_err, start_ret);
    }
    printf("[/IOP_ST_STATUS_TEST]\n");
#endif // IOP_RUN_ST_STATUS

#if IOP_RUN_CALLBACK
    // --- Callback test: sceCdRead (ECS_EXTERNAL) ---
    g_cb_called = 0;
    g_cb_reenter_ret = -99;
    sceCdCallback(iop_test_callback);

    int read_ret  = sceCdRead(fp.lsn, BUF_SECTORS, g_buf, &mode);
    int sync_ret  = iop_cdvd_sync();
    int err_sync  = sceCdGetError();

    // If reentry read started, wait for it too
    if (g_cb_reenter_ret == 1) {
        iop_cdvd_sync();
    }

    sceCdCallback(NULL);

    printf("[IOP_CALLBACK_TEST]\n");
    printf("  [sceCdRead] read_ret: %d %s sync_ret: %d err: %d\n",
           read_ret, read_ret == 1 ? "[OK]" : "[ERROR]", sync_ret, err_sync);
    printf("  [sceCdRead] cb_called: %d %s cb_reason: %d %s\n",
           g_cb_called, g_cb_called == 1 ? "[OK]" : "[ERROR]",
           g_cb_reason, g_cb_reason == 1 ? "[OK]" : "[ERROR]");
    printf("  [sceCdRead] cb_intr_ctx: %d %s\n",
           g_cb_intr_ctx, g_cb_intr_ctx == 1 ? "[OK]" : "[ERROR]");
    printf("  [sceCdRead] cb_thread_id: %d %s\n",
           g_cb_thread_id, g_cb_thread_id == -100 ? "[OK]" : "[ERROR]");
    printf("  [sceCdRead] cb_sync_inside: %d %s\n",
           g_cb_sync_inside, g_cb_sync_inside == 0 ? "[OK]" : "[ERROR]");
    printf("  [sceCdRead] cb_reenter_ret: %d %s\n",
           g_cb_reenter_ret, g_cb_reenter_ret == 1 ? "[OK]" : "[ERROR]");

    // --- Callback test: sceCdSearchFile (ECS_SEARCHFILE) ---
    g_cb_called = 0;
    sceCdCallback(iop_test_callback);

    sceCdlFILE fp2;
    int sf_ret = sceCdSearchFile(&fp2, "\\TEST.BIN;1");
    DelayThread(100 * 1000); // 100ms — SearchFile is sync but allow any async cb

    sceCdCallback(NULL);

    printf("  [sceCdSearchFile] sf_ret: %d %s cb_called: %d %s\n",
           sf_ret, sf_ret == 1 ? "[OK]" : sf_ret == 0 ? "[matches: ioprp224,ioprp23]" : "[ERROR]",
           g_cb_called, g_cb_called == 0 ? "[OK]" : "[ERROR]");

    // --- Callback test: sceCdSearchFile in subdirectory (forces extra dir sector read) ---
    g_cb_called = 0;
    sceCdCallback(iop_test_callback);

    sceCdlFILE fp3;
    int sf_sub_ret = sceCdSearchFile(&fp3, "\\SUBDIR\\TEST.BIN;1");
    DelayThread(100 * 1000); // 100ms — allow any async cb

    sceCdCallback(NULL);

    printf("  [sceCdSearchFile_subdir] sf_ret: %d %s cb_called: %d %s\n",
           sf_sub_ret, sf_sub_ret == 1 ? "[OK]" : "[ERROR]",
           g_cb_called, g_cb_called == 0 ? "[OK: no cb]" : "[cb fired!]");

    // --- Callback test: ioman cdrom0: open/read/close (ECS_IOOPS) ---
    g_cb_called = 0;
    sceCdCallback(iop_test_callback);

    int fd = open("cdrom0:\\TEST.BIN;1", 1 /* O_RDONLY */);
    int fio_bytes = -1;
    if (fd >= 0) {
        fio_bytes = read(fd, g_buf, 2048);
        close(fd);
    }
    DelayThread(100 * 1000); // 100ms — allow any async cb

    sceCdCallback(NULL);

    printf("  [ioman_fio] fd: %d %s read_bytes: %d %s cb_called: %d\n",
           fd, iop_chk_open(fd), fio_bytes, iop_chk_fio_bytes(fd, fio_bytes), g_cb_called);
    printf("[/IOP_CALLBACK_TEST]\n");
#endif // IOP_RUN_CALLBACK

#if IOP_RUN_SPEED
    // --- Read speed test: sceCdRead, fioRead (large/small), sceCdStRead ---
    printf("[IOP_READ_SPEED]\n");

    // sceCdRead: SPEED_RUNS bulk reads of BUF_SECTORS sectors
    {
        iop_sys_clock_t t0; GetSystemTime(&t0);
        int ok = 1;
        for (int i = 0; i < SPEED_RUNS && ok; i++) {
            if (sceCdRead(fp.lsn, BUF_SECTORS, g_buf, &mode) != 1) { ok = 0; break; }
            if (iop_cdvd_sync() != 0) { ok = 0; break; }
        }
        u32 elapsed = iop_elapsed_usec(&t0);
        u32 total_bytes = (u32)BUF_SECTORS * 2048 * SPEED_RUNS;
        u32 kibps = elapsed > 0 ? (total_bytes / 1024) * 1000000 / elapsed : 0;
        printf("  [sceCdRead]     ok=%d sectors=%d runs=%d kb=%u usec=%u kibps=%u\n",
               ok, BUF_SECTORS, SPEED_RUNS, total_bytes / 1024, elapsed, kibps);
    }

    // fioRead large: one read() call of BUF_SECTORS sectors per run
    {
        iop_sys_clock_t t0; GetSystemTime(&t0);
        u32 total_bytes = 0;
        for (int i = 0; i < SPEED_RUNS; i++) {
            int rfd = open("cdrom0:\\TEST.BIN;1", 1 /* O_RDONLY */);
            if (rfd >= 0) {
                int n = read(rfd, g_buf, BUF_SECTORS * 2048);
                if (n > 0) total_bytes += (u32)n;
                close(rfd);
            }
        }
        u32 elapsed = iop_elapsed_usec(&t0);
        u32 kibps = elapsed > 0 ? (total_bytes / 1024) * 1000000 / elapsed : 0;
        printf("  [fioRead_large] runs=%d kb=%u usec=%u kibps=%u\n",
               SPEED_RUNS, total_bytes / 1024, elapsed, kibps);
    }

    // fioRead small: 2048-byte reads, BUF_SECTORS iterations in one open
    {
        iop_sys_clock_t t0; GetSystemTime(&t0);
        u32 total_bytes = 0;
        int rfd = open("cdrom0:\\TEST.BIN;1", 1 /* O_RDONLY */);
        if (rfd >= 0) {
            for (int i = 0; i < BUF_SECTORS; i++) {
                int n = read(rfd, g_buf, 2048);
                if (n <= 0) break;
                total_bytes += (u32)n;
            }
            close(rfd);
        }
        u32 elapsed = iop_elapsed_usec(&t0);
        u32 kibps = elapsed > 0 ? (total_bytes / 1024) * 1000000 / elapsed : 0;
        printf("  [fioRead_small] sector_reads=%d kb=%u usec=%u kibps=%u\n",
               BUF_SECTORS, total_bytes / 1024, elapsed, kibps);
    }

    // sceCdStRead: streaming (g_buf as ring buffer, g_buf2 as read dest)
    // 4 banks x 16 sectors = 64 sector ring; one bank per STMBLK read; stream BUF_SECTORS total
    {
        int stbufmax      = 64;          // 4 banks x 16 sectors
        int bankmax       = 4;
        int nsec          = 16;          // one bank per read
        int total_sectors = BUF_SECTORS; // 256KiB
        int init_ret  = sceCdStInit(stbufmax, bankmax, g_buf);
        int start_ret = sceCdStStart(fp.lsn, &mode);
        printf("  [sceCdStRead]   init_ret=%d start_ret=%d\n", init_ret, start_ret);
        if (init_ret != 1 || start_ret != 1) {
            sceCdStStop();
            printf("  [sceCdStRead]   init/start failed, skipping\n");
        } else {
            DelayThread(200 * 1000); // 200ms pre-fill

            u32 target_bytes = (u32)total_sectors * 2048;
            iop_sys_clock_t t0; GetSystemTime(&t0);
            u32 total_bytes = 0;
            int ok = 1;
            while (total_bytes < target_bytes && ok) {
                u32 st_err = 0;
                // STMBLK (1): blocks until nsec sectors are read or error
                int rd = sceCdStRead(nsec, (u32 *)g_buf2, 1, &st_err);
                if (rd <= 0) { ok = 0; break; }
                total_bytes += (u32)rd * 2048;
            }
            u32 elapsed = iop_elapsed_usec(&t0);
            sceCdStStop();

            u32 kibps = elapsed > 0 ? (total_bytes / 1024) * 1000000 / elapsed : 0;
            printf("  [sceCdStRead]   ok=%d stbufmax=%d bankmax=%d nsec=%d kb=%u usec=%u kibps=%u\n",
                   ok, stbufmax, bankmax, nsec, total_bytes / 1024, elapsed, kibps);
        } // else init/start succeeded
    }

    printf("[/IOP_READ_SPEED]\n");
#endif // IOP_RUN_SPEED

#if IOP_RUN_STREAM
    // --- Parameterized streaming test (sceCdSt* API) ---
    // Sweeps bufmax {16,32,64,128} x bankmax {2,3,4} x sectors-per-read {1..64, <=bufmax}
    // paced at ~1.5 MiB/s between reads (STREAM_READS reads per combination).
    sceCdCallback(iop_stream_callback);
    printf("[IOP_STREAM_PARAM_TEST]\n");

    for (int bi = 0; bi < N_BUFMAX; bi++) {
        int bufmax = k_bufmax[bi];
        for (int ki = 0; ki < N_BANKMAX; ki++) {
            int bankmax = k_bankmax[ki];
            int init_ret = sceCdStInit(bufmax, bankmax, g_buf);
            //printf("0\n");

            for (int si = 0; si < N_SECTORS; si++) {
                int nsec = k_sectors[si];
                if (nsec > bufmax) continue;

                //printf("1\n");
                g_stream_cb_count = 0;
                int start_ret = sceCdStStart(fp.lsn, &mode);
                DelayThread(200 * 1000); // 200ms — allow ring buffer to pre-fill

                //printf("2\n");
                int stream_ok = 1;
                u32 st_err = 0;
                for (int r = 0; r < STREAM_READS; r++) {
                    int rd = sceCdStRead(nsec, (u32 *)g_buf2, 0, &st_err);
                    printf("2b %d %d\n", rd, g_stream_cb_count);
                    if (rd <= 0) { stream_ok = 0; break; }
                    DelayThread(nsec * USEC_PER_SECTOR); // pace at ~1.5 MiB/s
                }

                //printf("3\n");
                int stop_ret = sceCdStStop();

                //printf("4\n");
                int n = g_stream_cb_count;
                if (n > STREAM_CB_MAX) n = STREAM_CB_MAX;
                printf("  [B=%d K=%d S=%d] init=%d start=%d stop=%d ok=%d err=%u cb=%d r:",
                       bufmax, bankmax, nsec, init_ret, start_ret, stop_ret,
                       stream_ok, st_err, g_stream_cb_count);
                for (int i = 0; i < n; i++) printf(" %d", g_stream_reasons[i]);
                printf("\n");
                //printf("5\n");
            }
            //printf("6\n");
        }
    }

    sceCdCallback(NULL);
    printf("[/IOP_STREAM_PARAM_TEST]\n");
#endif // IOP_RUN_STREAM

    // --- Concurrent reads test ---
    //printf("[IOP_CONCURRENT_TEST]\n");
    //int r1 = sceCdRead(fp.lsn, BUF_SECTORS, g_buf, &mode);
    //int r2 = sceCdRead(fp.lsn, 1, g_buf2, &mode);
    //int err_r2 = sceCdGetError();
    //iop_cdvd_sync();
    //if (r2 == 1) iop_cdvd_sync();
    //int err_after = sceCdGetError();
    //printf("  read1_ret: %d\n", r1);
    //printf("  read2_while_busy_ret: %d err: %d\n", r2, err_r2);
    //printf("  err_after_sync: %d\n", err_after);
    //printf("[/IOP_CONCURRENT_TEST]\n");

    printf("[/IOP_TESTS]\n");

    return MODULE_NO_RESIDENT_END;
}
