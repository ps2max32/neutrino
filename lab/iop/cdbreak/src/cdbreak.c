/*
 * cdbreak: what sceCdBreak does, with the cdvdman of the IOPRP the IOP was
 * reset with (cdbreak.elf resets it with each one). A disc must be in the
 * drive (a DVD; a CD works too). Results and how to run it: lab/BREAK.md.
 *
 * For each case, a line: how sceCdBreak was called, what it returned, which
 * callbacks came (reason, microseconds after the break, the error then), what
 * sceCdSync and sceCdGetError say after it, how many sectors of the read came
 * into the buffer and whether they are right, and whether the next read
 * works.
 *
 * Arguments: out=<EE address> (where the text goes, by SIF DMA, after each
 * case: it outlives a hang and the next IOP reset) and ver=<label>.
 *
 * Only functions every cdvdman has (sceCdMmode answers 0 before 2.00).
 */

#include <irx.h>
#include <cdvdman.h>
#include <intrman.h>
#include <loadcore.h>
#include <sifman.h>
#include <stdarg.h>
#include <sysclib.h>
#include <sysmem.h>
#include <thbase.h>

IRX_ID("cdbreak", 1, 0);

#define TEXT_SIZE 8192
#define BIG 256 /* sectors of the read that is broken */
#define REF 32  /* sectors of the read after it */

static char text[TEXT_SIZE] __attribute__((aligned(16)));
static int text_len;
static u32 out_ee; /* EE address of the text: first word its length */
static const char *ver = "?";

static u8 *big, *ref, *chk;
static u32 vol_size, lsn_near, lsn_far, lsn_ref, lsn_seq;
static sceCdRMode mode = {16, SCECdSpinMax, SCECdSecS2048, 0};

/* ---- text to the EE ---- */

static void flush(void)
{
    if (!out_ee)
        return;
    *(u32 *)text = text_len;
    SifDmaTransfer_t t = {text, (void *)out_ee, (text_len + 15) & ~15, 0};
    int state;
    CpuSuspendIntr(&state);
    int id = SifSetDma(&t, 1);
    CpuResumeIntr(state);
    for (int i = 0; id != 0 && SifDmaStat(id) >= 0 && i < 1000; i++)
        DelayThread(100);
}

/* the text, with a formatter of its own (%d %u %x %s): the ROM sysclib's
 * vsprintf gave garbage with this module */
static void put_c(char c)
{
    if (text_len < TEXT_SIZE - 2)
        text[text_len++] = c;
}

static void put_u(u32 v, int base)
{
    char d[12];
    int n = 0;
    do {
        d[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    while (n)
        put_c(d[--n]);
}

static void P(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put_c(*fmt);
            continue;
        }
        switch (*++fmt) {
            case 'd': {
                int v = va_arg(ap, int);
                if (v < 0) {
                    put_c('-');
                    v = -v;
                }
                put_u(v, 10);
                break;
            }
            case 'u': put_u(va_arg(ap, u32), 10); break;
            case 'x': put_u(va_arg(ap, u32), 16); break;
            case 's': for (const char *t = va_arg(ap, const char *); *t; t++) put_c(*t); break;
            case 0: fmt--; break;
            default: put_c(*fmt);
        }
    }
    va_end(ap);
    text[text_len] = 0;
}

/* ---- time ---- */

static u32 now_us(void)
{
    iop_sys_clock_t c;
    u32 s, us;
    GetSystemTime(&c);
    SysClock2USec(&c, &s, &us);
    return s * 1000000 + us;
}

/* ---- the callback: what came, when ---- */

#define CBMAX 12
static volatile int cb_n;
static volatile int cb_reason[CBMAX];
static volatile u32 cb_time[CBMAX];
static volatile int cb_err[CBMAX];
static volatile u32 t_ref; /* times are from here */

/* the chain case: the callback starts the next read, as FILEIO (GUN) does */
static volatile int chain_on, chain_left, chain_reads, chain_refused, chain_after_break;
static volatile u32 chain_lsn;
static volatile int broke;

