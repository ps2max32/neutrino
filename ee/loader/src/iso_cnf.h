#ifndef ISO_CNF_H
#define ISO_CNF_H

// Reads SYSTEM.CNF from ISO image and copies it into given buffer
int read_system_cnf(const char *path, char *system_cnf_data, int bufSize);

struct eec_ioprp;
// The game's IOPRP images on the ISO and the CDVDMAN and CDVDFSV in them; returns how many
int iso_scan_ioprp(const char *iso_path, struct eec_ioprp *tab, int max);
struct cdvd_modules;
// The console's own CDVDMAN and CDVDFSV (rom0), version 0 if not found
void rom0_cdvd_modules(struct cdvd_modules *cdvd);

#endif
