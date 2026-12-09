/*
 * cdseek: measures a PS2 disc drive with the cdvdman in the IOP, for
 * neutrino's read timing (cdvdman_emu's cdvdman_read.c): the read speed over
 * the disc, the seek time against the distance, the read-ahead buffer and, on
 * a dual layer DVD, the layers. Times in microseconds (36.864 MHz clock).
 * Results and how to run it: lab/SEEK.md.
 *
 * Arguments: the tests, letters (default "iutsrkl"):
 *   c  certify the drive first (S-command 0x1A, what the browser does before
 *      it boots a disc): needed after a boot that did not do it
 *   i  information only    u  spin-up        t  read speed
 *   s  seek times          r  read-ahead     k  skips after a read
 *   l  layers              p  replay a trace (needs trace=)
 * and trace=<address>:<size>: a trace in IOP memory, lines "lsn sectors gap",
 * the gap in microseconds after the end of the previous read (as neutrino's
 * read log has them, see SEEK.md).
 */

#include <irx.h>
#include <cdvdman.h>
#include <loadcore.h>
#include <stdio.h>
#include <sysclib.h>
#include <sysmem.h>
#include <thbase.h>
#include <ioman.h>

IRX_ID("cdseek", 1, 0);

#define P(...)              \
    do {                    \
        printf(__VA_ARGS__); \
        DelayThread(3000);  \
    } while (0)

#define BUF_SECTORS 160
static u8 *buf;
static u32 vol_size;    /* layer 0 (or the whole disc), in sectors */
static u32 layer1_start; /* 0: single layer */
static u32 layer1_size;
static int disk_type;
static sceCdRMode mode = {16, SCECdSpinMax, SCECdSecS2048, 0};
static int errors;
static int cert;

static u64 now(void) {
    iop_sys_clock_t c;
    GetSystemTime(&c);
    return (u64)c.hi << 32 | c.lo;
}
static u32 us(u64 ticks) { return (u32)(ticks * 1000 / 36864); }

/* one read, waited for; its time in us (~0u: failed) */
static u32 rd(u32 lsn, u32 n) {
    u64 t0 = now();
    if (!sceCdRead(lsn, n, buf, &mode)) {
        P("cdseek: read %u+%u: refused, ready %d, status %x\n", lsn, n, sceCdDiskReady(1),
            sceCdStatus());
        errors++;
        return ~0u;
    }
    /* poll, never block: a hang shows as a timeout */
    u64 t1;
    for (;;) {
        t1 = now();
        if (!sceCdSync(1))
            break;
        if (t1 - t0 > 36864000ull * 5) {
            P("cdseek: read %u+%u: no end after 5 s\n", lsn, n);
            sceCdBreak();
            errors++;
            return ~0u;
        }
        DelayThread(100);
    }
    int e = sceCdGetError();
    if (e) {
        errors++;
        P("cdseek: read %u+%u: error %x\n", lsn, n, e);
        return ~0u;
    }
    return us(t1 - t0);
}

static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

static u8 r8(u32 a) { return *(volatile u8 *)a; }
static u32 r32(u32 a) { return *(volatile u32 *)a; }
/* the drive's registers and the IOP's interrupt status and mask (bit 2: CDVD) */
static void regs(const char *when) {
    P("cdseek: %s: ready %d, I_STAT %08x I_MASK %08x, N cmd %02x N stat %02x err %02x "
        "intr %02x status %02x type %02x S cmd %02x S stat %02x\n",
        when, sceCdDiskReady(1), r32(0xBF801070), r32(0xBF801074), r8(0xBF402004), r8(0xBF402005),
        r8(0xBF402006), r8(0xBF402008), r8(0xBF40200A), r8(0xBF40200F), r8(0xBF402016),
        r8(0xBF402017));
}

/* what the ROM's browser does before it boots a disc (a boot loader that
   starts before it must do it too): S-command 0x1A with ROMVER's version,
   region and console type */
