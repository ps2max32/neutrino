// Part of neutrino: the EE side without an SDK. See README.md.
#ifndef LIBCDVD_H
#define LIBCDVD_H

#include <libcdvd-common.h>
#include <tamtypes.h>

// sceCdInit modes
enum {
    SCECdINIT = 0x00, // initialize the library and the drive
    SCECdINoD = 0x01, // initialize only the library
    SCECdEXIT = 0x05, // end it
};

int sceCdInit(int mode);
// An S-command to the MECHACON: up to 16 bytes in, 16 bytes out
int sceCdApplySCmd(u8 cmdNum, const void *inBuff, u16 inBuffSize, void *outBuff);

#endif
