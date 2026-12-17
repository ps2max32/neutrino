/*
 * CD/DVD streaming (sceCdSt*): two stream engines, one for IOP callers and one
 * for the EE (through cdvdfsv), as in every version of the real modules.
 * The specification is lab/STREAMING.md; the section numbers below refer to it.
 *
 * The model (section 2): the buffer is bankmax banks of bufmax / bankmax
 * sectors. One fill reads one whole bank at the stream's lsn into the filler's
 * bank (gp); the lsn advances when the fill is issued. A completed fill is
 * accepted when the next bank is free and is not the reader's bank, else the
 * engine polls every 8 ms until the reader frees one: at most bankmax - 1
 * banks are ready for the reader. A fill that cannot be issued (drive busy) is
 * retried after 200 ms.
 *
 * Fills are issued and completed in the stream thread; interrupts (alarms) and
 * the read thread only wake it. Waiting is done by sleeping.
 */

#include "internal.h"
#include "cdvdman_read.h"
#include "stream.h"

#define STM_MAX_BANKS 512 // the real modules' limit (their usedmap arrays)

// Wake-up bits of the stream event flag, per engine (shifted by 4 * engine)
#define STM_EV_WAKE 0x1 // the stream thread has work for this engine
#define STM_EV_IDLE 0x2 // no fill of this engine in flight
#define STM_EV_DATA 0x4 // something changed for a blocking reader

#define STM_POLL_USEC  8000   // full: poll for room
#define STM_RETRY_USEC 200000 // drive busy: try again

// Version profile (section 9.4): what differs per version of the CDVDMAN
// neutrino replaces. Measured with the lab (STSPEC, lab/STREAMING.md section 6)
struct stm_profile
{
    u8 iop_read_blocking; // IOP sceCdStRead blocks whatever its mode (IOPRP 2.60+)
    u8 cb_per_fill;       // sceCdCallback gets SCECdFuncRead for every fill (up to 2.55)
    u8 cb_break_at_stop;  // Stop that breaks a fill gives SCECdFuncBreak (2.02+)
    u8 err_stopped;       // Read on a stopped, empty stream: error 273 (2.34+)
    u8 full_rereads;      // A full stream keeps the drive reading (up to 2.30)
};

static struct stm_profile profile;

struct stm
{
    int id;            // 0 = IOP, 1 = EE
    u8 *buf;           // in IOP memory, also for the EE stream
    u32 bankmax;
    u32 banksize;      // sectors per bank
    u32 used[STM_MAX_BANKS / 32]; // bank holds data for the reader
    u32 cur;           // reader's bank
    u32 offs;          // sectors read from the reader's bank
    u32 gp;            // filler's bank
    u32 lsn;           // next lsn to fill
    u32 tgt;           // lsn of the last fill issued (for re-reads)
    sceCdRMode mode;
    volatile u8 running;    // the stream flag
    volatile u8 stmstart;   // 1 = first fill after Start/Seek, 2 = SeekF pending
    volatile u8 in_flight;  // a fill of this engine is on the drive
    volatile u8 completed;  // a fill completed (err in fill_err)
    volatile u8 kicked;     // Start, Seek or Resume: run the callback
    volatile u8 timer;      // the poll or retry alarm fired
    u8 retrycnt;
    int fill_err;
    int retryerr;           // latched for the reader, reported once
};

static struct stm stm_iop = {.id = 0};
static struct stm stm_ee = {.id = 1};
static int stm_ef = -1;

static inline u32 ev(struct stm *s, u32 bits)
{
    return bits << (4 * s->id);
}

static inline int bank_used(struct stm *s, u32 b)
{
    return (s->used[b / 32] >> (b % 32)) & 1;
}

static inline void bank_set(struct stm *s, u32 b, int v)
{
    if (v)
        s->used[b / 32] |= 1u << (b % 32);
    else
        s->used[b / 32] &= ~(1u << (b % 32));
}

static void banks_clear(struct stm *s)
{
    memset(s->used, 0, sizeof(s->used));
}

static inline u32 next_bank(struct stm *s, u32 b)
{
    return (b + 1) % s->bankmax;
}

//-------------------------------------------------------------------------
// Alarms only wake the stream thread
static unsigned int stm_alarm_cb(void *arg)
{
    struct stm *s = arg;

    s->timer = 1;
    iSetEventFlag(stm_ef, ev(s, STM_EV_WAKE));
    return 0;
}

static void stm_set_alarm(struct stm *s, u32 usec)
{
    iop_sys_clock_t clk;

    USec2SysClock(usec, &clk);
    SetAlarm(&clk, stm_alarm_cb, s);
}

