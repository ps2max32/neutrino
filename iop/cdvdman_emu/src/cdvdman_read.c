#include <xthbase.h>
#include <thevent.h>
#include <thsemap.h>

#include "internal.h"
#include "device.h"
#include "ioplib.h"
#include "cdvdman_read.h"
#include "stream.h"


static int cdrom_rthread_sema;
static unsigned int ReadPos = 0; /* Current buffer offset in 2048-byte sectors. */
static int cdvdman_ReadingThreadID;
#define BOUNCE_BUF_SECTORS 1
static u8 bounce_buf[BOUNCE_BUF_SECTORS * 2048];
volatile unsigned char sync_flag_locked;
static volatile unsigned char shutdown_locked;
// sceCdBreak during a read or seek: it stops, the callback says SCECdFuncBreak
static volatile unsigned char break_req;

//-------------------------------------------------------------------------
void cdvdman_power_off_intr(void)
{
    shutdown_locked = 1;
    iSignalSema(cdrom_rthread_sema);
}

//-------------------------------------------------------------------------
// Drain-and-gate approach adapted from Neutrino PR #213 (dirtrider735).
// In the read thread: no read is active, and shutdown_locked keeps new ones
// away. So the HDD stays idle while it is parked.
static void power_off(void)
{
    iop_library_t *atad = ioplib_getByName("atad\0\0\0\0");
    iop_library_t *dev9 = ioplib_getByName("dev9\0\0\0\0");
    u32 stat;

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

    sceCdPowerOff(&stat);
    SleepThread();
}

//-------------------------------------------------------------------------
static unsigned int cdvdman_read_sectors_end_cb(void *arg)
{
    iSetEventFlag(cdvdman_stat.intr_ef, CDVDEF_READ_END);
    return 0;
}

//-------------------------------------------------------------------------
// Timing of the PS2's disc drive, measured on a SCPH-70004 (a PS2 CD and a
// dual layer PS2 DVD, PTP), with sceCdRead from the IOP:
//
// - Read speed: rises linearly with the lsn. CD: 1372 KiB/s at lsn 0, +6.57
//   KiB/s per 1000 sectors, at most 3000 KiB/s (from lsn ~250000). DVD: 2129
//   KiB/s at lsn 0, +1.62 KiB/s per 1000 sectors; at most 4x (5400 KiB/s).
//   The same with SCECdSpinMax and SCECdSpinNom. Layer 1 (PTP) starts at the
//   inside again, as layer 0.
// - Read-ahead: after a read the drive goes on reading, until 32 sectors are
//   buffered; then it pauses until they are read, and going on costs a short
//   seek (CD ~11 ms, DVD ~30 ms).
// - Sectors read ahead are not free: a read of them takes 1.2 ms for 1 to 4
//   sectors and 1.86 ms for 16, on a CD and a DVD.
// - A read less than 32 sectors past the end of the previous one is read
//   through; any other read seeks: a + b * cbrt(distance in sectors) on
//   average, including the rotational latency. CD: 14.9 ms + 4.41 ms * cbrt,
//   from ~20 ms (the same sector again) to ~320 ms (the whole disc). DVD:
//   59 ms + 2.0 ms * cbrt, ~61 ms to ~320 ms (16% above the seek tests: what
//   a replay of a game's reads on the real drive took). A change of layer
//   adds ~50 ms.
//
// All in IOP clocks (36.864 MHz); integer only, once per read.

#define READ_AHEAD_SECTORS 32

// The shortest read, all of it read ahead: until its first sector, and for each
#define BUFFER_USEC        1160
#define BUFFER_SECTOR_USEC 44

// microseconds to clocks, without overflow up to ~930 s
static u32 usec_to_clocks(u32 usec)
{
    return usec * 36 + (usec * 108) / 125; // * 36.864
}

