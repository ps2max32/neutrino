#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
long long lseek64(int fd, long long offset, int whence);

#define SECTOR_SIZE     2048
#define TOC_LBA         16
#define SYSTEM_CNF_NAME "SYSTEM.CNF;1"

struct dir_toc_entry
{
    short length;
    uint32_t fileLBA;         // 2
    uint32_t fileLBA_bigend;  // 6
    uint32_t fileSize;        // 10
    uint32_t fileSize_bigend; // 14
    uint8_t dateStamp[6];     // 18
    uint8_t reserved1;        // 24
    uint8_t fileProperties;   // 25
    uint8_t reserved2[6];     // 26
    uint8_t filenameLength;   // 32
    char filename[128];       // 33
} __attribute__((packed));

static unsigned char iso_buf[SECTOR_SIZE];

// Reads Primary Volume Descriptor from specified LBA and extracts root directory LBA
static int get_pvd(int fd, uint32_t *lba, int *length);

// Retrieves SYSTEM.CNF TOC entry using specified root directory TOC
static struct dir_toc_entry *get_toc_entry(int fd, uint32_t toc_lba, int toc_len);

// Reads SYSTEM.CNF from ISO image and copies it into given buffer
int read_system_cnf(const char *path, char *system_cnf_data, int bufSize)
{
    // Open ISO
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        printf("ERROR: Failed to open file: %d\n", fd);
        return fd;
    }

    // Get location of root directory entry
    uint32_t root_lba = 0;
    int root_len = 0;
    if (get_pvd(fd, &root_lba, &root_len) != 0) {
        printf("ERROR: Failed to parse ISO PVD\n");
        close(fd);
        return -ENOENT;
    }

    // Get SYSTEM.CNF entry
    struct dir_toc_entry *toc_entry = get_toc_entry(fd, root_lba, root_len);
    if (toc_entry == NULL) {
        printf("ERROR: Failed to find SYSTEM.CNF\n");
        close(fd);
        return -EIO;
    }

    // Seek to SYSTEM.CNF location and read file contents
    int64_t res = lseek64(fd, (int64_t)toc_entry->fileLBA * SECTOR_SIZE, SEEK_SET);
    if (res < 0) {
        printf("ERROR: Failed to seek to SYSTEM.CNF\n");
        close(fd);
        return errno;
    }

    res = read(fd, system_cnf_data, bufSize);
    if ((res < toc_entry->length) || (res < bufSize)) {
        res = -EIO;
    } else
        res = 0;

    close(fd);
    return 0;
}

// Reads Primary Volume Descriptor from specified LBA and extracts root directory LBA
static int get_pvd(int fd, uint32_t *lba, int *length)
{
    // Seek to PVD LBA
    int64_t res = lseek64(fd, (int64_t)TOC_LBA * SECTOR_SIZE, SEEK_SET);
    if (res < 0) {
        return -EIO;
    }
    // Read the sector
    if (read(fd, iso_buf, SECTOR_SIZE) == SECTOR_SIZE) {
        // Make sure the sector contains PVD (type code 1, identifier CD001)
        if ((iso_buf[0x00] == 1) && (!memcmp(&iso_buf[0x01], "CD001", 5))) {
            // Read root directory entry and get LBA and length
            struct dir_toc_entry *toc_entry_ptr = (struct dir_toc_entry *)&iso_buf[0x9c];
            *lba = toc_entry_ptr->fileLBA;
            *length = toc_entry_ptr->fileSize;
            return 0;
        } else {
            return -EINVAL;
        }
    }
    return -EIO;
}

// Retrieves SYSTEM.CNF TOC entry using specified root directory TOC
static struct dir_toc_entry *get_toc_entry(int fd, uint32_t toc_lba, int toc_len)
{
    // Read TOC entries
    int64_t res = 0;
    while (toc_len > 0) {
        // Seek to next LBA
        res = lseek64(fd, (int64_t)toc_lba * SECTOR_SIZE, SEEK_SET);
        if (res < 0) {
            return NULL;
        }
        // Read the sector
        if (read(fd, iso_buf, SECTOR_SIZE) != SECTOR_SIZE) {
            return NULL;
        }

        // Read directory entries until the end of sector
        int tocPos = 0;
        struct dir_toc_entry *toc_entry_ptr;
        do {
            toc_entry_ptr = (struct dir_toc_entry *)&iso_buf[tocPos];

            if (toc_entry_ptr->length == 0)
                break;

            if (toc_entry_ptr->filenameLength && !strcmp(SYSTEM_CNF_NAME, toc_entry_ptr->filename)) {
                // File has been found
                return toc_entry_ptr;
            }
            // Advance to the next entry
            tocPos += (toc_entry_ptr->length << 16) >> 16;
        } while (tocPos < 2016);

        // Get next sector LBA
        toc_len -= SECTOR_SIZE;
        toc_lba++;
    }