static void stm_cancel_alarm(struct stm *s)
{
    CancelAlarm(stm_alarm_cb, s);
    s->timer = 0;
}

static void stm_wake(struct stm *s, u32 bits)
{
    if (QueryIntrContext())
        iSetEventFlag(stm_ef, ev(s, bits));
    else
        SetEventFlag(stm_ef, ev(s, bits));
}

//-------------------------------------------------------------------------
// From the read thread: a fill of this engine has completed
void stm_fill_done(void *owner, int err)
{
    struct stm *s = owner;
    int state;

    CpuSuspendIntr(&state);
    s->in_flight = 0;
    s->completed = 1;
    s->fill_err = err;
    CpuResumeIntr(state);
    SetEventFlag(stm_ef, ev(s, STM_EV_WAKE | STM_EV_IDLE));
}

int stm_cb_per_fill(void)
{
    return profile.cb_per_fill;
}

// A stream runs: sceCdSync(17) is busy from Start to Stop or Pause
int stm_running(void)
{
    return stm_iop.running || stm_ee.running;
}

// Up to 2.30 a full stream reads 16 sectors into a spare buffer, over and over,
// until the reader frees a bank: the drive is busy from Start to Stop or Pause.
// Nothing is read here for that, only the state a game can poll is the same.
int stm_drive_busy(void)
{
    return profile.full_rereads && stm_running();
}

// Issue a fill of one bank at lsn into bank gp; 0 if the drive refused it
static int stm_issue(struct stm *s, u32 lsn)
{
    int state;

    CpuSuspendIntr(&state);
    if (!s->running) {
        CpuResumeIntr(state);
        return 1; // stopped meanwhile: nothing to do
    }
    s->in_flight = 1;
    CpuResumeIntr(state);
    ClearEventFlag(stm_ef, ~ev(s, STM_EV_IDLE));

    if (cdvdman_read_stream(lsn, s->banksize, s->buf + s->gp * s->banksize * 2048, s) == 0) {
        CpuSuspendIntr(&state);
        s->in_flight = 0;
        CpuResumeIntr(state);
        SetEventFlag(stm_ef, ev(s, STM_EV_IDLE));
        return 0;
    }
    return 1;
}

// The real modules' stream callback (section 2, cdvdstm 3.1.0): runs after a
// fill of this engine completed, after an alarm, and after Start/Seek/Resume
static void stm_callback(struct stm *s, int err)
{
    int state;

    stm_cancel_alarm(s);

    if (s->stmstart != 0)
        s->retrycnt = 0;

    if (err != SCECdErNO) {
        if (err == SCECdErREAD || err == SCECdErABRT) {
            s->retrycnt = 3;
            s->retryerr = err;
        } else {
            s->retryerr = err;
            s->retrycnt = 1;
        }
    }

    if (s->retrycnt != 0) {
        // Re-read into bank gp: tgt - 32, tgt - 16, tgt after a read error
        u32 back = 16 * --s->retrycnt;
        u32 lsn = s->tgt >= back ? s->tgt - back : s->tgt + back;
        if (!stm_issue(s, lsn)) {
            s->retrycnt++;
            stm_set_alarm(s, STM_RETRY_USEC);
        }
        return;
    }

    CpuSuspendIntr(&state);
    if (s->stmstart == 0) {
        // A fill completed into bank gp (now, or before a pause or a full poll)
        bank_set(s, s->gp, 1);
        s->gp = next_bank(s, s->gp);
        if (bank_used(s, s->gp) || s->gp == s->cur) {
            // Full: keep the bank unaccepted, poll until the reader frees one
            s->gp = (s->gp + s->bankmax - 1) % s->bankmax;
            bank_set(s, s->gp, 0);
            CpuResumeIntr(state);
            stm_set_alarm(s, STM_POLL_USEC);
            return;
        }
    } else if (s->stmstart == 2) {
        // SeekF: starts over at its lsn
        s->offs = s->cur = s->gp = 0;
        banks_clear(s);
    }
    s->stmstart = 0;
    s->tgt = s->lsn;
    s->lsn += s->banksize;
    CpuResumeIntr(state);

    if (!stm_issue(s, s->tgt)) {
        s->retrycnt = 1;
        stm_set_alarm(s, STM_RETRY_USEC);
    }
}

static void stm_service(struct stm *s)
{
    int state, err = SCECdErNO, run;

    CpuSuspendIntr(&state);
    run = s->kicked || s->timer || s->completed;
    if (s->completed)
        err = s->fill_err;
    s->kicked = s->timer = s->completed = 0;
    run = run && s->running && !s->in_flight;
    CpuResumeIntr(state);

    if (run)
        stm_callback(s, err);
    SetEventFlag(stm_ef, ev(s, STM_EV_DATA));
}