// Cube root, rounded down (x up to 2^32 - 1)
static u32 icbrt(u32 x)
{
    u32 lo = 0, hi = 1625; // 1625^3 < 2^32 < 1626^3

    while (lo < hi) {
        u32 mid = (lo + hi + 1) / 2;
        if (mid * mid * mid <= x)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static int media_is_cd(void)
{
    return cdvdman_settings.media == SCECdPS2CD || cdvdman_settings.media == SCECdPS2CDDA;
}

// The lsn as a place on its layer: layer 1 (PTP) starts at the inside too
static u32 layer_lsn(u32 lsn)
{
    if (cdvdman_settings.layer1_start != 0 && lsn >= cdvdman_settings.layer1_start)
        return lsn - cdvdman_settings.layer1_start;
    return lsn;
}

static int lsn_layer(u32 lsn)
{
    return cdvdman_settings.layer1_start != 0 && lsn >= cdvdman_settings.layer1_start;
}

// Time to read one sector at this lsn, in microseconds
static u32 usec_per_sector(u32 lsn)
{
    u32 usec;

    lsn = layer_lsn(lsn);
    if (media_is_cd()) {
        // 2000000 / (1372 + 0.006565 * lsn): 2 KiB in us at KiB/s
        usec = 304632214u / (208952u + lsn);
        if (usec < 667) // 3000 KiB/s
            usec = 667;
    } else {
        // 2000000 / (2129 + 0.001621 * lsn)
        usec = (u32)(1233648652u / (1313495u + lsn));
        if (usec < 370) // 4x, 5400 KiB/s
            usec = 370;
    }
    return usec;
}

// Average time to seek from one lsn to another, in microseconds
static u32 seek_usec(u32 from, u32 to)
{
    u32 a = layer_lsn(from), b = layer_lsn(to);
    u32 dist = a > b ? a - b : b - a;
    u32 usec;

    // cbrt(dist * 64) = 4 * cbrt(dist): a quarter step (dist up to 67M)
    u32 c4 = icbrt(dist * 64);
    if (media_is_cd())
        usec = 14900 + (4406 * c4) / 4;
    else
        usec = 59000 + (2004 * c4) / 4;
    if (lsn_layer(from) != lsn_layer(to))
        usec += 50000;
    return usec;
}

// Drive state: what it has read ahead, and whether it goes on
static u32 next_read_lsn;  // the sector after the previous read (the read-ahead's first)
static u32 buffered_base;  // sectors read ahead at clock_fill_start
static u64 clock_fill_start; // since when it reads ahead (when not paused)
static int drive_paused;   // the buffer was full: it waits until it is empty
static int drive_started;
static u32 last_sectors;   // sectors of the previous read

// The time this read takes on the drive, in clocks, and the time per sector
// at its place: what is more than the sectors' read time (a seek) comes
// before the first sector, what is less (read ahead) makes the first ones fast.
// first_usec: the least time until the first sector.
static u32 accurate_read_clocks(u32 lsn, unsigned int sectors, u32 first_usec, u32 *clocks_per_sector)
{
    iop_sys_clock_t sysclock;
    u64 clock_now;
    u32 cps, total;

    GetSystemTime(&sysclock);
    clock_now = (u64)sysclock.hi << 32 | sysclock.lo;

    cps = usec_to_clocks(usec_per_sector(lsn));

    // Sectors the drive has read ahead now
    u32 buffered = buffered_base;
    if (drive_started && !drive_paused && clock_now > clock_fill_start) {
        u64 elapsed = clock_now - clock_fill_start;
        u32 full = (READ_AHEAD_SECTORS - buffered) * cps;
        if (elapsed >= full) {
            // Full: the drive pauses, until the buffer is empty again
            buffered = READ_AHEAD_SECTORS;
            drive_paused = 1;
        } else {
            buffered += (u32)elapsed / cps;
        }
    }

    // On a DVD the same single sector again comes from the drive's buffer; on
    // a CD it costs a seek (lab/SEEK.md)
    int again = !media_is_cd() && drive_started && last_sectors == 1 && lsn + 1 == next_read_lsn;
    if (again || (drive_started && lsn >= next_read_lsn && lsn - next_read_lsn < READ_AHEAD_SECTORS)) {
        // Read through, from the read-ahead's first sector to this read's last
        u32 needed = lsn - next_read_lsn + sectors;
        if (needed <= buffered) {
            // All read ahead: the drive goes on (or stays paused) from here
            total = 0;
            buffered_base = buffered - needed;
            clock_fill_start = clock_now;
        } else {
            total = (needed - buffered) * cps;
            // Paused: going on costs a short seek back to where it stopped
            if (drive_paused)
                total += usec_to_clocks(media_is_cd() ? 11000 : 30000);
            buffered_base = 0;
            drive_paused = 0;
            clock_fill_start = clock_now + total;
        }
    } else {
        cdvdman_stat.status = SCECdStatSeek;
        // Seek from where the drive is now
        u32 from = drive_started ? next_read_lsn + buffered : 0;
        total = usec_to_clocks(seek_usec(from, lsn)) + sectors * cps;
        buffered_base = 0;
        drive_paused = 0;
        clock_fill_start = clock_now + total;
    }

    // At least the time to get them from the drive's buffer
    u32 least = usec_to_clocks(first_usec + BUFFER_SECTOR_USEC * sectors);
    if (total < least) {
        total = least;
        cps = usec_to_clocks(BUFFER_SECTOR_USEC);
    }

    *clocks_per_sector = cps;

    drive_started = 1;
    next_read_lsn = lsn + sectors;
    last_sectors = sectors;

    M_DEBUG("    %s lsn=%lu sectors=%u: %lu clocks, %lu per sector\n", __FUNCTION__, lsn, sectors, total, cps);
    return total;
}

// A broken read or seek: the drive stops where it is, with nothing read ahead
static void drive_broken_at(u32 lsn)
{
    iop_sys_clock_t sysclock;

    GetSystemTime(&sysclock);
    clock_fill_start = (u64)sysclock.hi << 32 | sysclock.lo;
    next_read_lsn = lsn;
    buffered_base = 0;
    drive_paused = 1;
    last_sectors = 0;
}

// A read has ended. A device slower than the drive ends it later than the drive
// would have: the drive did not read ahead in that time. Counted as read-ahead,
// its buffer would seem full, and the next read would pay for a pause that the
// drive never makes, on top of the slow device.
static void drive_read_ended(u32 clocks_late)
{
    clock_fill_start += clocks_late;
}

// After a read the drive goes on until its buffer is full, then it pauses
int cdvdman_drive_reads_ahead(void)
{
    iop_sys_clock_t sysclock;
    u64 clock_now;

    if ((cdvdman_settings.flags & CDVDMAN_COMPAT_FAST_READ) || !drive_started || drive_paused)
        return 0;

    GetSystemTime(&sysclock);
    clock_now = (u64)sysclock.hi << 32 | sysclock.lo;
    return clock_now < clock_fill_start + (READ_AHEAD_SECTORS - buffered_base) * usec_to_clocks(usec_per_sector(next_read_lsn));
}

// The time a seek to lsn takes on the drive, in clocks; the drive then reads
// ahead from lsn, so a read there reads through
static u32 drive_seek_clocks(u32 lsn)
{
    iop_sys_clock_t sysclock;
    u64 clock_now;
    u32 total;

    GetSystemTime(&sysclock);
    clock_now = (u64)sysclock.hi << 32 | sysclock.lo;

    total = usec_to_clocks(seek_usec(drive_started ? next_read_lsn : 0, lsn));
    buffered_base = 0;
    drive_paused = 0;
    clock_fill_start = clock_now + total;
    drive_started = 1;
    next_read_lsn = lsn;
    last_sectors = 0;

    M_DEBUG("    %s lsn=%lu: %lu clocks\n", __FUNCTION__, lsn, total);
    return total;
}

// An N-command on the drive, then its callback (as the drive's interrupt)
static void cdvdman_ncmd_exec(const cdvdman_read_t *req)
{
    u32 clocks = 0;

    if (req->cmd == SCECdFuncSeek) {
        cdvdman_stat.status = SCECdStatSeek;
        if ((cdvdman_settings.flags & CDVDMAN_COMPAT_FAST_READ) == 0)
            clocks = drive_seek_clocks(req->lba);
    }
    if (clocks >= 1000) {
        iop_sys_clock_t TargetTime;

        TargetTime.hi = 0;
        TargetTime.lo = clocks;
        // Cleared before break_req is looked at: a break after it wakes the wait
        ClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_READ_END);
        if (!break_req) {
            SetAlarm(&TargetTime, &cdvdman_read_sectors_end_cb, NULL);
            WaitEventFlag(cdvdman_stat.intr_ef, CDVDEF_READ_END, WEF_AND, NULL);
            if (break_req)
                CancelAlarm(&cdvdman_read_sectors_end_cb, NULL);
        }
    }
    cdvdman_stat.status = (req->cmd == SCECdFuncStop) ? SCECdStatStop : SCECdStatPause;

    // A seek broken by sceCdBreak: the callback says so; SCECdErABRT from
    // IOPRP 2.80 on (lab/BREAK.md)
    int reason = req->cmd;
    if (break_req && req->cmd == SCECdFuncSeek) {
        drive_broken_at(req->lba);
        reason = SCECdFuncBreak;
        if (cdvdman_settings.cdvd_ver == 0 || cdvdman_settings.cdvd_ver >= 0x0223)
            cdvdman_stat.err = SCECdErABRT;
    }
    break_req = 0;

    // The drive is free before the callback: it may issue the next command
    sync_flag_locked = 0;
    SetEventFlag(cdvdman_stat.intr_ef, CDVDEF_MAN_UNLOCKED);
    cdvdman_cb_event(reason);
}

//-------------------------------------------------------------------------
static u32 clocks_since(const iop_sys_clock_t *start)
{
    iop_sys_clock_t now;

    GetSystemTime(&now);
    return now.lo - start->lo;
}

// Sleep until this many clocks after the start, or a break
static void sleep_until(const iop_sys_clock_t *start, u32 clocks_end)
{
    iop_sys_clock_t delay;
    u32 clocks = clocks_since(start);

    if (clocks + 1000 >= clocks_end) // ~27 us: not worth an alarm
        return;

    delay.hi = 0;
    delay.lo = clocks_end - clocks;
    // Cleared before break_req is looked at: a break after it wakes the wait
    ClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_READ_END);
    if (break_req)
        return;
    SetAlarm(&delay, &cdvdman_read_sectors_end_cb, NULL);
    WaitEventFlag(cdvdman_stat.intr_ef, CDVDEF_READ_END, WEF_AND, NULL);
    if (break_req)
        CancelAlarm(&cdvdman_read_sectors_end_cb, NULL);
}

