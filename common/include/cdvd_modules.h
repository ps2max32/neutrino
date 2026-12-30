#ifndef CDVD_MODULES_H
#define CDVD_MODULES_H

#include <stdint.h>

// Sony's CDVDMAN and CDVDFSV that neutrino replaces, as in the game's IOPRP image
// or in rom0. The version selects the behaviour that differs per version
// (lab/STREAMING.md); a game can ask for the sizes (lab/CDVDMAN.md).
enum { CDVD_MODULE_MAN, CDVD_MODULE_FSV, CDVD_MODULE_COUNT };

struct cdvd_modules
{
    uint16_t ver; // module version (0x0214 is IOPRP 2.24's), 0 = not known
    struct
    {
        uint32_t text, data, bss; // 0 = not known
    } __attribute__((packed)) size[CDVD_MODULE_COUNT];
} __attribute__((packed));

#endif
