/*
  Copyright 2009-2010, jimmikaelkael
  Licenced under Academic Free License version 3.0
  Review Open PS2 Loader README & LICENSE files for further details.
*/

#include "internal.h"
#include "cdvdman_read.h"

static int cdvdman_searchfilesema;
static u8 cdvdman_buf[2048];
// The sector in cdvdman_buf, as SCE CDVDMAN keeps its current directory
// sector: a search in the same directory does not read the disc (~0: none)
static u32 cdvdman_buf_lsn = ~0u;

static void cdvdman_buf_read(u32 lsn)
{
    if (lsn == cdvdman_buf_lsn)
        return;
    cdvdman_buf_lsn = ~0u;
    while (sceCdRead_internal(lsn, 1, cdvdman_buf, NULL, ECS_SEARCHFILE) == 0)
        DelayThread(10000);
    sceCdSync(0);
    if (sceCdGetError() == SCECdErNO)
        cdvdman_buf_lsn = lsn;
}
static int initialized = 0;

// SCE CDVDMAN looks up directories in the path table, not in the directory
// records: the path table names every directory with its parent, and a disc
// may name a directory there that no directory record names. Champions of
// Norrath's layer 1 names the root a second time as BG, and opens BG\DATA.
// Like SCE, keep the path table of one layer, read from the start of the layer
// (sector 257 on a DVD, where Sony's mastering puts it; the PVD's on a CD),
// and read it again when a search is for the other layer.
#define PATHTBL_MAX_DIRS  128 // SCE CDVDMAN's directory table
#define PATH_MAX_LEVELS   8   // SCE CDVDMAN's path level limit
#define DIR_MAX_ENTRIES   64  // SCE CDVDMAN's file table
static u8 cdvdman_pathtbl[2048];
static int cdvdman_pathtbl_layer = -1; // the layer in cdvdman_pathtbl (-1: none)