// Sectors per part of a read at the drive's speed
#define PART_SECTORS 8

// The time the device takes for a part of this many sectors, in clocks: an average
static u32 device_clocks[PART_SECTORS + 1];

static u32 device_need(unsigned int sectors)
{
    if (sectors <= PART_SECTORS)
        return device_clocks[sectors];
    return sectors * (device_clocks[PART_SECTORS] / PART_SECTORS);
}

static void device_took(unsigned int sectors, u32 clocks)
{
    u32 average;

    if (sectors > PART_SECTORS)
        return;
    average = device_clocks[sectors];
    if (average == 0)
        average = clocks;
    else if (clocks > average + average / 4)
        clocks = average + average / 4; // a delay now and then counts little
    device_clocks[sectors] = average - average / 4 + clocks / 4;
}

// first_usec: BUFFER_USEC, or 0 when it goes on with the same command
static void cdvdman_read_sectors(u32 lsn, unsigned int sectors, void *buf, u32 first_usec)
{
    unsigned int remaining;
    void *ptr;
    int endOfMedia = 0;
    int timed = 0;
    u32 clocks_total = 0;  // the drive's time for all of it
    u32 clocks_sector = 0; // its time per sector
    u32 clocks_late = 0;   // how far the device is behind the drive
    iop_sys_clock_t start;
    u32 mediaLsnCount = fhi_get_lsn();

    M_DEBUG("    %s lsn=%lu sectors=%u buf=%p\n", __FUNCTION__, lsn, sectors, buf);

    if (mediaLsnCount) {

        // If lsn to read is already bigger error already.
        if (lsn >= mediaLsnCount) {
            M_DEBUG("    %s eom lsn=%d sectors=%d leftsectors=%d MaxLsn=%d \n", __FUNCTION__, lsn, sectors, mediaLsnCount - lsn, mediaLsnCount);
            cdvdman_stat.err = SCECdErIPI;
            return;
        }

        // As per PS2 mecha code continue to read what you can and then signal end of media error.
        if ((lsn + sectors) > mediaLsnCount) {
            M_DEBUG("    %s eom lsn=%d sectors=%d leftsectors=%d MaxLsn=%d \n", __FUNCTION__, lsn, sectors, mediaLsnCount - lsn, mediaLsnCount);
            endOfMedia = 1;
            // Limit how much sectors we can read.
            sectors = mediaLsnCount - lsn;
        }
    }

    if ((cdvdman_settings.flags & CDVDMAN_COMPAT_FAST_READ) == 0) {
        timed = 1;
        GetSystemTime(&start);
        clocks_total = accurate_read_clocks(lsn, sectors, first_usec, &clocks_sector);
    }

    cdvdman_stat.err = SCECdErNO;
    for (ptr = buf, remaining = sectors; remaining > 0;) {
        unsigned int SectorsToRead = remaining;
        u32 clocks_begin = 0;
        u32 clocks_end = 0; // when the drive has this part, after the start

        if (timed) {
            // Parts of 8 sectors, at the drive's speed: a part ends when the
            // drive would have the rest still to read. When the device is
            // behind, also what the drive has read since: larger parts are
            // faster on most devices
            u32 clocks_rest, most = PART_SECTORS + clocks_late / clocks_sector;

            if (SectorsToRead > most)
                SectorsToRead = most;

            clocks_rest = (remaining - SectorsToRead) * clocks_sector;
            if (clocks_rest < clocks_total)
                clocks_end = clocks_total - clocks_rest;

            // Start as late as the device allows, so that no sector is there
            // before the drive has it: some games still use the buffer until
            // then (LEGO Racers 2 sends a sound from it to the SPU2, and reads
            // the next one into it without waiting for the DMA). A device slower
            // than the drive starts earlier, to have all of the read in time
            u32 ahead = device_need(SectorsToRead);
            u32 need = device_need(remaining);
            if (need > clocks_rest + ahead)
                ahead = need - clocks_rest;
            if (ahead < clocks_end)
                sleep_until(&start, clocks_end - ahead);
            clocks_begin = clocks_since(&start);
        }

        if (break_req) {
            // sceCdBreak: the drive stops here, the sectors read stay
            drive_broken_at(lsn);
            cdvdman_stat.err = SCECdErABRT;
            return;
        }

        cdvdman_stat.status = SCECdStatRead; // a seek ends before the first sector
        cdvdman_stat.err = fhi_read_sectors(lsn, ptr, SectorsToRead);
        if (cdvdman_stat.err != SCECdErNO)
            break;

        /* PS2LOGO Decryptor algorithm; based on misfire's code (https://github.com/mlafeldt/ps2logo)
           The PS2 logo is stored within the first 12 sectors, scrambled.
           This algorithm exploits the characteristic that the value used for scrambling will be recorded,
           when it is XOR'ed against a black pixel. The first pixel is black, hence the value of the first byte
           was the value used for scrambling. */
        if (lsn < 13) {
            u32 j;
            u8 *logo = (u8 *)ptr;
            static u8 key = 0;
            if (lsn == 0) // First sector? Copy the first byte as the value for unscrambling the logo.
                key = logo[0];
            if (key != 0) {
                for (j = 0; j < (SectorsToRead * 2048); j++) {
                    logo[j] ^= key;
                    logo[j] = (logo[j] << 3) | (logo[j] >> 5);
                }
            }
        }

        ptr = (void *)((u8 *)ptr + (SectorsToRead * 2048));
        remaining -= SectorsToRead;
        lsn += SectorsToRead;
        ReadPos += SectorsToRead * 2048;

        if (timed) {
            // Counted from the start of the read: a slow part is made up for
            // by the next ones
            u32 clocks = clocks_since(&start);

            device_took(SectorsToRead, clocks - clocks_begin);
            clocks_late = clocks > clocks_end ? clocks - clocks_end : 0;
            if (remaining == 0)
                sleep_until(&start, clocks_end);
        }
    }

    if (timed)
        drive_read_ended(clocks_late);

    // If we had a read that went past the end of media, after reading what we can, set the end of media error.
    if (endOfMedia) {
        cdvdman_stat.err = SCECdErEOM;
    }
}

