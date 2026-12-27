/*
 * smb_fhi.irx: the File Handle Interface on an SMB share, for the emulators
 * in the game. The loader fills in the path and size of each file. After
 * every IOP reboot a thread connects again and reopens them, and until it
 * has fhi_size() is 0, which cdvdman_emu waits on.
 *
 * Arguments: ip= mask= gw= srv= user= pass= share=
 */
#include <fcntl.h>
#include <irx.h>
#include <loadcore.h>
#include <stdio.h>
#include <thbase.h>
#include <thsemap.h>

#include "usmb2.h"
#include "ps2iop-compat.h"
#include "smb_conn.h"
#include "fhi_smb_config.h"
#ifdef USMB2_STATS
#include <sysclib.h>
#include "slip.h"
/* ministack's UDP, without its headers, which clash with usmb2's */
void udp_packet_init(void *pkt, uint32_t ip_dst, uint16_t port_dst);
int udp_packet_send_ll(void *socket, void *pkt, uint16_t pktdatasize, const void *data, uint16_t datasize);

/*
 * Every 128 reads, a line of averages in microseconds goes out as a UDP
 * broadcast to port 18194, as udptty's does.
 */
static struct {
        uint32_t n, bytes, last_exit, gap, pre, first, stream, wake, post, total, max;
} rs;
static uint32_t st_pkt[11]; /* a udp_packet_t: ethernet, IP and UDP headers and 2 bytes */
static int st_init;

#define US(t) ((t) / rs.n * 125 / 4608)

static void st_read(uint32_t entry, uint32_t bytes)
{
        uint32_t exit = usmb2_now();
        char line[256];
        int len;

        if (rs.last_exit) {
                rs.gap += entry - rs.last_exit;
        }
        rs.last_exit = exit;
        rs.n++;
        rs.bytes += bytes;
        if (usmb2_stats.first && usmb2_stats.done) {
                rs.pre += usmb2_stats.sent - entry;
                rs.first += usmb2_stats.first - usmb2_stats.sent;
                rs.stream += usmb2_stats.done - usmb2_stats.first;
                rs.wake += usmb2_stats.wake - usmb2_stats.done;
                rs.post += exit - usmb2_stats.wake;
        }
        rs.total += exit - entry;
        if (exit - entry > rs.max) {
                rs.max = exit - entry;
        }
        if (rs.n < 128) {
                return;
        }
        len = sprintf(line, "n %u avg %u B: read %u max %u | gap %u | pre %u first %u stream %u wake %u post %u | "
                      "segs/read %u.%u direct %u.%u ooo %u cb/seg %u copy %u ack %u\n",
                      (unsigned)rs.n, (unsigned)(rs.bytes / rs.n), (unsigned)US(rs.total), (unsigned)(rs.max * 125 / 4608),
                      (unsigned)US(rs.gap), (unsigned)US(rs.pre), (unsigned)US(rs.first), (unsigned)US(rs.stream),
                      (unsigned)US(rs.wake), (unsigned)US(rs.post),
                      (unsigned)(usmb2_stats.segs / rs.n), (unsigned)(usmb2_stats.segs * 10 / rs.n % 10),
                      (unsigned)(usmb2_stats.direct / rs.n), (unsigned)(usmb2_stats.direct * 10 / rs.n % 10), (unsigned)usmb2_stats.ooo,
                      (unsigned)(usmb2_stats.segs ? usmb2_stats.cb / usmb2_stats.segs * 125 / 4608 : 0),
                      (unsigned)(usmb2_stats.segs ? usmb2_stats.copy / usmb2_stats.segs * 125 / 4608 : 0),
                      (unsigned)(usmb2_stats.segs ? usmb2_stats.ack / usmb2_stats.segs * 125 / 4608 : 0));
        if (!st_init) {
                udp_packet_init(st_pkt, 0xffffffff, 18194);
                ((uint16_t *)st_pkt)[21] = 0x2020;
                st_init = 1;
        }
        {
                uint32_t sock[3] = {0, 0, 0}; /* a udp_socket_t nobody answers */
                udp_packet_send_ll(sock, st_pkt, 2, line, len);
        }
        memset(&rs, 0, sizeof(rs));
        rs.last_exit = usmb2_now();
        usmb2_stats.segs = usmb2_stats.direct = usmb2_stats.ooo = usmb2_stats.cb = usmb2_stats.copy = usmb2_stats.ack = 0;
}
#endif

