#ifndef EECORE_CONFIG_H
#define EECORE_CONFIG_H


#include <stdint.h>

#include "module_config.h"

// Pointer to IRX module in hidden EE RAM area
typedef struct
{
    const void *ptr;
    unsigned int size;

    unsigned int arg_len;
    const char *args;
} irxptr_t;

// Table pointing to all IRX modules
typedef struct
{
    irxptr_t *modules;
    int count;
} irxtab_t;

// Compatibility flags
#define EECORE_FLAG_UNHOOK      (1<<0) // Unhook syscalls, keep value the same as in asm.S!
#define EECORE_FLAG_DBC         (1<<1) // Debug colors
#define EECORE_FLAG_GSM_NO_576P (1<<2) // GSM: BIOS < 2.10 = no 576p support
#define EECORE_FLAG_LOGO_PATCH  (1<<3) // PS2LOGO: apply region patch (console region ≠ game region)
#define EECORE_FLAG_LOGO_PAL    (1<<4) // PS2LOGO: force PAL mode (only meaningful if LOGO_PATCH set)
#define EECORE_FLAG_VMODE_NTSC  (1<<5) // Start the game in NTSC (game region ≠ console region)
#define EECORE_FLAG_VMODE_PAL   (1<<6) // Start the game in PAL  (game region ≠ console region)

enum EECORE_GSM_VMODE
{
    EECORE_GSM_VMODE_NONE = 0,
    EECORE_GSM_VMODE_FP1, // 240p/288p
    EECORE_GSM_VMODE_FP2, // 480p/576p
    EECORE_GSM_VMODE_1080I_X1, // 1080i x1
    EECORE_GSM_VMODE_1080I_X2, // 1080i x2
    EECORE_GSM_VMODE_1080I_X3, // 1080i x3
};

enum EECORE_GSM_COMP_MODE
{
    EECORE_GSM_COMP_NONE = 0,
    EECORE_GSM_COMP_1, // Compatibility mode 1
    EECORE_GSM_COMP_2, // Compatibility mode 2
    EECORE_GSM_COMP_3, // Compatibility mode 3
};

// Interface to loader
#define EEC_MOD_CHECKSUM_COUNT 32

// The game's IOPRP images (found on the disc by the loader) and the version of
// the CDVDMAN in each, which neutrino's cdvdman_emu replaces: an IOP reboot with
// one of them tells cdvdman_emu which version to behave as (lab/STREAMING.md)
#define EEC_IOPRP_MAX 32
struct eec_ioprp
{
    uint32_t hash;     // eec_path_hash() of its path on the disc
    uint16_t cdvd_ver; // its CDVDMAN's module version (0x0214 = 2.24's), 0 = none in it
    uint16_t pad;
};

// Hash of a path on the disc, as the loader finds it ("\V260\IOPRP.IMG") and
// as a game names it ("cdrom0:\V260\IOPRP.IMG;1"): the part after the device,
// in upper case, without the version
static inline uint32_t eec_path_hash(const char *p, int len)
{
    uint32_t h = 5381;
    int i, start = 0;

    for (i = 0; i < len && p[i] != '\0' && p[i] != ' '; i++)
        if (p[i] == ':')
            start = i + 1;
    for (i = start; i < len && p[i] != '\0' && p[i] != ' ' && p[i] != ';'; i++) {
        char c = p[i];
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
        if (c == '/')
            c = '\\';
        h = h * 33 + (uint8_t)c;
    }
    return h;
}
// Some games read these words without setting them, and need the 0 that is there
// after a cold boot (Capcom's collections: they add them to pointers in their own
// data). A launcher can leave something there. 0x80000 is cleared by ee_core;
// the loader keeps the module storage and the cheats away from 0xC0000.
#define EEC_ZERO_WORD_1  0x80000
#define EEC_ZERO_WORD_2  0xC0000
#define EEC_ZERO_SIZE    16

struct ee_core_data
{
    // Magic number to find
    uint32_t magic;

    uint32_t flags;
    uint32_t iop_rm[3];
    char GameID[12];

    enum EECORE_GSM_VMODE GsmVideoMode;
    enum EECORE_GSM_COMP_MODE GsmCompMode;

    int *CheatList;

    void *ModStorageStart;
    void *ModStorageEnd;

    // cdvdman_emu's version setting: its place in the IOPRP image (module 0),
    // 0 = none; the version of the console's own CDVDMAN (rom0); the game's images
    uint32_t cdvd_ver_offset;
    uint16_t cdvd_ver_rom;
    uint16_t ioprp_count;
    struct eec_ioprp ioprp[EEC_IOPRP_MAX];
    // Checksums for modules at: 0x95000 - 0xb5000 = 128KiB
    uint32_t mod_checksum_4k[EEC_MOD_CHECKSUM_COUNT];
} __attribute__((packed, aligned(4)));

extern struct ee_core_data eec;


#endif