//-------------------------------------------------------------------------
// Same as cdvdman_read_sectors, but uses a bounce buffer for alignment
static void cdvdman_read_sectors_bounce(u32 lsn, u32 sectors, u16 sector_size, void *buf)
{
    // OPL only has 2048 bytes no matter what. For other sizes we have to copy to the offset and prepoluate the sector header data (the extra bytes.)
    u32 offset = 0;

    if (sector_size == 2340)
        offset = 12; // head - sub - data(2048) -- edc-ecc

    buf = (void *)PHYSADDR(buf);

    // For transfers to unaligned buffers, a double-copy is required to avoid stalling the device's DMA channel.

    u32 nsectors, nbytes;
    u32 rpos = lsn;

    while (sectors > 0) {
        nsectors = sectors;
        if (nsectors > BOUNCE_BUF_SECTORS)
            nsectors = BOUNCE_BUF_SECTORS;

        // For other sizes we can only read one sector at a time.
        // There are only very few games (CDDA games, EA Tiburon) that will be affected
        if (sector_size != 2048)
            nsectors = 1;

        cdvdman_read_sectors(rpos, nsectors, bounce_buf, rpos == lsn ? BUFFER_USEC : 0);
        if (cdvdman_stat.err == SCECdErABRT)
            break;

        rpos += nsectors;
        sectors -= nsectors;
        nbytes = nsectors * sector_size;

        // Only the 2048 data bytes are known: what follows them in a 2328 or
        // 2340-byte sector (EDC, ECC) is 0
        memcpy((u8 *)buf + offset, bounce_buf, nsectors * 2048);
        if (sector_size != 2048)
            memset((u8 *)buf + offset + 2048, 0, sector_size - offset - 2048);

        // For these custom sizes we need to manually fix the header.
        // For 2340 we have 12bytes. 4 are position.
        if (sector_size == 2340) {
            u8 *header = (u8 *)buf;
            // position.
            sceCdlLOCCD p;
            sceCdIntToPos(rpos - 1, &p); // to get current pos.
            header[0] = p.minute;
            header[1] = p.second;
            header[2] = p.sector;
            header[3] = 2; // mode 2, as all sectors of a PS2 CD

            // Subheader and copy of subheader.
            header[4] = header[8] = 0;
            header[5] = header[9] = 0;
            header[6] = header[10] = 0x8;
            header[7] = header[11] = 0;
        }

        buf = (void *)((u8 *)buf + nbytes);
    }
}