    return NULL;
}

/*
 * The game's IOPRP images: every *.IMG file in the root directory and the
 * directories below it (two levels) that is a ROMDIR image, with the version
 * and the sizes of the CDVDMAN and CDVDFSV in it.
 */
#include "ioprp.h"
#include "../../../common/include/eecore_config.h"

#define IOPRP_MAX_SIZE (4 * 1024 * 1024)
#define SCAN_DEPTH 2

static unsigned char scan_buf[SCAN_DEPTH + 1][SECTOR_SIZE];
static unsigned char img_buf[SECTOR_SIZE] __attribute__((aligned(16)));
static uint8_t ext_buf[4096];

static int read_sector(int fd, uint32_t lba, void *buf)
{
    if (lseek64(fd, (int64_t)lba * SECTOR_SIZE, SEEK_SET) < 0)
        return -EIO;
    return read(fd, buf, SECTOR_SIZE) == SECTOR_SIZE ? 0 : -EIO;
}

// Read the sizes of the module that starts at offset in this file
static void read_module_size(int fd, int64_t offset, struct cdvd_modules *cdvd, int module)
{
    static uint32_t irx[256 / 4];
    uint32_t ph, info;

    if (lseek64(fd, offset, SEEK_SET) < 0 || read(fd, irx, sizeof(irx)) != sizeof(irx))
        return;
    // ELF header: magic, e_phoff; the first program header: type, offset
    ph = irx[7];
    if (irx[0] != 0x464C457F || (ph & 3) != 0 || ph > sizeof(irx) - 8 || irx[ph / 4] != 0x70000080) // PT_SCE_IOPMOD
        return;
    // .iopmod: name, entry, gp, and the sizes of text, data and bss
    info = irx[ph / 4 + 1];
    if ((info & 3) != 0 || info > sizeof(irx) - 24)
        return;
    cdvd->size[module].text = irx[info / 4 + 3];
    cdvd->size[module].data = irx[info / 4 + 4];
    cdvd->size[module].bss  = irx[info / 4 + 5];
}

// The CDVDMAN and CDVDFSV in the image at lba, version 0 if none; -1: not a ROMDIR image
static int image_cdvd_modules(int fd, uint32_t lba, uint32_t size, struct cdvd_modules *cdvd)
{
    static const char *const names[CDVD_MODULE_COUNT] = {"CDVDMAN", "CDVDFSV"};
    const struct romdir_entry *romdir = (const struct romdir_entry *)img_buf;
    uint32_t ext_off, ext_size, i;

    if (read_sector(fd, lba, img_buf) != 0 || memcmp(romdir[0].name, "RESET\0", 6) != 0)
        return -1;
    // The entries must end within this sector
    for (i = 0; i < SECTOR_SIZE / sizeof(*romdir) && romdir[i].name[0] != '\0'; i++)
        ;
    if (i == SECTOR_SIZE / sizeof(*romdir))
        return -1;
    ext_off = romdir_file_offset(romdir, "EXTINFO");
    for (i = 0, ext_size = 0; romdir[i].name[0] != '\0'; i++)
        if (strncmp(romdir[i].name, "EXTINFO", 10) == 0)
            ext_size = romdir[i].size;
    if (ext_off == 0 || ext_size > sizeof(ext_buf) || ext_off + ext_size > size)
        return -1;
    if (lseek64(fd, (int64_t)lba * SECTOR_SIZE + ext_off, SEEK_SET) < 0 || read(fd, ext_buf, ext_size) != (int)ext_size)
        return -1;
    memset(cdvd, 0, sizeof(*cdvd));
    cdvd->ver = romdir_module_version(romdir, ext_buf, "CDVDMAN");
    for (i = 0; i < CDVD_MODULE_COUNT; i++) {
        uint32_t off = romdir_file_offset(romdir, names[i]);
        if (off != 0)
            read_module_size(fd, (int64_t)lba * SECTOR_SIZE + off, cdvd, i);
    }
    return 0;
}