static void certify(void) {
    char rv[16];
    int fd = open("rom0:ROMVER", O_RDONLY);
    int n = fd >= 0 ? read(fd, rv, sizeof rv) : -1;
    if (fd >= 0)
        close(fd);
    if (n < 6) {
        P("cdseek: certify: no ROMVER (%d)\n", n);
        return;
    }
    u8 rn[4] = {(u8)((rv[0] - '0') * 10 + (rv[1] - '0')), (u8)((rv[2] - '0') * 10 + (rv[3] - '0')),
                            (u8)rv[4], (u8)rv[5]};
    u8 out[16] = {0};
    int r = sceCdApplySCmd(0x1A, rn, 4, out);
    P("cdseek: certify %d %d %c %c: result %d, out %02x\n", rn[0], rn[1], rn[2], rn[3], r, out[0]);
    regs("after certify");
}

static int info(void) {
    regs("start");
    if (cert)
        certify();
    for (int i = 0; i < 50 && sceCdDiskReady(1) != SCECdComplete; i++)
        DelayThread(100000);
    regs("after 5 s");
    if (sceCdDiskReady(1) != SCECdComplete)
        return -1;
    disk_type = sceCdGetDiskType();
    int dvd = disk_type == SCECdPS2DVD || disk_type == SCECdDVDV;
    sceCdMmode(dvd ? SCECdMmodeDvd : SCECdMmodeCd);
    if (rd(16, 1) == ~0u)
        return -1;
    vol_size = le32(buf + 80);
    if (dvd) {
        int on_dual = 0;
        unsigned int l1 = 0;
        int r = sceCdReadDvdDualInfo(&on_dual, &l1);
        P("cdseek: dual info: result %d, on_dual %d, layer1 start %u\n", r, on_dual, l1);
        /* as neutrino's loader: a second PVD where layer 0 ends */
        if (rd(vol_size, 1) != ~0u && buf[0] == 1 && !memcmp(buf + 1, "CD001", 5)) {
            layer1_start = vol_size - 16;
            layer1_size = le32(buf + 80);
            P("cdseek: second PVD at %u: layer 1 %u sectors\n", vol_size, layer1_size);
        } else if (on_dual && l1) {
            layer1_start = l1;
            if (rd(l1 + 16, 1) != ~0u)
                layer1_size = le32(buf + 80);
        }
    }
    P("cdseek: disk type %x (%s), volume %u sectors, layer1 start %u size %u\n", disk_type,
        dvd ? "DVD" : "CD", vol_size, layer1_start, layer1_size);
    return vol_size > 4096 ? 0 : -1;
}

static void wait_cmd(const char *what) {
    for (int i = 0; sceCdSync(1); i++) {
        if (i > 100) {
            P("cdseek: %s: no end after 10 s\n", what);
            errors++;
            return;
        }
        DelayThread(100000);
    }
}

/* spin-up: stop the drive, then read */
static void spinup(void) {
    for (int i = 0; i < 2; i++) {
        sceCdStop();
        wait_cmd("stop");
        DelayThread(2000000);
        u32 t = rd(vol_size / 2, 1);
        P("cdseek: spin-up: after stop, read 1 at %u: %u us\n", vol_size / 2, t);
    }
    sceCdStandby();
    wait_cmd("standby");
    DelayThread(2000000);
    u32 t = rd(vol_size / 4, 1);
    P("cdseek: spin-up: after standby, read 1 at %u: %u us\n", vol_size / 4, t);
}

/* sequential read speed at a position: 32-sector reads back to back, the
   first two left out (seek, filling the buffer) */
static void speed_at(u32 base, u32 lsn, const char *what) {
    if (rd(lsn, 1) == ~0u)
        return;
    u32 t = 0;
    for (int i = 0; i < 18; i++) {
        u32 r = rd(lsn + 1 + i * 32, 32);
        if (r == ~0u)
            return;
        if (i >= 2)
            t += r;
    }
    u32 kib = 16 * 32 * 2 * 1000 / (t / 1000 ? t / 1000 : 1);
    P("cdseek: speed %s lsn %u (+%u): %u us/sector, %u KiB/s\n", what, lsn, lsn - base, t / (16 * 32),
        kib);
}

static void throughput(void) {
    static const u8 spins[] = {SCECdSpinMax, SCECdSpinNom};
    static const char *names[] = {"max", "nom"};
    for (int s = 0; s < 2; s++) {
        mode.spindlctrl = spins[s];
        for (int k = 0; k <= 10; k++) {
            u32 lsn = k < 10 ? vol_size / 10 * k : vol_size - 700;
            speed_at(0, lsn, names[s]);
        }
    }
    mode.spindlctrl = SCECdSpinMax;
}