//--------------------------------------------------------------
// Higher than the game's threads: some of them wait for a read in a loop
// without sleeping, and the read would never end
#define READ_THREAD_PRIORITY 8

// YIELD_CB: at most 1ms of the 36.864MHz system clock
#define YIELD_MAX 36864

static unsigned int yield_end(void *args)
{
    iChangeThreadPriority(cdvdman_ReadingThreadID, READ_THREAD_PRIORITY);
    return YIELD_MAX; // again, until it is cancelled
}

// Compatibility flag YIELD_CB, before the callback of a read.
//
// The drive reads by DMA, so the game's threads run during a read. Here the
// read takes the IOP's CPU: they fall behind, and would catch up just when the
// callback interrupts them. Guitar Hero III's sound module (MSTREAM.IRX)
// shares the callback with its movie reader and takes it for its own when it
// comes at the wrong moment; the movie then waits forever.
//
// So let the threads that wait for the CPU run first: below them, this thread
// goes on when they all sleep. The limit is for a thread that does not sleep
// until its read is done (the same module, for its own reads).
static void yield_to_game(void)
{
    iop_sys_clock_t max = {YIELD_MAX, 0};

    if (SetAlarm(&max, &yield_end, NULL) != 0)
        return;
    ChangeThreadPriority(TH_SELF, 125);
    CancelAlarm(&yield_end, NULL);
    ChangeThreadPriority(TH_SELF, READ_THREAD_PRIORITY);
}