IRX_ID("smb_fhi", 1, 0);

/* Module settings - populated by EE loader via MODULE_SETTINGS_MAGIC scan */
struct fhi_smb fhi = {MODULE_SETTINGS_MAGIC};

static uint8_t *fids[FHI_MAX_FILES];
static volatile int ready;
static int sema;

extern struct irx_export_table _exp_fhi __attribute__((section("data")));

uint32_t fhi_size(int file_handle)
{
        if (!ready || file_handle < 0 || file_handle >= FHI_MAX_FILES || fids[file_handle] == NULL) {
                return 0;
        }
        return fhi.file[file_handle].size / 512;
}

int fhi_read(int file_handle, void *buffer, unsigned int sector_start, unsigned int sector_count)
{
        int i, rc = -1;

        if (fhi_size(file_handle) == 0) {
                return 0;
        }
#ifdef USMB2_STATS
        uint32_t entry = usmb2_now();
#endif
        WaitSema(sema);
        for (i = 0; i < 3 && rc != sector_count * 512; i++) {
                rc = smb_pread(fids[file_handle], buffer, sector_count * 512, (uint64_t)sector_start * 512);
        }
        SignalSema(sema);
#ifdef USMB2_STATS
        st_read(entry, sector_count * 512);
#endif
        if (rc != sector_count * 512) {
                printf("smb_fhi: read of %u sectors at %u failed\n", sector_count, sector_start);
                return 0;
        }
        return sector_count;
}

int fhi_write(int file_handle, const void *buffer, unsigned int sector_start, unsigned int sector_count)
{
        int rc;

        if (file_handle < 0 || file_handle >= FHI_MAX_FILES ||
            fids[file_handle] == NULL || sector_count == 0 ||
            fhi_size(file_handle) == 0) {
                return 0;
        }
        WaitSema(sema);
        rc = smb_pwrite(fids[file_handle], buffer, sector_count * 512,
                        (uint64_t)sector_start * 512);
        SignalSema(sema);
        if (rc != sector_count * 512) {
                printf("smb_fhi: write of %u sectors at %u failed\n", sector_count, sector_start);
                return 0;
        }
        return sector_count;
}

/* Opens every configured file. 0 if all of them opened */
static int open_files(void)
{
        int i;

        for (i = 0; i < FHI_MAX_FILES; i++) {
                if (fhi.file[i].path[0] == 0) {
                        continue;
                }
                fids[i] = smb_open(fhi.file[i].path,
                           i == FHI_FID_CDVD || i == FHI_FID_ATA0ID
                               ? O_RDONLY
                               : O_RDWR);
                if (fids[i] == NULL) {
                        printf("smb_fhi: open %s failed\n", fhi.file[i].path);
                        return -1;
                }
        }
        return 0;
}

/* Drops the file ids and the connection, before connecting again */
static void drop_connection(void)
{
        int i;

        for (i = 0; i < FHI_MAX_FILES; i++) {
                if (fids[i]) {
                        free(fids[i]);
                        fids[i] = NULL;
                }
        }
        if (smb) {
                free(smb);
                smb = NULL;
        }
}

/*
 * Connects and opens the files, and starts again with a new connection until
 * all of them are open: the server or network may come back, and until then
 * cdvdman_emu waits on fhi_size().
 */
static void connect_thread(void *arg)
{
        while (smb_connect() || open_files()) {
                drop_connection();
                DelayThread(1000 * 1000);
        }
        ready = 1;
}

int _start(int argc, char *argv[])
{
        iop_thread_t thread = { TH_C, 0, connect_thread, 0x800, 0x40 };
        iop_sema_t s = { 0, 0, 1, 1 };
        int tid;

        smb_args(argc, argv);
        sema = CreateSema(&s);
        if (sema < 0 || RegisterLibraryEntries(&_exp_fhi) != 0) {
                return MODULE_NO_RESIDENT_END;
        }
        tid = CreateThread(&thread);
        if (tid < 0 || StartThread(tid, NULL) < 0) {
                return MODULE_NO_RESIDENT_END;
        }
        return MODULE_RESIDENT_END;
}
