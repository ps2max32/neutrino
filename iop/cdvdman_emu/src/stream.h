#ifndef CDVDMAN_STREAM_H
#define CDVDMAN_STREAM_H

#include <tamtypes.h>

// Error of a Read on a stream that is stopped and empty (not an SCECdEr value)
#define STM_ERR_STOPPED 273

// Commands of the EE stream RPC (cdvdfsv 0x80000595 function 9)
enum {
    STM_EE_START = 1,
    STM_EE_READ,
    STM_EE_STOP,
    STM_EE_SEEK,
    STM_EE_INIT,
    STM_EE_STAT,
    STM_EE_PAUSE,
    STM_EE_RESUME,
    STM_EE_SEEKF,
};

void stm_module_init(void);
// From the read thread: a stream fill has completed
void stm_fill_done(void *owner, int err);
// Whether sceCdCallback gets SCECdFuncRead for every stream fill
int stm_cb_per_fill(void);
// Whether a running stream keeps the drive busy between its fills
int stm_drive_busy(void);
int stm_running(void);

#endif