static void cb(int reason)
{
    int i = cb_n;
    if (i < CBMAX) {
        cb_reason[i] = reason;
        cb_time[i] = now_us() - t_ref;
        cb_err[i] = sceCdGetError();
    }
    cb_n = i + 1;
    if (chain_on && reason == SCECdFuncRead && chain_left > 0) {
        chain_lsn += 8;
        chain_left--;
        if (sceCdRead(chain_lsn, 8, big, &mode)) {
            chain_reads++;
            if (broke)
                chain_after_break++;
        } else
            chain_refused++;
    }
}

static void cb_clear(void)
{
    cb_n = 0;
    for (int i = 0; i < CBMAX; i++)
        cb_reason[i] = cb_time[i] = cb_err[i] = 0;
}

static void cb_print(void)
{
    P(" cb=%d", cb_n);
    for (int i = 0; i < cb_n && i < CBMAX; i++)
        P("%s%d@%u/e%x", i ? "," : "[", cb_reason[i], cb_time[i], cb_err[i]);
    P("%s", cb_n ? "]" : "");
}

/* ---- waiting, never blocking: a hang shows as a timeout ---- */

/* until sceCdSync(1) says done, at most ms; the time it took (~0u: not done) */
static u32 wait_done(u32 ms)
{
    u32 t0 = now_us();
    for (;;) {
        if (!sceCdSync(1))
            return now_us() - t0;
        if (now_us() - t0 > ms * 1000)
            return ~0u;
        DelayThread(200);
    }
}

/* until no callback came for quiet ms (callbacks after the end too) */
static void wait_quiet(u32 ms)
{
    int n = cb_n;
    u32 t = now_us();
    while (now_us() - t < ms * 1000) {
        DelayThread(1000);
        if (cb_n != n) {
            n = cb_n;
            t = now_us();
        }
    }
}

/* a read, waited for; 1: done without error */
static int rd(u32 lsn, u32 n, void *buf)
{
    if (!sceCdRead(lsn, n, buf, &mode))
        return 0;
    if (wait_done(5000) == ~0u)
        return 0;
    return sceCdGetError() == 0;
}

/* after a case: the drive idle again, the callbacks done */
static void settle(void)
{
    if (wait_done(5000) == ~0u)
        P("  [settle: still busy after 5 s, status %x]\n", sceCdStatus());
    wait_quiet(300);
}

/* ---- the buffer: what came into it ---- */

#define FILL 0xA5

static int sector_written(const u8 *p)
{
    for (int i = 0; i < 2048; i += 4)
        if (*(const u32 *)&p[i] != 0xA5A5A5A5)
            return 1;
    return 0;
}

/* sectors written into big from lsn, and how many of them are right (read
   again, 16 at a time) */
static void check_big(u32 lsn, int *written, int *right)
{
    *written = *right = 0;
    int last = -1;
    for (int i = 0; i < BIG; i++) {
        if (sector_written(&big[i * 2048])) {
            (*written)++;
            last = i;
        }
    }
    for (int i = 0; i <= last; i += 16) {
        int n = last + 1 - i < 16 ? last + 1 - i : 16;
        if (!rd(lsn + i, n, chk))
            continue;
        for (int j = 0; j < n; j++)
            if (sector_written(&big[(i + j) * 2048]) && !memcmp(&big[(i + j) * 2048], &chk[j * 2048], 2048))
                (*right)++;
    }
}

/* the read after a case: works, right data, which callbacks */
static void next_read(void)
{
    cb_clear();
    t_ref = now_us();
    memset(chk, FILL, REF * 2048);
    int r = sceCdRead(lsn_ref, REF, chk, &mode);
    u32 t = wait_done(5000);
    wait_quiet(100);
    P("  next: rd=%d t=%u err=%x ok=%d", r, t, sceCdGetError(), r && t != ~0u && !memcmp(chk, ref, REF * 2048));
    cb_print();
    P("\n");
}

/* ---- breaking ---- */

enum { M_THREAD, M_SUSPEND, M_ALARM };
static const char *mname[] = {"thread", "suspend", "alarm"};
static volatile int alarm_ret, alarm_ic;
static volatile u32 alarm_t;