static void cdvdman_read_thread(void *args)
{
    cdvdman_read_t req;

    while (1) {
        WaitSema(cdrom_rthread_sema);
        if (shutdown_locked)
            power_off();
        memcpy(&req, &cdvdman_stat.req, sizeof(req));

        M_DEBUG("  %s() [%d, %d, %d, %08x, %d]\n", __FUNCTION__, (int)req.lba, (int)req.sectors, (int)req.sector_size, (int)req.buf, (int)req.source);

        if (req.cmd != 0) {
            cdvdman_ncmd_exec(&req);
            continue;
        }

        cdvdman_stat.status = SCECdStatRead;
        if (((u32)(req.buf)&3) || (req.sector_size != 2048))
            cdvdman_read_sectors_bounce(req.lba, req.sectors, req.sector_size, req.buf);
        else
            cdvdman_read_sectors(req.lba, req.sectors, req.buf, BUFFER_USEC);
        ReadPos = 0; /* Reset the buffer offset indicator. */
        cdvdman_stat.status = SCECdStatPause;

        M_DEBUG("  %s() read done, callback and unlock...\n", __FUNCTION__);

        if (req.source == ECS_STREAMING) {
            int err = cdvdman_stat.err;
            u32 end = fhi_get_lsn();

            // A fill that runs past the end of the disc reads what is there
            // and zeros after it. Without an error: the stream re-reads a
            // failed fill forever, so the reader would never get the last
            // sectors (Mace Griffin's last movie ends 6 sectors before the
            // end of the disc). The game works on a PS2.
            if (end != 0 && req.lba + req.sectors > end &&
                (err == SCECdErEOM || err == SCECdErIPI)) {
                u32 valid = req.lba < end ? end - req.lba : 0;
                memset((u8 *)req.buf + valid * 2048, 0, (req.sectors - valid) * 2048);
                err = cdvdman_stat.err = SCECdErNO;
            }

            // A stream fill: the user callback per version, then its engine
            if (stm_cb_per_fill())
                cdvdman_cb_event(SCECdFuncRead);
            else
                cdvdman_read_unlock();
            stm_fill_done(req.owner, err);
            continue;
        }

        if ((cdvdman_settings.flags & CDVDMAN_COMPAT_YIELD_CB) && req.source == ECS_EXTERNAL && cdvdman_has_callback())
            yield_to_game();

        // A read broken by sceCdBreak (also one that had just ended): its
        // callback says SCECdFuncBreak, in every version (lab/BREAK.md)
        if (break_req) {
            break_req = 0;
            cdvdman_stat.err = SCECdErABRT;
            cdvdman_read_unlock();
            cdvdman_cb_event(SCECdFuncBreak);
            continue;
        }

        // As tested on official IOPRP images from original BIOS to IOPRP300
        // All sceCdRead reads perform a callback
        // After (and during) this callback from interrupt, new reads can be issued
        cdvdman_cb_event(SCECdFuncRead);

        M_DEBUG("  %s() done\n", __FUNCTION__);
    }
}

