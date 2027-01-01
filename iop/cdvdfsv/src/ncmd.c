/*
  Copyright 2009, jimmikaelkael
  Licenced under Academic Free License version 3.0
  Review open-ps2-loader README & LICENSE files for further details.
*/

#include "cdvdfsv-internal.h"

typedef struct
{
    u32 lsn;
    u32 sectors;
    void *buf;
    sceCdRMode mode;
    void *eeaddr1;
    void *eeaddr2;
} RpcCdvd_t;

typedef struct
{
    u32 lsn;      // sector location to start reading from
    u32 sectors;  // number of sectors to read
    void *buf;    // buffer address to read to ( bit0: 0=EE, 1=IOP )
} RpcCdvdchain_t; // (EE addresses must be on 64byte alignment)

typedef struct
{ // size = 144
    u32 b1len;
    u32 b2len;
    void *pdst1;
    void *pdst2;
    u8 buf1[64];
    u8 buf2[64];
} cdvdfsv_readee_t;


static SifRpcServerData_t cdvdNcmds_rpcSD;
static u8 cdvdNcmds_rpcbuf[1024];
volatile int ncmd_busy;

static void *cbrpc_cdvdNcmds(int fno, void *buf, int size);
static inline int cdvd_readee(RpcCdvd_t *r);
static inline int cdvd_readiopm(RpcCdvd_t *r);
static inline int cdvd_readchain(RpcCdvdchain_t *ch);
static inline int rpcNCmd_cdreadDiskID(void *buf);
static inline int rpcNCmd_cdgetdisktype(void *buf);

enum CD_NCMD_CMDS {
    CD_NCMD_READ = 1,
    CD_NCMD_CDDAREAD,
    CD_NCMD_DVDREAD,
    CD_NCMD_GETTOC,
    CD_NCMD_SEEK,
    CD_NCMD_STANDBY,
    CD_NCMD_STOP,
    CD_NCMD_PAUSE,
    CD_NCMD_STREAM,
    CD_NCMD_CDDASTREAM,
    CD_NCMD_NCMD = 0x0C,
    CD_NCMD_READIOPMEM,
    CD_NCMD_DISKREADY,
    CD_NCMD_READCHAIN,
    CD_NCMD_READDISKID = 0x11,
    CD_NCMD_DISKTYPE = 0x17,

    CD_NCMD_COUNT
};

enum CDVD_ST_CMDS {
    CDVD_ST_CMD_START = 1,
    CDVD_ST_CMD_READ,
    CDVD_ST_CMD_STOP,
    CDVD_ST_CMD_SEEK,
    CDVD_ST_CMD_INIT,
    CDVD_ST_CMD_STAT,
    CDVD_ST_CMD_PAUSE,
    CDVD_ST_CMD_RESUME,
    CDVD_ST_CMD_SEEKF
};

//--------------------------------------------------------------
// Read sectors for the EE, when the drive is free. 0 = the game stopped the read
static int read_disc(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode)
{
    if (sceCdGetError() == SCECdErABRT)
        return 0;
    while (sceCdRead(lsn, sectors, buf, mode) == 0)
        DelayThread(10000);
    sceCdSync(0);
    return 1;
}

// How many sectors the module neutrino replaces reads at once, from lsn
static u32 readee_part(u32 lsn, u32 sectors, int first)
{
    if (fsv_ver >= 0x0220 || sectors <= 16) // IOPRP 2.60 and later: all
        return sectors;
    if (fsv_ver >= 0x0216 && first) // 2.34 - 2.55: first up to a DVD's 16-sector block
        return 16 - (lsn & 15);
    return 16;
}

