#ifndef CDVDMAN_READ_H
#define CDVDMAN_READ_H


#include <tamtypes.h>


extern volatile unsigned char sync_flag_locked;
int cdvdman_break_running(void);

// The power button, from the CDVD interrupt: no new reads, and the read thread
// turns the PS2 off after the current one
void cdvdman_power_off_intr(void);


void cdvdman_read_init();

int sceCdRead_internal(u32 lsn, u32 sectors, void *buf, sceCdRMode *mode, enum ECallSource source);
// A stream fill (2048-byte sectors); its completion goes to owner (stream.h)
int cdvdman_read_stream(u32 lsn, u32 sectors, void *buf, void *owner);
// Release the read lock (what the callback of a read does)
void cdvdman_read_unlock(void);
// An N-command (SCECdFuncSeek, Standby, Stop, Pause) for the drive: returns at
// once (0 if the drive is busy); its callback comes when the drive is done
int cdvdman_ncmd(int func, u32 lsn);
// Whether the drive still reads ahead after the last read
int cdvdman_drive_reads_ahead(void);


#endif
