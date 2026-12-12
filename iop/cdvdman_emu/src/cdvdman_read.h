#ifndef CDVDMAN_READ_H
#define CDVDMAN_READ_H


#include <tamtypes.h>


extern volatile unsigned char sync_flag_locked;

void cdvdman_shutdown_io(void);


void cdvdman_read_init();

int sceCdRead_internal(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode, enum ECallSource source);
// A stream fill (2048-byte sectors); its completion goes to owner (stream.h)
int cdvdman_read_stream(u32 lsn, u32 sectors, void *buf, void *owner);
// Release the read lock (what the callback of a read does)
void cdvdman_read_unlock(void);


#endif