//--------------------------------------------------------------
// Read disc data to EE memory, with the same reads as the real modules
// (lab/CDVDFSV.md, "EE reads to unaligned buffers"). To an aligned buffer: the
// sectors asked for. To another one, the EE library copies the bytes before and
// after the aligned part itself, from the record at eeaddr1. They take a read of
// their own: the first two sectors, then all of them (in parts, each with the
// first sector of the next one), then the last sector. Never a sector that was
// not asked for: at the end of the disc there is none.
static inline int cdvd_readee(RpcCdvd_t *r)
{
    u8 curlsn_buf[16];
    cdvdfsv_readee_t readee;
    sceCdRMode mode = r->mode;
    // Up to module version 0x105 (the ROM's and IOPRP 1.40) the aligned part
    // starts at 16 bytes, not 64, and the record has room for that only: buf2
    // comes right after 16 bytes of buf1
    const u32 align = (fsv_ver < 0x0200) ? 16 : 64;
    u8 *buf2 = readee.buf1 + align;
    u32 sector_size = 2048;
    u32 bufsectors, nbytes, ee_seg, dst;
    u32 pos, end;        // bytes of this read: the next to send, and where the aligned part ends
    u32 lsn, left, held; // next sector to send, sectors from there, and whether it is in the buffer
    u32 part;            // sectors this part still has to read
    int first;

    //M_DEBUG("%s %d %d @0x%X -> 0x%X / 0x%X)\n", __FUNCTION__, r->lsn, r->sectors, r->buf, r->eeaddr1, r->eeaddr2);

    if (r->sectors == 0)
        return 0;

    if (mode.datapattern == SCECdSecS2328)
        sector_size = 2328;
    if (mode.datapattern == SCECdSecS2340)
        sector_size = 2340;
    bufsectors = (cdvdfsv_size - 64) / sector_size;
    nbytes     = r->sectors * sector_size;

    // The EE side of sceCdRead copies the unaligned head/tail fragments itself, by writing
    // through pdst1/pdst2. Keep them in the caller's address segment, like the original
    // cdvdfsv does: for a buffer in the uncached mirror (0x20000000) a masked pointer makes
    // the EE write the fragments through the data cache, and the later write-back of those
    // cache lines overwrites what the game has stored uncached next to them in the meantime.
    ee_seg = (u32)r->buf & 0xe0000000;
    dst    = (u32)r->buf & 0x1fffffff;

    readee.b1len = (align - dst) & (align - 1);
    readee.b2len = (dst + nbytes) & (align - 1);
    readee.pdst1 = (void *)(dst | ee_seg);
    readee.pdst2 = (void *)((dst + nbytes - readee.b2len) | ee_seg);

    sceCdDiskReady(0);

    if (readee.b1len) {
        if (!read_disc(r->lsn, (r->sectors > 1) ? 2 : 1, cdvdfsv_buf, &mode))
            goto done;
        memcpy(readee.buf1, cdvdfsv_buf, readee.b1len);
    }

    pos   = readee.b1len;
    end   = nbytes - readee.b2len;
    lsn   = r->lsn;
    left  = r->sectors;
    held  = 0;
    part  = 0;
    first = 1;
    while (pos < end) {
        u32 start = (lsn - r->lsn) * sector_size; // first byte in the buffer
        u8 *data  = cdvdfsv_buf + ((start - pos) & 63); // what is sent must be aligned here too
        u32 n, have, size, used;

        if (part == 0) {
            part = readee_part(lsn, left, first);
            if (part < left && (readee.b1len | readee.b2len))
                part++; // the last bytes of this part are in the next sector
            first = 0;
        }
        n = bufsectors - held;
        if (n > part)
            n = part;
        if (part - n == 1 && n > 1)
            n--; // no part ends with a read of one sector: the drive has that one at once when it is read again
        if (!read_disc(lsn + held, n, data + held * sector_size, &mode))
            goto done;
        part -= n;
        have = held + n;

        size = start + have * sector_size;
        if (size > end)
            size = end;
        size = (size - pos) & ~(align - 1);
        sysmemSendEE(data + (pos - start), (void *)(dst + pos), size);
        pos += size;

        // On with the sector that has the next byte: from the buffer, or read
        // again when a new part starts there
        used = (pos - start) / sector_size;
        held = (part != 0) ? have - used : 0;
        if (held) {
            u32 next = start + used * sector_size;
            memcpy(cdvdfsv_buf + ((next - pos) & 63), data + used * sector_size, held * sector_size);
        }
        lsn += used;
        left -= used;
    }

    if (readee.b2len) {
        if (!read_disc(r->lsn + r->sectors - 1, 1, cdvdfsv_buf, &mode))
            goto done;
        memcpy(buf2, cdvdfsv_buf + sector_size - readee.b2len, readee.b2len);
    }

done:
    memset(curlsn_buf, 0, sizeof(curlsn_buf));
    *(u32 *)curlsn_buf = nbytes;
    sysmemSendEE2(&readee, (void *)((u32)r->eeaddr1 & 0x1fffffff), 16 + 2 * align,
                  curlsn_buf, (void *)((u32)r->eeaddr2 & 0x1fffffff), 16);
    return nbytes;
}

static inline int cdvd_readiopm(RpcCdvd_t *r)
{
    u32 readpos;

    M_DEBUG("%s\n", __FUNCTION__);

    while (sceCdRead(r->lsn, r->sectors, r->buf, NULL) == 0)
        DelayThread(10000);

    while (sceCdSync(1)) {
        readpos = sceCdGetReadPos();
        sysmemSendEE(&readpos, r->eeaddr2, sizeof(readpos));
        DelayThread(8000);
    }

    return 1;
}