static u32 lcg = 12345;
static u32 rnd(void) { return lcg = lcg * 1103515245 + 12345, lcg >> 16; }

/* seek: read 1 sector at base, then 1 at base +/- d, 6 times with a pause of
   0..9 ms in between (the disc's turn differs each time) */
static void seek_from(u32 base, u32 max) {
    static const u32 ds[] = {0,     1,     2,     4,      8,      12,     16,     24,     32,
                                                      48,    64,    128,   256,    512,    1024,   2048,   4096,   8192,
                                                      12000, 16384, 32768, 65536,  131072, 262144, 524288, 1048576, 2097152};
    for (int dir = 0; dir < 2; dir++)
        for (unsigned i = 0; i < sizeof ds / sizeof ds[0]; i++) {
            u32 d = ds[i];
            if (dir && d == 0)
                continue;
            if (dir ? d > base : base + d >= max)
                continue;
            u32 to = dir ? base - d : base + d;
            u32 mn = ~0u, mx = 0, sum = 0, n = 0;
            for (int r = 0; r < 6; r++) {
                if (rd(base, 1) == ~0u)
                    return;
                if (r)
                    DelayThread(1000 + rnd() % 9000);
                u32 t = rd(to, 1);
                if (t == ~0u)
                    return;
                mn = t < mn ? t : mn;
                mx = t > mx ? t : mx;
                sum += t;
                n++;
            }
            P("cdseek: seek from %u %c%u: min %u avg %u max %u us\n", base, dir ? '-' : '+', d, mn,
                sum / n, mx);
        }
}

static void seeks(void) {
    seek_from(vol_size / 20, vol_size);
    seek_from(vol_size / 2, vol_size);
    seek_from(vol_size - vol_size / 20, vol_size);
}

/* read-ahead: read 16 at a, wait w, read the next n */
static void readahead(void) {
    static const u32 ws[] = {0, 1, 2, 5, 10, 20, 50, 100, 300};
    u32 a = vol_size / 2;
    for (int n = 16; n <= 64; n *= 4)
        for (unsigned i = 0; i < sizeof ws / sizeof ws[0]; i++) {
            u32 mn = ~0u, sum = 0;
            for (int r = 0; r < 4; r++) {
                u32 at = a + r * 4096;
                rd(at, 16);
                if (ws[i])
                    DelayThread(ws[i] * 1000);
                u32 t = rd(at + 16, n);
                mn = t < mn ? t : mn;
                sum += t;
            }
            P("cdseek: read-ahead: wait %u ms, next %u sectors: min %u avg %u us\n", ws[i], n, mn,
                sum / 4);
        }
}

/* skip forward after a pause (in or past the read-ahead buffer?) */
static void skip(void) {
    static const u32 ks[] = {0, 4, 8, 12, 15, 16, 17, 20, 24, 32, 48, 64};
    u32 a = vol_size / 2 + 50000;
    for (int w = 0; w < 2; w++)
        for (unsigned i = 0; i < sizeof ks / sizeof ks[0]; i++) {
            u32 mn = ~0u, sum = 0;
            for (int r = 0; r < 4; r++) {
                u32 at = a + r * 4096;
                rd(at, 1);
                DelayThread(w ? 30000 : 1000);
                u32 t = rd(at + 1 + ks[i], 1);
                mn = t < mn ? t : mn;
                sum += t;
            }
            P("cdseek: skip: wait %u ms, skip %u: min %u avg %u us\n", w ? 30 : 1, ks[i], mn, sum / 4);
        }
}