static void stm_thread(void *arg)
{
    u32 bits;

    (void)arg;
    while (1) {
        WaitEventFlag(stm_ef, ev(&stm_iop, STM_EV_WAKE) | ev(&stm_ee, STM_EV_WAKE), WEF_OR, &bits);
        ClearEventFlag(stm_ef, ~(bits & (ev(&stm_iop, STM_EV_WAKE) | ev(&stm_ee, STM_EV_WAKE))));
        if (bits & ev(&stm_iop, STM_EV_WAKE))
            stm_service(&stm_iop);
        if (bits & ev(&stm_ee, STM_EV_WAKE))
            stm_service(&stm_ee);
    }
}

// Wait until no fill of this engine is on the drive
static void stm_wait_idle(struct stm *s)
{
    while (s->in_flight)
        WaitEventFlag(stm_ef, ev(s, STM_EV_IDLE), WEF_AND, NULL);
}

static void stm_kick(struct stm *s)
{
    s->kicked = 1;
    stm_wake(s, STM_EV_WAKE);
}

//-------------------------------------------------------------------------
// The calls (section 3), the same for both engines unless noted

static int stm_init(struct stm *s, u32 bufmax, u32 bankmax, void *buf)
{
    // As every call but Stop and SeekF: refused while a SeekF is pending
    if (s->stmstart == 2 || bankmax == 0 || bankmax > STM_MAX_BANKS)
        return 0;
    // Geometry and buffer only: Init stops nothing and keeps the positions
    s->bankmax = bankmax;
    s->banksize = bufmax / bankmax;
    s->buf = (u8 *)buf;
    return 1;
}

static int stm_start(struct stm *s, u32 lsn, const sceCdRMode *mode, int keep_mode)
{
    int state;

    if (s->stmstart == 2)
        return 0;
    stm_cancel_alarm(s);
    CpuSuspendIntr(&state);
    if (!keep_mode && mode != NULL)
        s->mode = *mode;
    s->running = 0;
    s->lsn = lsn;
    s->offs = s->cur = 0;
    // The EE engine of the real module keeps gp here (section 3); emulated
    // only where a game is known to depend on it
    s->gp = 0;
    banks_clear(s);
    CpuResumeIntr(state);

    // Waits for the drive, then runs (the real module sends a Nop)
    stm_wait_idle(s);
    sceCdSync(0);
    CpuSuspendIntr(&state);
    s->completed = 0;
    s->retrycnt = 0;
    s->stmstart = 1;
    s->running = 1;
    CpuResumeIntr(state);
    stm_kick(s);
    return 1;
}

static int stm_stop(struct stm *s)
{
    int state, broke;

    CpuSuspendIntr(&state);
    s->running = 0;
    s->stmstart = 0;
    broke = s->in_flight;
    CpuResumeIntr(state);
    stm_cancel_alarm(s);

    // The real module breaks the fill in flight and waits for it
    stm_wait_idle(s);
    sceCdSync(0);

    CpuSuspendIntr(&state);
    banks_clear(s);
    s->offs = s->cur = s->gp = 0;
    s->completed = 0;
    CpuResumeIntr(state);
    cdvdman_stat.err = SCECdErNO;

    if (broke && profile.cb_break_at_stop)
        cdvdman_cb_event(SCECdFuncBreak);

    SetEventFlag(stm_ef, ev(s, STM_EV_DATA));
    return 1;
}

static int stm_pause(struct stm *s)
{
    int state;

    if (s->stmstart == 2)
        return 0;
    CpuSuspendIntr(&state);
    s->running = 0;
    CpuResumeIntr(state);
    stm_cancel_alarm(s);
    // The fill in flight completes into bank gp; Resume accepts it
    stm_wait_idle(s);
    sceCdSync(0);
    SetEventFlag(stm_ef, ev(s, STM_EV_DATA));
    return 1;
}

static int stm_resume(struct stm *s)
{
    int state;

    if (s->stmstart == 2)
        return 0;
    CpuSuspendIntr(&state);
    if (s->running) {
        CpuResumeIntr(state);
        return 1;
    }
    s->completed = 0;
    s->running = 1;
    CpuResumeIntr(state);
    stm_kick(s);
    return 1;
}

static int stm_seekf(struct stm *s, u32 lsn)
{
    int state;

    CpuSuspendIntr(&state);
    if (!s->running) {
        CpuResumeIntr(state);
        return 0;
    }
    // Lazy: the next callback starts over at lsn
    s->lsn = lsn;
    banks_clear(s);
    s->stmstart = 2;
    CpuResumeIntr(state);
    return 1;
}