//-------------------------------------------------------------------------
static inline int cdvd_readchain(RpcCdvdchain_t *ch)
{
    int i;
    u32 nsectors, tsectors, lsn, addr, readpos;
    RpcCdvdchain_t *ch_base = ch; // entry [65] holds the readpos EE address

    M_DEBUG("%s\n", __FUNCTION__);

    for (i = 0, readpos = 0; i < 64; i++, ch++) {

        if ((ch->lsn == -1) || (ch->sectors == -1) || ((u32)ch->buf == -1))
            break;

        lsn = ch->lsn;
        tsectors = ch->sectors;
        addr = (u32)ch->buf & 0xfffffffc;

        if ((u32)ch->buf & 1) { // IOP addr
            while (sceCdRead(lsn, tsectors, (void *)addr, NULL) == 0)
                DelayThread(10000);
            sceCdSync(0);

            readpos += tsectors * 2048;
        } else { // EE addr
            while (tsectors > 0) {
                nsectors = (tsectors > cdvdfsv_sectors) ? cdvdfsv_sectors : tsectors;

                while (sceCdRead(lsn, nsectors, cdvdfsv_buf, NULL) == 0)
                    DelayThread(10000);
                sceCdSync(0);
                sysmemSendEE(cdvdfsv_buf, (void *)addr, nsectors * 2048);

                lsn += nsectors;
                tsectors -= nsectors;
                addr += nsectors * 2048;
                readpos += nsectors * 2048;
            }
        }

        // The pointer to the read position variable within EE RAM is stored at ((RpcCdvdchain_t *)buf)[65].sectors.
        sysmemSendEE(&readpos, (void *)ch_base[65].sectors, sizeof(readpos));
    }

    return 1;
}

//-------------------------------------------------------------------------
static inline int rpcNCmd_cdreadDiskID(void *buf)
{
    M_DEBUG("%s\n", __FUNCTION__);

    u8 *p = (u8 *)buf;
    memset(p, 0, 10);
    return sceCdReadDiskID((unsigned int *)&p[4]);
}

//-------------------------------------------------------------------------
static inline int rpcNCmd_cdgetdisktype(void *buf)
{
    M_DEBUG("%s\n", __FUNCTION__);

    u8 *p = (u8 *)buf;
    *(int *)&p[4] = sceCdGetDiskType();
    return 1;
}

//-------------------------------------------------------------------------
static void *cbrpc_cdvdNcmds(int fno, void *buf, int size)
{ // CD NCMD RPC callback
    int sc_param;
    int result = 0; // error

    M_DEBUG("%s(%d, 0x%X, %d)\n", __FUNCTION__, fno, buf, size);

    ncmd_busy = 1;
    sceCdSC(CDSC_IO_SEMA, &fno);

    switch (fno) {
        case CD_NCMD_READ:
        case CD_NCMD_CDDAREAD:
        case CD_NCMD_DVDREAD:
            result = cdvd_readee((RpcCdvd_t *)buf);
            break;
        case CD_NCMD_GETTOC:
            u32 eeaddr = *(u32 *)buf;
            M_DEBUG("cbrpc_cdvdNcmds GetToc eeaddr=%08x\n", (int)eeaddr);
            u8 toc[2064];
            memset(toc, 0, 2064);
            result = sceCdGetToc(toc);
            if (result)
                sysmemSendEE(toc, (void *)eeaddr, 2064);
            break;
        case CD_NCMD_SEEK:
            result = sceCdSeek(*(u32 *)buf);
            break;
        case CD_NCMD_STANDBY:
            result = sceCdStandby();
            break;
        case CD_NCMD_STOP:
            result = sceCdStop();
            break;
        case CD_NCMD_PAUSE:
            result = sceCdPause();
            break;
        case CD_NCMD_STREAM:
            // The EE stream engine, in cdvdman_emu (lab/STREAMING.md)
            result = cdvdman_stm_ee((const u32 *)buf);
            break;
        case CD_NCMD_READIOPMEM:
            result = cdvd_readiopm((RpcCdvd_t *)buf);
            break;
        case CD_NCMD_DISKREADY:
            result = sceCdDiskReady(0);
            break;
        case CD_NCMD_READCHAIN:
            result = cdvd_readchain((RpcCdvdchain_t *)buf);
            break;
        case CD_NCMD_READDISKID:
            result = rpcNCmd_cdreadDiskID(buf);
            break;
        case CD_NCMD_DISKTYPE:
            result = rpcNCmd_cdgetdisktype(buf);
            break;
        default:
            M_DEBUG("%s(%d, 0x%X, %d) unknown fno\n", __FUNCTION__, fno, buf, size);
            break;
    }

    sc_param = 0;
    sceCdSC(CDSC_IO_SEMA, &sc_param);
    ncmd_busy = 0;

    *(int *)buf = result;
    return buf;
}

void cdvdfsv_register_ncmd_rpc(SifRpcDataQueue_t *rpc_DQ)
{
    sceSifRegisterRpc(&cdvdNcmds_rpcSD, 0x80000595, &cbrpc_cdvdNcmds, cdvdNcmds_rpcbuf, NULL, NULL, rpc_DQ);
}

void cdvdfsv_remove_ncmd_rpc(SifRpcDataQueue_t *rpc_DQ)
{
    sceSifRemoveRpc(&cdvdNcmds_rpcSD, rpc_DQ);
}