static u32 get_le32(const u8 *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

//-------------------------------------------------------------------------
static void cdvdman_trimspaces(char *str)
{
    int i, len;
    char *p;

    len = strlen(str);
    if (len == 0)
        return;

    for (i = len - 1; i != -1; i--) {
        p = &str[i];
        if ((*p != 0x20) && (*p != 0x2e))
            break;
        *p = 0;
    }
}

//-------------------------------------------------------------------------
static u32 cdvdman_layer_base(int layer)
{
    int on_dual;
    unsigned int layer1_start;

    if (!layer)
        return 0;
    // A single layer disc reports 0: SCE CDVDMAN reads "layer 1" from there,
    // so cdrom1: finds the files of layer 0 (World Destruction League: Thunder
    // Tanks opens its sound that way).
    sceCdReadDvdDualInfo(&on_dual, &layer1_start);
    return layer1_start;
}

//-------------------------------------------------------------------------
// Read the path table of a layer into cdvdman_pathtbl, as SCE CD_newmedia
static int cdvdman_pathtbl_load(int layer)
{
    u32 base, ptsector;

    if (cdvdman_pathtbl_layer == layer)
        return 1;
    cdvdman_pathtbl_layer = -1;

    base = cdvdman_layer_base(layer);

    cdvdman_buf_read(base + 16);
    if (cdvdman_buf_lsn != base + 16 || strncmp((char *)&cdvdman_buf[1], "CD001", 5) != 0) {
        M_DEBUG("%s: no volume descriptor on layer %d\n", __FUNCTION__, layer);
        return 0;
    }

    switch (sceCdGetDiskType()) {
        case SCECdPSCD:
        case SCECdPSCDDA:
        case SCECdPS2CD:
        case SCECdPS2CDDA:
            ptsector = get_le32(&cdvdman_buf[140]); // type L path table
            break;
        case SCECdPS2DVD:
        case SCECdDVDVR:
        case SCECdDVDV:
            ptsector = 257;
            break;
        default:
            return 0;
    }

    cdvdman_buf_read(base + ptsector);
    if (cdvdman_buf_lsn != base + ptsector)
        return 0;
    memcpy(cdvdman_pathtbl, cdvdman_buf, sizeof(cdvdman_pathtbl));
    cdvdman_pathtbl_layer = layer;

    return 1;
}

//-------------------------------------------------------------------------
// The directory named name in the directory parent (both numbered from 1, in
// path table order), or -1; *extent is its first sector
static int cdvdman_finddir(int parent, const char *name, u32 *extent)
{
    int pos = 0, number;

    for (number = 1; number <= PATHTBL_MAX_DIRS; number++) {
        const u8 *e = &cdvdman_pathtbl[pos];
        int name_len;

        if (pos + 8 > (int)sizeof(cdvdman_pathtbl) || e[0] == 0)
            break;
        name_len = e[0];
        if (pos + 8 + name_len > (int)sizeof(cdvdman_pathtbl))
            break;
        if ((e[6] | (e[7] << 8)) == parent && (int)strlen(name) == name_len && !memcmp(&e[8], name, name_len)) {
            *extent = get_le32(&e[2]);
            return number;
        }
        pos += 8 + name_len + (name_len & 1);
    }

    return -1;
}

//-------------------------------------------------------------------------
// Find name in the first sector of the directory at lsn, as SCE CD_cachefile,
// which keeps only that sector. Its first two records are "." and "..".
static struct dirTocEntry *cdvdman_dirsearch(u32 lsn, const char *name)
{
    char entry_name[32];
    int pos = 0, i;

    cdvdman_buf_read(lsn);
    if (cdvdman_buf_lsn != lsn)
        return NULL;

    for (i = 0; i < DIR_MAX_ENTRIES && pos < 2048; i++) {
        struct dirTocEntry *e = (struct dirTocEntry *)&cdvdman_buf[pos];
        int len = e->length & 0xff;

        if (len == 0)
            break;
        if (i == 0)
            strcpy(entry_name, ".");
        else if (i == 1)
            strcpy(entry_name, "..");
        else {
            int n = e->filenameLength < sizeof(entry_name) ? e->filenameLength : sizeof(entry_name) - 1;
            memcpy(entry_name, e->filename, n);
            entry_name[n] = 0;
        }
        if (!strncmp(entry_name, name, 12))
            return e;
        pos += len;
    }

    return NULL;
}

//-------------------------------------------------------------------------
static int cdvdman_findfile(sceCdlFILE *pcdfile, const char *name, int layer)
{
    static char cdvdman_filepath[256];
    char component[32];
    const char *p, *sep;
    struct dirTocEntry *e;
    u32 base, extent;
    int dir, level, len;

    M_DEBUG("%s %s layer%d\n", __FUNCTION__, name, layer);

    cdvdman_init();

    layer = (layer != 0); // SCE CDVDMAN simply treats a non-zero value as a signal for the 2nd layer.

    strncpy(cdvdman_filepath, name, sizeof(cdvdman_filepath));
    cdvdman_filepath[sizeof(cdvdman_filepath) - 1] = '\0';
    cdvdman_trimspaces(cdvdman_filepath);

    M_DEBUG("%s cdvdman_filepath=%s\n", __FUNCTION__, cdvdman_filepath);

    if (!cdvdman_pathtbl_load(layer))
        return 0;

    // The directories, through the path table; the root is directory 1
    p = cdvdman_filepath;
    while (*p == '\\' || *p == '/')
        p++;
    dir = 1;
    extent = get_le32(&cdvdman_pathtbl[2]); // the first entry: the root
    for (level = 0;; level++) {
        sep = p;
        while (*sep != '\0' && *sep != '\\' && *sep != '/')
            sep++;
        len = sep - p;
        if (len >= (int)sizeof(component)) {
            M_DEBUG("%s: name too long: \"%s\"\n", __FUNCTION__, p);
            return 0;
        }
        memcpy(component, p, len);
        component[len] = '\0';
        if (*sep == '\0')
            break;
        if (level + 1 >= PATH_MAX_LEVELS) {
            M_DEBUG("%s: path level error\n", __FUNCTION__);
            return 0;
        }
        dir = cdvdman_finddir(dir, component, &extent);
        if (dir < 0) {
            M_DEBUG("%s: directory %s not found\n", __FUNCTION__, component);
            return 0;
        }
        p = sep + 1;
    }

    // The file, in the first sector of its directory. An empty name (a path
    // that ends in a separator, or "\DIR\." after cdvdman_trimspaces) is the
    // directory itself: SCE CDVDMAN's dopen searches "\DIR\.".
    base = cdvdman_layer_base(layer);
    e = cdvdman_dirsearch(base + extent, component[0] ? component : ".");
    if (e == NULL) {
        M_DEBUG("%s: %s not found\n", __FUNCTION__, component);
        return 0;
    }

    pcdfile->lsn = e->fileLBA + base;
    pcdfile->size = e->fileSize;
    len = e->filenameLength < sizeof(pcdfile->name) ? e->filenameLength : sizeof(pcdfile->name) - 1;
    memcpy(pcdfile->name, e->filename, len);
    pcdfile->name[len] = '\0';
    {
        int year = e->dateStamp[0] + 1900;

        pcdfile->date[0] = 0;
        pcdfile->date[1] = e->dateStamp[5];
        pcdfile->date[2] = e->dateStamp[4];
        pcdfile->date[3] = e->dateStamp[3];
        pcdfile->date[4] = e->dateStamp[2];
        pcdfile->date[5] = e->dateStamp[1];
        pcdfile->date[6] = year;
        pcdfile->date[7] = year >> 8;
    }

    M_DEBUG("%s found %s lsn=%u size=%u\n", __FUNCTION__, name, (unsigned)pcdfile->lsn, (unsigned)pcdfile->size);

    return 1;
}

//-------------------------------------------------------------------------
static void cdvdman_searchfile_init(void)
{
    iop_sema_t smp;

    M_DEBUG("%s\n", __FUNCTION__);

    smp.initial = 1;
    smp.max = 1;
    smp.attr = 1;
    smp.option = 0;
    cdvdman_searchfilesema = CreateSema(&smp);

    initialized = 1;
}

//-------------------------------------------------------------------------
int sceCdSearchFile(sceCdlFILE *pcd_file, const char *name)
{
    int r;

    if (!initialized)
        cdvdman_searchfile_init();

    WaitSema(cdvdman_searchfilesema);

    M_DEBUG("%s %s\n", __FUNCTION__, name);

    r = cdvdman_findfile(pcd_file, name, 0);

    SignalSema(cdvdman_searchfilesema);

    return r;
}

//-------------------------------------------------------------------------
int sceCdLayerSearchFile(sceCdlFILE *fp, const char *name, int layer)
{
    int r;

    if (!initialized)
        cdvdman_searchfile_init();

    WaitSema(cdvdman_searchfilesema);

    M_DEBUG("%s %s\n", __FUNCTION__, name);

    r = cdvdman_findfile(fp, name, layer);

    SignalSema(cdvdman_searchfilesema);

    return r;
}