static int stm_stat(struct stm *s)
{
    u32 b, n;

    if (s->stmstart == 2 || s->bankmax == 0)
        return 0;
    b = s->cur;
    if (!bank_used(s, b) && bank_used(s, next_bank(s, b)))
        b = next_bank(s, b);
    // Whole banks, the partly read one too, up to the filler's (never ready)
    for (n = 0; n < s->bankmax && bank_used(s, b); n++)
        b = next_bank(s, b);
    return n * s->banksize;
}

// One pass of the reader: copies what is ready, at most want sectors, by
// memcpy (IOP) or SIF DMA (EE). Returns the sectors copied.
static u32 stm_copy(struct stm *s, u32 want, u8 *dst, int to_ee)
{
    u32 done = 0;
    int state, last = 0;

    while (done < want && !last) {
        u32 n, piece;
        u8 *src;

        CpuSuspendIntr(&state);
        if (!bank_used(s, s->cur)) {
            // Caught up: the next call gets the next bank
            if (bank_used(s, next_bank(s, s->cur)))
                s->cur = next_bank(s, s->cur);
            CpuResumeIntr(state);
            break;
        }
        if (s->offs >= s->banksize) {
            // The previous call read this bank to its end: free it
            bank_set(s, s->cur, 0);
            s->offs = 0;
            n = next_bank(s, s->cur);
            if (!bank_used(s, n) || n == s->gp) {
                CpuResumeIntr(state);
                break;
            }
            s->cur = n;
        }
        // The IOP reader copies sector by sector, the EE one a bank piece per DMA
        piece = to_ee ? s->banksize - s->offs : 1;
        if (piece > want - done)
            piece = want - done;
        src = s->buf + (s->cur * s->banksize + s->offs) * 2048;
        CpuResumeIntr(state);

        if (to_ee) {
            SifDmaTransfer_t dmat;
            int id;

            dmat.src = src;
            dmat.dest = dst + done * 2048;
            dmat.size = piece * 2048;
            dmat.attr = 0;
            CpuSuspendIntr(&state);
            while ((id = sceSifSetDma(&dmat, 1)) == 0) {
                CpuResumeIntr(state);
                DelayThread(500);
                CpuSuspendIntr(&state);
            }
            CpuResumeIntr(state);
            while (sceSifDmaStat(id) >= 0)
                DelayThread(100);
        } else {
            memcpy(dst + done * 2048, src, piece * 2048);
        }

        CpuSuspendIntr(&state);
        s->offs += piece;
        if (to_ee && s->offs >= s->banksize) {
            // The EE reader frees a bank right after its last sector
            bank_set(s, s->cur, 0);
            s->offs = 0;
            n = next_bank(s, s->cur);
            if (bank_used(s, n) && n != s->gp)
                s->cur = n;
            else
                last = 1; // the next bank is not ready: stop after this piece
        }
        CpuResumeIntr(state);
        done += piece;
    }
    // A freed bank may let a waiting fill be accepted: the poll alarm does that
    return done;
}

// The error a reader gets after a pass: the latched one, or 273 for a stopped
// and empty stream
static int stm_read_err(struct stm *s, u32 copied)
{
    int err = s->retryerr;

    s->retryerr = 0;
    if (err == 0 && copied == 0 && !s->running && profile.err_stopped)
        err = STM_ERR_STOPPED;
    return err;
}

//-------------------------------------------------------------------------
// IOP stream: cdvdman's exports

int sceCdStInit(u32 bufmax, u32 bankmax, void *iop_bufaddr)
{
    M_DEBUG("%s(%lu, %lu, 0x%X)\n", __FUNCTION__, bufmax, bankmax, iop_bufaddr);
    return stm_init(&stm_iop, bufmax, bankmax, iop_bufaddr);
}

int sceCdStStart(u32 lsn, sceCdRMode *mode)
{
    M_DEBUG("%s(%lu)\n", __FUNCTION__, lsn);
    return stm_start(&stm_iop, lsn, mode, 0);
}

int sceCdStSeek(u32 lsn)
{
    M_DEBUG("%s(%lu)\n", __FUNCTION__, lsn);
    return stm_start(&stm_iop, lsn, NULL, 1);
}

int sceCdStSeekF(unsigned int lsn)
{
    M_DEBUG("%s(%lu)\n", __FUNCTION__, lsn);
    return stm_seekf(&stm_iop, lsn);
}

int sceCdStStop(void)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return stm_stop(&stm_iop);
}

