#ifndef ISO_CNF_H
#define ISO_CNF_H

// Reads SYSTEM.CNF from ISO image and copies it into given buffer
int read_system_cnf(const char *path, char *system_cnf_data, int bufSize);

struct eec_ioprp;
// The game's IOPRP images on the ISO and their CDVDMAN versions; returns how many
int iso_scan_ioprp(const char *iso_path, struct eec_ioprp *tab, int max);
// The version of the console's own CDVDMAN (rom0), 0 if not found
#include <stdint.h>
uint16_t rom0_cdvdman_version(void);

#endif
