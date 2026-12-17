/*
 * Shared between lab/ee and lab/iop/stspec: the RPC with which the EE drives
 * the IOP stream (sceCdSt* called on the IOP), for the conformance tests of
 * STREAMING.md.
 */
#ifndef LAB_STSPEC_H
#define LAB_STSPEC_H

#define STSPEC_RPC_ID 0x4C414253 // "LABS"

enum {
    STSPEC_PRINT = 0,  // in: text            out: -
    STSPEC_INIT,       // in: a0=bufmax a1=bankmax a2=buffer (0 = the module's own)  out: r
    STSPEC_START,      // in: a0=lsn          out: r
    STSPEC_READ,       // in: a0=sectors a1=mode  out: r, err, usec, sums[r]
    STSPEC_STOP,       // out: r
    STSPEC_STAT,       // out: r
    STSPEC_PAUSE,      // out: r
    STSPEC_RESUME,     // out: r
    STSPEC_SEEK,       // in: a0=lsn          out: r
    STSPEC_SEEKF,      // in: a0=lsn          out: r
    STSPEC_FILL,       // in: a0=addr (0 = own buffer) a1=bytes a2=pattern  out: addr
    STSPEC_CHECK,      // in: a0=addr (0 = own buffer) a1=bytes a2=pattern  out: r = words that differ
    STSPEC_CB_RESET,   // install the user callback, clear the record
    STSPEC_CB_GET,     // out: r = count, sums[0..] = reasons (at most STSPEC_MAX_SUMS)
    STSPEC_DELAY,      // in: a0=usec (DelayThread on the IOP)
    STSPEC_READ_PLAIN, // in: a0=lsn a1=sectors  out: r (sceCdRead + sceCdSync), err, sums[]
    STSPEC_EXPORTS,    // out: r = cdvdman's export slots, err = its version
    STSPEC_STATE,      // what a game can poll, in: a0 = also sceCdSync(17)
                       // out: r = sceCdStatus, sums = sceCdSync(1), sceCdDiskReady(1), sceCdSync(17)
    STSPEC_READ_ASYNC, // in: a0=lsn a1=sectors  out: r (sceCdRead, not waited for)
};

// cdvdman export slots: a version without the slot has no such function
enum {
    STSPEC_SLOT_STPAUSE = 67,
    STSPEC_SLOT_STRESUME = 68,
    STSPEC_SLOT_STSEEKF = 77,
};

#define STSPEC_MAX_SUMS 64
#define STSPEC_BUF_SECTORS 64

typedef struct {
    int cmd;
    int a0, a1, a2;
    char text[112];
} stspec_in_t;

typedef struct {
    int r, err;
    unsigned int usec;
    unsigned int addr;
    unsigned int sums[STSPEC_MAX_SUMS];
} stspec_out_t;

#endif