static void layers(void) {
    if (!layer1_start) {
        P("cdseek: layers: single layer\n");
        return;
    }
    u32 end1 = layer1_start + layer1_size;
    speed_at(layer1_start, layer1_start + 100, "L1");
    speed_at(layer1_start, layer1_start + layer1_size / 2, "L1");
    speed_at(layer1_start, end1 - 700, "L1");
    speed_at(0, vol_size - 700, "L0");
    /* from the end of layer 0 to the start of layer 1 and back, and from the start
       of each layer to the other's start */
    static const struct {
        const char *what;
        u32 from, to;
    } js[4] = {{"L0 end -> L1 start", 0, 0}, {"L1 start -> L0 end", 0, 0},
                          {"L0 start -> L1 start", 0, 0}, {"L0 start -> L1 end", 0, 0}};
    u32 from[4] = {layer1_start - 200, layer1_start + 100, 1000, 1000};
    u32 to[4] = {layer1_start + 100, layer1_start - 200, layer1_start + 100, end1 - 200};
    for (int j = 0; j < 4; j++) {
        u32 mn = ~0u, mx = 0, sum = 0;
        for (int r = 0; r < 6; r++) {
            rd(from[j], 1);
            if (r)
                DelayThread(1000 + rnd() % 9000);
            u32 t = rd(to[j], 1);
            mn = t < mn ? t : mn;
            mx = t > mx ? t : mx;
            sum += t;
        }
        P("cdseek: layers: %s (%u -> %u): min %u avg %u max %u us\n", js[j].what, from[j], to[j], mn,
            sum / 6, mx);
    }
    seek_from(layer1_start + layer1_size / 2, end1);
}

/* replay: the trace's reads, each after its gap; the times printed after
   the last one (printing between them would change the gaps) */
static const char *trace;
static u32 trace_size;

static void replay(void) {
    if (!trace) {
        P("cdseek: replay: no trace\n");
        return;
    }
    const char *t = trace;
    const char *end = trace + trace_size;
    u64 start = now();
    u32 n = 0, busy = 0, idle = 0;
    static u32 res[4096][3];
    for (const char *p = t; p < end && *p;) {
        u32 v[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) {
            while (p < end && *p == ' ')
                p++;
            while (p < end && *p >= '0' && *p <= '9')
                v[i] = v[i] * 10 + (u32)(*p++ - '0');
        }
        while (p < end && *p && *p != '\n')
            p++;
        if (p < end && *p)
            p++;
        if (!v[1])
            continue;
        if (v[1] > BUF_SECTORS)
            v[1] = BUF_SECTORS;
        if (v[2] >= 100)
            DelayThread(v[2]);
        idle += v[2];
        u32 r = rd(v[0], v[1]);
        busy += r;
        if (n < 4096) {
            res[n][0] = v[0];
            res[n][1] = v[1];
            res[n][2] = r;
        }
        n++;
    }
    u32 all = us(now() - start) / 1000;
    for (u32 i = 0; i < n && i < 4096; i++) {
        printf("P %u %u %u %u\n", i, res[i][0], res[i][1], res[i][2]);
        if ((i & 7) == 7)
            DelayThread(3000); /* udptty */
    }
    P("cdseek: replay: %u reads, drive %u ms, gaps %u ms, all %u ms\n", n, busy / 1000, idle / 1000, all);
}

static u32 hex(const char **p) {
    u32 v = 0;
    for (;; (*p)++) {
        char c = **p;
        if (c >= '0' && c <= '9')
            v = v * 16 + (u32)(c - '0');
        else if (c >= 'a' && c <= 'f')
            v = v * 16 + (u32)(c - 'a' + 10);
        else if (c != 'x')
            return v;
    }
}

int _start(int argc, char **argv) {
    const char *tests = "iutsrkl";
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "trace=", 6)) {
            const char *p = argv[i] + 6;
            trace = (const char *)hex(&p);
            if (*p == ':') {
                p++;
                trace_size = hex(&p);
            }
        } else {
            tests = argv[i];
        }
    }
    buf = AllocSysMemory(0, BUF_SECTORS * 2048, NULL);
    if (!buf) {
        P("cdseek: no memory\n");
        return 1 << 2 | MODULE_NO_RESIDENT_END;
    }
    for (const char *t = tests; *t; t++)
        if (*t == 'c')
            cert = 1;
    u64 t0 = now();
    if (info() < 0) {
        P("cdseek: no readable disc (type %x)\n", disk_type);
        FreeSysMemory(buf);
        return 2 << 2 | MODULE_NO_RESIDENT_END;
    }
    for (const char *t = tests; *t; t++) {
        switch (*t) {
        case 'u': spinup(); break;
        case 't': throughput(); break;
        case 's': seeks(); break;
        case 'r': readahead(); break;
        case 'k': skip(); break;
        case 'l': layers(); break;
        case 'p': replay(); break;
        }
    }
    P("cdseek: end, %u read errors, %u s\n", errors, us(now() - t0) / 1000000);
    FreeSysMemory(buf);
    return (errors ? 3 << 2 : 0) | MODULE_NO_RESIDENT_END;
}