//-------------------------------------------------------------------------
static int cdvdman_read_request(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode, enum ECallSource source, void *owner);

int sceCdRead_internal(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode, enum ECallSource source)
{
    return cdvdman_read_request(lsn, sectors, buf, mode, source, NULL);
}

int cdvdman_read_stream(u32 lsn, u32 sectors, void *buf, void *owner)
{
    return cdvdman_read_request(lsn, sectors, buf, NULL, ECS_STREAMING, owner);
}

void cdvdman_read_unlock(void)
{
    sync_flag_locked = 0;
    SetEventFlag(cdvdman_stat.intr_ef, CDVDEF_MAN_UNLOCKED);
}

// 100us of the 36.864MHz system clock
#define CMD_START_DELAY 3687

static unsigned int cdvdman_start_alarm(void *args)
{
    iSignalSema(cdrom_rthread_sema);
    return 0;
}

// Let the read thread execute the command in cdvdman_stat.req.
//
// The real CDVDMAN writes the command to the drive and returns: the caller
// keeps the CPU, and the drive is done long after that. The read thread has a
// high priority: woken here it would take the CPU from the caller inside its
// call, and the caller may not get it back before the command is done, when
// other threads are busy. Its callback then comes before the call returned,
// which some games cannot handle (Neversoft's FILEIO.IRX of Guitar Hero III
// marks itself busy during sceCdRead, a callback at that time reads no
// further: loading never ends). So with a callback, and called from a thread,
// the command starts a little later
static void cdvdman_start_command(int intct, enum ECallSource source)
{
    iop_sys_clock_t delay = {CMD_START_DELAY, 0};

    if (intct)
        iSignalSema(cdrom_rthread_sema);
    else if (source != ECS_EXTERNAL || !cdvdman_has_callback() || SetAlarm(&delay, &cdvdman_start_alarm, NULL) != 0)
        SignalSema(cdrom_rthread_sema);
}