int sceCdStPause(void)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return stm_pause(&stm_iop);
}

int sceCdStResume(void)
{
    M_DEBUG("%s()\n", __FUNCTION__);
    return stm_resume(&stm_iop);
}

int sceCdStStat(void)
{
    return stm_stat(&stm_iop);
}

int sceCdStRead(u32 sectors, u32 *buffer, u32 mode, u32 *error)
{
    struct stm *s = &stm_iop;
    u8 *dst = (u8 *)buffer;
    u32 total = 0;
    int err = 0;

    M_DEBUG("%s(%lu, 0x%X, %lu)\n", __FUNCTION__, sectors, buffer, mode);

    if (s->stmstart == 2) {
        *error = 0;
        return 0;
    }

    if (mode == 0 && !profile.iop_read_blocking) {
        total = stm_copy(s, sectors, dst, 0);
        err = stm_read_err(s, total);
    } else {
        // Blocking: until all sectors are there, or an error comes with none
        while (total < sectors) {
            u32 n;
            int e;

            ClearEventFlag(stm_ef, ~ev(s, STM_EV_DATA));
            n = stm_copy(s, sectors - total, dst + total * 2048, 0);
            total += n;
            e = stm_read_err(s, n);
            if (e != 0)
                err = e;
            if (total >= sectors || (e != 0 && n == 0))
                break;
            if (n == 0 && !s->running)
                break; // stopped or paused: nothing more will come
            if (n == 0)
                WaitEventFlag(stm_ef, ev(s, STM_EV_DATA), WEF_AND, NULL);
        }
    }

    *error = err;
    return total;
}

//-------------------------------------------------------------------------
// EE stream: cdvdfsv's stream RPC (0x80000595 function 9), the 20-byte request
// lsn|bufmax, sectors|bankmax, buffer, cmd, trycount | spindlctrl<<8 | datapattern<<16
int cdvdman_stm_ee(const u32 *req)
{
    struct stm *s = &stm_ee;
    sceCdRMode mode;
    u32 n;

    mode.trycount = req[4] & 0xFF;
    mode.spindlctrl = (req[4] >> 8) & 0xFF;
    mode.datapattern = (req[4] >> 16) & 0xFF;
    mode.pad = 0;

    M_DEBUG("%s cmd=%d %lu %lu\n", __FUNCTION__, req[3], req[0], req[1]);

    switch (req[3]) {
        case STM_EE_START:
            return stm_start(s, req[0], &mode, 0);
        case STM_EE_READ:
            if (s->stmstart == 2)
                return 0;
            n = stm_copy(s, req[1], (u8 *)req[2], 1);
            return (n & 0xFFFF) | (stm_read_err(s, n) << 16);
        case STM_EE_STOP:
            return stm_stop(s);
        case STM_EE_SEEK:
            return stm_start(s, req[0], NULL, 1);
        case STM_EE_INIT:
            return stm_init(s, req[0], req[1], (void *)req[2]);
        case STM_EE_STAT:
            return stm_stat(s);
        case STM_EE_PAUSE:
            return stm_pause(s);
        case STM_EE_RESUME:
            return stm_resume(s);
        case STM_EE_SEEKF:
            return stm_seekf(s, req[0]);
    }
    return 0;
}

//-------------------------------------------------------------------------
void stm_module_init(void)
{
    iop_event_t event;
    iop_thread_t thread;
    u16 v = cdvdman_settings.cdvd_ver;

    // The version profile, by CDVDMAN's module version: 0x020d = IOPRP 2.02,
    // 0x0216 = 2.34, 0x021d = 2.55, 0x0220 = 2.60 (lab/CDVDMAN.md). Unknown: as 2.55
    M_DEBUG("%s: CDVDMAN 0x%x\n", __FUNCTION__, v);
    if (v == 0)
        v = 0x021d;
    profile.iop_read_blocking = v >= 0x0220;
    profile.cb_per_fill = v < 0x0220;
    profile.cb_break_at_stop = v >= 0x020d;
    profile.err_stopped = v >= 0x0216;
    profile.full_rereads = v < 0x0216;

    event.attr = EA_MULTI;
    event.option = 0;
    event.bits = ev(&stm_iop, STM_EV_IDLE) | ev(&stm_ee, STM_EV_IDLE);
    stm_ef = CreateEventFlag(&event);

    // Just below the read thread (8): it runs when the read thread waits
    thread.thread = &stm_thread;
    thread.stacksize = 0x800;
    thread.priority = 9;
    thread.attr = TH_C;
    thread.option = 0;
    StartThread(CreateThread(&thread), NULL);
}
