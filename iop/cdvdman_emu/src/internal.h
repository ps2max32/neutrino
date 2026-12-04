
#ifndef __CDVDMAN_INTERNAL__
#define __CDVDMAN_INTERNAL__

#include "dev9.h"
#include "cdvdman_emu.h"
#include "cdvdman_config.h"
#include "device.h"

#include <loadcore.h>
#include <stdio.h>
#include <sifman.h>
#include <sysclib.h>
#include <sysmem.h>
#include <thbase.h>
#include <thevent.h>
#include <intrman.h>
#include <ioman.h>
#include <thsemap.h>
#include <xtimrman.h>
#include <errno.h>
#include <io_common.h>
#include <cdvdman.h>
#include "ioman_add.h"

#include <defs.h>
#include "mprintf.h"

#define MODNAME "cdvd_driver"

struct SteamingData
{
    unsigned short int StBufmax;
    unsigned short int StBankmax;
    unsigned short int StBanksize;
    unsigned short int StWritePtr;
    unsigned short int StReadPtr;
    unsigned short int StStreamed;
    unsigned short int StStat;
    unsigned short int StIsReading;
    void *StIOP_bufaddr;
    u32 Stlsn;
};

enum ECallSource {
    ECS_EXTERNAL = 0,
    ECS_SEARCHFILE,
    ECS_STREAMING,
    ECS_IOOPS
};

typedef struct
{
    u32 lba;
    u32 sectors;
    u16 sector_size;
    void *buf;
    enum ECallSource source;
} cdvdman_read_t;

typedef struct
{
    int err;
    u8 status; // SCECdvdDriveState
    struct SteamingData StreamingData;
    int intr_ef;
    int disc_type_reg; // SCECdvdMediaType
    cdvdman_read_t req; // Next requested read
} cdvdman_status_t;

struct dirTocEntry
{
    short length;
    u32 fileLBA;         // 2
    u32 fileLBA_bigend;  // 6
    u32 fileSize;        // 10
    u32 fileSize_bigend; // 14
    u8 dateStamp[6];     // 18
    u8 reserved1;        // 24
    u8 fileProperties;   // 25
    u8 reserved2[6];     // 26
    u8 filenameLength;   // 32
    char filename[128];  // 33
} __attribute__((packed));

// Internal (common) function prototypes
extern int sceCdGetToc_internal(u8 *toc, enum ECallSource source);
extern int sceCdSeek_internal(u32 lsn, enum ECallSource source);
extern int sceCdStandby_internal(enum ECallSource source);
extern int sceCdStop_internal(enum ECallSource source);
extern int sceCdPause_internal(enum ECallSource source);
extern int sceCdBreak_internal(enum ECallSource source);

extern int cdvdman_sendSCmd(u8 cmd, const void *in, u16 in_size, void *out, u16 out_size);
extern void cdvdman_cb_event(int reason);

extern void cdvdman_init(void);
extern void cdvdman_initdev(void);

extern struct cdvdman_settings_common cdvdman_settings;

extern cdvdman_status_t cdvdman_stat;

extern volatile unsigned char cdvdman_cdinited;

#endif