static unsigned int alarm_break(void *arg)
{
    (void)arg;
    alarm_t = now_us();
    alarm_ic = QueryIntrContext();
    alarm_ret = sceCdBreak();
    broke = 1;
    return 0;
}

/* sceCdBreak as method m, after delay_us (alarm: from its handler); its
   return value, and in *t_brk when it was called (relative to t_ref) */
static int do_break(int m, u32 delay_us, u32 *t_brk)
{
    int ret, state;
    if (m == M_ALARM) {
        iop_sys_clock_t c;
        alarm_ret = -99;
        alarm_t = 0;
        USec2SysClock(delay_us ? delay_us : 100, &c);
        SetAlarm(&c, alarm_break, NULL);
        u32 t0 = now_us();
        while (alarm_ret == -99 && now_us() - t0 < 1000000)
            DelayThread(100);
        *t_brk = alarm_t ? alarm_t - t_ref : 0;
        return alarm_ret;
    }
    if (delay_us)
        DelayThread(delay_us);
    *t_brk = now_us() - t_ref;
    if (m == M_SUSPEND) {
        /* as GUN's FILEIO: with the interrupts off */
        CpuSuspendIntr(&state);
        ret = sceCdBreak();
        broke = 1;
        CpuResumeIntr(state);
    } else {
        ret = sceCdBreak();
        broke = 1;
    }
    return ret;
}

/* the common end of a case line: sync, error, status, callbacks */
static void after_break(u32 t_brk)
{
    u32 ts = wait_done(3000);
    wait_quiet(300);
    P(" t_brk=%u sync=%s", t_brk, ts == ~0u ? "busy" : "done");
    if (ts != ~0u)
        P(" t_sync=%u", ts);
    P(" err=%x st=%x", sceCdGetError(), sceCdStatus());
    cb_print();
}

/* sceCdBreak with nothing running */
static void case_idle(int m)
{
    settle();
    cb_clear();
    broke = 0;
    t_ref = now_us();
    u32 tb;
    int ret = do_break(m, 0, &tb);
    P("idle %s: brk=%d", mname[m], ret);
    after_break(tb);
    if (m == M_ALARM)
        P(" ic=%d", alarm_ic);
    P("\n");
    flush();
    next_read();
    flush();
}

/* a read of BIG sectors broken after delay_us; seek: far from where the
   drive is (the break comes in the seek), else right after the previous read
   (in the transfer) */
static void case_read(int m, int seek, u32 delay_us)
{
    u32 lsn;
    settle();
    if (seek) {
        rd(lsn_near, 1, chk);
        lsn = lsn_far;
    } else {
        rd(lsn_seq, 16, chk);
        lsn = lsn_seq + 16;
    }
    settle();
    memset(big, FILL, BIG * 2048);
    cb_clear();
    broke = 0;
    t_ref = now_us();
    int r = sceCdRead(lsn, BIG, big, &mode);
    u32 tb;
    int ret = do_break(m, delay_us, &tb);
    P("read %s %s +%u: rd=%d brk=%d", seek ? "seek" : "seq", mname[m], delay_us, r, ret);
    after_break(tb);
    if (m == M_ALARM)
        P(" ic=%d", alarm_ic);
    int w, ok;
    check_big(lsn, &w, &ok);
    P(" wr=%d ok=%d\n", w, ok);
    flush();
    next_read();
    flush();
}

/* a seek broken after delay_us */
static void case_seek(int m, u32 delay_us)
{
    settle();
    rd(lsn_near, 1, chk);
    settle();
    cb_clear();
    broke = 0;
    t_ref = now_us();
    int r = sceCdSeek(lsn_far);
    u32 tb;
    int ret = do_break(m, delay_us, &tb);
    P("seek %s +%u: seek=%d brk=%d", mname[m], delay_us, r, ret);
    after_break(tb);
    P("\n");
    flush();
    next_read();
    flush();
}

/* reads of 8 sectors, each started by the callback of the one before (as
   GUN's FILEIO), broken by method m after delay_us */