static int cdvdman_read_request(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode, enum ECallSource source, void *owner)
{
    int OldState;
    u16 sector_size = 2048;
    int intct = QueryIntrContext();

#ifdef DEBUG
    if (mode != NULL)
        M_DEBUG("%s(%d, %d, %08x, {%d, %d, %d}, %d) ic=%d\n", __FUNCTION__, (int)lsn, (int)sectors, (int)buf, mode->trycount, mode->spindlctrl, mode->datapattern, (int)source, intct);
    else
        M_DEBUG("%s(%d, %d, %08x, NULL, %d) ic=%d\n", __FUNCTION__, (int)lsn, (int)sectors, (int)buf, (int)source, intct);
#endif

    // Is is NULL in our emulated cdvdman routines so check if valid.
    if (mode) {
        // 0 is 2048
        if (mode->datapattern == SCECdSecS2328)
            sector_size = 2328;

        if (mode->datapattern == SCECdSecS2340)
            sector_size = 2340;
    }

    //
    // Atomically add a new read request
    //
    CpuSuspendIntr(&OldState);
    {
        if (shutdown_locked || sync_flag_locked) {
            CpuResumeIntr(OldState);
            M_DEBUG("%s: exiting (read or shutdown locked)...\n", __FUNCTION__);
            return 0;
        }

        if (intct)
            iClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_MAN_UNLOCKED);
        else
            ClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_MAN_UNLOCKED);

        sync_flag_locked = 1;
        break_req = 0;

        cdvdman_stat.req.lba = lsn;
        cdvdman_stat.req.sectors = sectors;
        cdvdman_stat.req.sector_size = sector_size;
        cdvdman_stat.req.buf = buf;
        cdvdman_stat.req.source = source;
        cdvdman_stat.req.owner = owner;
        cdvdman_stat.req.cmd = 0;
    }
    CpuResumeIntr(OldState);

    //
    // Wake up read thread for processing the read request
    //
    //M_DEBUG("%s: waking up thread...\n", __FUNCTION__);
    cdvdman_start_command(intct, source);
    //M_DEBUG("%s: waking up thread...done\n", __FUNCTION__);

    return 1;
}

//-------------------------------------------------------------------------
int cdvdman_ncmd(int func, u32 lsn)
{
    int OldState;
    int intct = QueryIntrContext();

    M_DEBUG("%s(%d, %d) ic=%d\n", __FUNCTION__, func, (int)lsn, intct);

    CpuSuspendIntr(&OldState);
    if (shutdown_locked || sync_flag_locked) {
        CpuResumeIntr(OldState);
        return 0;
    }
    if (intct)
        iClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_MAN_UNLOCKED);
    else
        ClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_MAN_UNLOCKED);
    sync_flag_locked = 1;
    break_req = 0;
    cdvdman_stat.req.lba = lsn;
    cdvdman_stat.req.sectors = 0;
    cdvdman_stat.req.buf = NULL;
    cdvdman_stat.req.source = ECS_EXTERNAL;
    cdvdman_stat.req.cmd = func;
    cdvdman_stat.req.owner = NULL;
    CpuResumeIntr(OldState);

    cdvdman_start_command(intct, ECS_EXTERNAL);
    return 1;
}

//-------------------------------------------------------------------------
void cdvdman_read_init()
{
    iop_thread_t thread_param;
    iop_sema_t smp;

    smp.initial = 0;
    smp.max = 1;
    smp.attr = 0;
    smp.option = 0;
    cdrom_rthread_sema = CreateSema(&smp);

    cdvdman_stat.status = SCECdStatPause;
    cdvdman_stat.err = SCECdErNO;

    thread_param.thread = &cdvdman_read_thread;
    thread_param.stacksize = 0x1000;
    thread_param.priority = READ_THREAD_PRIORITY;
    thread_param.attr = TH_C;
    thread_param.option = 0xABCD0000;
    cdvdman_ReadingThreadID = CreateThread(&thread_param);
    StartThread(cdvdman_ReadingThreadID, NULL);
}

//-------------------------------------------------------------------------
// Exported API function
u32 sceCdGetReadPos(void)
{
    M_DEBUG("%s() = %d\n", __FUNCTION__, ReadPos);

    return ReadPos;
}

//-------------------------------------------------------------------------
// sceCdBreak with a command running: it stops at the next step (8 sectors,
// or the seek), then its callback says SCECdFuncBreak. Never blocks: from a
// thread, with interrupts off or from an interrupt. 0: not breakable here
// (a stream fill: the stream engine stops those itself; cdvdman's own
// reads for sceCdSearchFile).
int cdvdman_break_running(void)
{
    int OldState;
    int intct = QueryIntrContext();
    int ret = 1;

    CpuSuspendIntr(&OldState);
    if (!sync_flag_locked)
        ret = -1;
    else if (cdvdman_stat.req.source == ECS_STREAMING || cdvdman_stat.req.source == ECS_SEARCHFILE)
        ret = 0;
    else
        break_req = 1;
    CpuResumeIntr(OldState);

    if (ret == 1) {
        if (intct)
            iSetEventFlag(cdvdman_stat.intr_ef, CDVDEF_READ_END);
        else
            SetEventFlag(cdvdman_stat.intr_ef, CDVDEF_READ_END);
    }
    return ret;
}
