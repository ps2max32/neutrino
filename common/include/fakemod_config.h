#ifndef FAKEMOD_CONFIG_H
#define FAKEMOD_CONFIG_H


#include <stdint.h>

#include "module_config.h"


struct FakeModule
{
    char *fname;
    char *name;
    int id;

    uint16_t prop;
    uint16_t version;

    int16_t returnLoad;  // Return value when loading the module
    int16_t returnStart; // Return value of module start function: RESIDENT END (0), NO RESIDENT END (1) or REMOVABLE END (2)
    uint16_t fill;
} __attribute__((packed, aligned(4)));
// Fake module properties
#define FAKE_PROP_UNLOAD  (1<<1) /// 'fake' module can be unloaded (note that re-loading is not possible!)

#define MODULE_SETTINGS_MAX_DATA_SIZE 256
#define MODULE_SETTINGS_MAX_FAKE_COUNT 10
struct fakemod_data
{
    // Magic number to find
    uint32_t magic;

    // neutrino's CDVDMAN and CDVDFSV are loaded: report them as Sony's
    uint32_t cdvd_emu;

    // Max 10 fake modules
    struct FakeModule fake[MODULE_SETTINGS_MAX_FAKE_COUNT];

    // Strings used for fake module names
    const uint8_t data[MODULE_SETTINGS_MAX_DATA_SIZE];
} __attribute__((packed, aligned(4)));


#endif