static void case_chain(int m, u32 delay_us)
{
    settle();
    rd(lsn_seq, 16, chk);
    settle();
    cb_clear();
    broke = 0;
    chain_lsn = lsn_seq + 16;
    chain_left = 64;
    chain_reads = 1;
    chain_refused = chain_after_break = 0;
    chain_on = 1;
    t_ref = now_us();
    int r = sceCdRead(chain_lsn, 8, big, &mode);
    u32 tb;
    int ret = do_break(m, delay_us, &tb);
    /* the chain goes on as long as the callbacks start reads */
    u32 t0 = now_us();
    while (chain_left > 0 && now_us() - t0 < 2000000) {
        int n = cb_n;
        DelayThread(20000);
        if (cb_n == n && !sceCdSync(1))
            break;
    }
    chain_on = 0;
    P("chain %s +%u: rd=%d brk=%d reads=%d after_brk=%d refused=%d", mname[m], delay_us, r, ret, chain_reads,
      chain_after_break, chain_refused);
    after_break(tb);
    P("\n");
    flush();
    next_read();
    flush();
}

/* ---- setup ---- */

static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

static int setup(void)
{
    int init = sceCdInit(SCECdINIT);
    int ready = 0;
    for (int i = 0; i < 100 && (ready = sceCdDiskReady(1)) != SCECdComplete; i++)
        DelayThread(100000);
    int type = sceCdGetDiskType();
    int dvd = type == SCECdPS2DVD || type == SCECdDVDV;
    int mm = sceCdMmode(dvd ? SCECdMmodeDvd : SCECdMmodeCd);
    sceCdCallback(cb);
    int pvd = rd(16, 1, chk);
    vol_size = pvd ? le32(chk + 80) : 0;
    P("setup: init=%d ready=%d type=%x mmode=%d pvd=%d size=%u\n", init, ready, type, mm, pvd, vol_size);
    if (vol_size < 4096)
        return 0;
    lsn_near = vol_size / 8;
    lsn_far = vol_size * 3 / 4;
    lsn_seq = vol_size / 2;
    lsn_ref = vol_size / 3;
    int r = rd(lsn_ref, REF, ref);
    /* an unbroken read of BIG sectors, for the times */
    rd(lsn_near, 1, chk);
    settle();
    cb_clear();
    t_ref = now_us();
    int b = sceCdRead(lsn_far, BIG, big, &mode);
    u32 t = wait_done(5000);
    wait_quiet(100);
    P("setup: ref=%d; unbroken read of %d sectors with a seek: rd=%d t=%u err=%x", r, BIG, b, t, sceCdGetError());
    cb_print();
    P("\n");
    flush();
    return r;
}

int _start(int argc, char *argv[])
{
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "out=", 4))
            out_ee = strtoul(&argv[i][4], NULL, 16);
        else if (!strncmp(argv[i], "ver=", 4))
            ver = &argv[i][4];
    }
    text_len = 16; /* room for the length word */
    memset(text, 0, 16);
    P("== %s\n", ver);

    big = AllocSysMemory(ALLOC_FIRST, BIG * 2048, NULL);
    ref = AllocSysMemory(ALLOC_FIRST, REF * 2048, NULL);
    chk = AllocSysMemory(ALLOC_FIRST, REF * 2048, NULL);
    if (!big || !ref || !chk) {
        P("no IOP memory\n");
        flush();
        return MODULE_NO_RESIDENT_END;
    }
    if (!setup()) {
        P("setup failed\n");
        flush();
        return MODULE_NO_RESIDENT_END;
    }

    for (int m = M_THREAD; m <= M_ALARM; m++)
        case_idle(m);
    for (int m = M_THREAD; m <= M_ALARM; m++) {
        case_read(m, 1, 0);     /* right after sceCdRead */
        case_read(m, 1, 3000);  /* in the seek */
        case_read(m, 0, 15000); /* in the transfer */
    }
    case_seek(M_THREAD, 3000);
    case_seek(M_SUSPEND, 3000);
    case_chain(M_THREAD, 15000);
    case_chain(M_SUSPEND, 15000);

    sceCdCallback(NULL);
    settle();
    P("end\n");
    flush();
    return MODULE_NO_RESIDENT_END;
}
