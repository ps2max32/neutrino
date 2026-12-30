#ifndef __CDVD_CONFIG__
#define __CDVD_CONFIG__

#include <tamtypes.h>
#include "module_config.h"
#include "cdvd_modules.h"

// flags
#define CDVDMAN_COMPAT_FAST_READ     (1<<0) // ~MODE_1
#define CDVDMAN_COMPAT_ALARM_CB      (1<<3) // callbacks from an alarm, not from a hardware timer
#define CDVDMAN_COMPAT_YIELD_CB      (1<<4) // the game's threads run first, then the read callback

struct cdvdman_settings_common
{
    // Magic number to find
    u32 magic;

    u8 media;
    u8 fs_sectors; // Number of sectors to allocate for sector buffer
    u16 flags;
    u32 layer1_start;

    union {
        u8 ilink_id[8];
        u64 ilink_id_int;
    };

    union {
        u8 disk_id[5];
        u64 disk_id_int; // 8 bytes, but that's ok for compare reasons
    };

    // The modules neutrino replaces. ee_core sets this at each IOP reboot.
    struct cdvd_modules cdvd;
} __attribute__((packed));

#endif