static int scan_dir(int fd, uint32_t lba, uint32_t size, int depth, char *path, int plen, struct eec_ioprp *tab, int max, int count)
{
    unsigned char *buf = scan_buf[depth];

    for (; size > 0 && count < max; lba++, size = size > SECTOR_SIZE ? size - SECTOR_SIZE : 0) {
        int pos = 0;

        if (read_sector(fd, lba, buf) != 0)
            return count;
        while (pos < SECTOR_SIZE - 33 && count < max) {
            struct dir_toc_entry *e = (struct dir_toc_entry *)&buf[pos];
            int n = e->filenameLength, len;

            if ((uint8_t)buf[pos] == 0)
                break; // the rest of the sector is empty
            pos += (uint8_t)buf[pos];
            if (n == 1 && (e->filename[0] == 0 || e->filename[0] == 1))
                continue; // . and ..
            len = n;
            if (len > 1 && e->filename[len - 2] == ';')
                len -= 2;
            if (plen + 1 + len >= 128)
                continue;
            path[plen] = '\\';
            memcpy(&path[plen + 1], e->filename, len);
            path[plen + 1 + len] = '\0';

            if (e->fileProperties & 2) {
                if (depth < SCAN_DEPTH) {
                    count = scan_dir(fd, e->fileLBA, e->fileSize, depth + 1, path, plen + 1 + len, tab, max, count);
                    // scan_buf[depth] is still this directory's sector
                }
            } else if (len > 4 && strncasecmp(&path[plen + 1 + len - 4], ".IMG", 4) == 0 && e->fileSize < IOPRP_MAX_SIZE) {
                if (image_cdvd_modules(fd, e->fileLBA, e->fileSize, &tab[count].cdvd) == 0) {
                    printf("- IOPRP %s: CDVDMAN 0x%x\n", path, tab[count].cdvd.ver);
                    tab[count].hash = eec_path_hash(path, 128);
                    tab[count].pad = 0;
                    count++;
                }
            }
        }
    }
    path[plen] = '\0';
    return count;
}

int iso_scan_ioprp(const char *iso_path, struct eec_ioprp *tab, int max)
{
    char path[128];
    uint32_t root_lba, root_size;
    int fd, count;

    fd = open(iso_path, O_RDONLY);
    if (fd < 0)
        return 0;
    if (read_sector(fd, TOC_LBA, iso_buf) != 0 || iso_buf[0] != 1 || memcmp(&iso_buf[1], "CD001", 5) != 0) {
        close(fd);
        return 0;
    }
    root_lba = ((struct dir_toc_entry *)&iso_buf[0x9c])->fileLBA;
    root_size = ((struct dir_toc_entry *)&iso_buf[0x9c])->fileSize;
    path[0] = '\0';
    count = scan_dir(fd, root_lba, root_size, 0, path, 0, tab, max, 0);
    close(fd);
    return count;
}

/*
 * The console's own CDVDMAN and CDVDFSV: the version from rom0's ROMDIR and
 * EXTINFO, which are files of rom0 as ROMVER is, and the sizes from the modules
 */
static uint8_t rom_dir[4096] __attribute__((aligned(16)));

static int read_file(const char *name, void *buf, int max)
{
    int fd = open(name, O_RDONLY), n;

    if (fd < 0)
        return -1;
    n = read(fd, buf, max);
    close(fd);
    return n;
}

void rom0_cdvd_modules(struct cdvd_modules *cdvd)
{
    static const char *const names[CDVD_MODULE_COUNT] = {"rom0:CDVDMAN", "rom0:CDVDFSV"};
    int i, fd, n = read_file("rom0:ROMDIR", rom_dir, sizeof(rom_dir) - 16);

    memset(cdvd, 0, sizeof(*cdvd));
    if (n <= 0 || read_file("rom0:EXTINFO", ext_buf, sizeof(ext_buf)) <= 0)
        return;
    memset(&rom_dir[n], 0, 16); // the end entry, if the file stops before it
    cdvd->ver = romdir_module_version((const struct romdir_entry *)rom_dir, ext_buf, "CDVDMAN");
    for (i = 0; i < CDVD_MODULE_COUNT; i++) {
        fd = open(names[i], O_RDONLY);
        if (fd < 0)
            continue;
        read_module_size(fd, 0, cdvd, i);
        close(fd);
    }
}
