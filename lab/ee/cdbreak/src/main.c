/*
 * cdbreak.elf: what sceCdBreak does with the cdvdman of each IOPRP. Resets
 * the IOP with each IOPRP image (as neutrino's ee_core: imgdrv.irx and
 * rom0:UDNL img0:) and runs cdbreak.irx (inside this ELF), which writes its
 * results to EE memory at RESULTS. See lab/BREAK.md.
 *
 *   cdbreak.elf [run] [<dir>] [<versions>]
 *                               the IOPRP images <dir>/V140.IMG ... and
 *                               <dir>/IMGDRV.IRX (default: next to the ELF,
 *                               brk/); the ROM's cdvdman (v0.00) first; only
 *                               the <versions> (v0.00,V310,...) if given
 *   cdbreak.elf dump <file>     the results, after a run, to a file
 *
 * A run resets the IOP, so its host: link goes: it leaves the results in
 * memory, and "dump" (started after it, from the host link again) writes them
 * out. A disc must be in the drive, and the drive certified (cdseek.elf c).
 */

#include <kernel.h>
#include <sifrpc.h>
#include <sifdma.h>
#include <sifcmd.h>
#include <loadfile.h>
#include <iopheap.h>
#include <iopcontrol.h>
#include <sbv_patches.h>
#include <fileio.h>
#include <io_common.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RESULTS   0x01C00000u // header, then a slot per version
#define SLOT_SIZE 0x2000u
#define MAX_SLOTS 31
#define UNCACHED(a) ((volatile u8 *)(0x20000000u | (u32)(a)))

extern int _iop_reboot_count;
extern u8 cdbreak_irx[], cdbreak_irx_end[];

static const char *versions[] = {
    "v0.00", "V140", "V146", "V150", "V160", "V165", "V202", "V205", "V210", "V211",
    "V213", "V214", "V220", "V221", "V224", "V230", "V234", "V241", "V242", "V243",
    "V250", "V252", "V253", "V255", "V260", "V270", "V271", "V280", "V300", "V310",
};
#define NVER (int)(sizeof(versions) / sizeof(versions[0]))

// A file, whole, 64-byte aligned and padded to 16 bytes with zeros
static void *read_file(const char *path, int *size)
{
    int fd = fioOpen(path, IOP_O_RDONLY);
    if (fd < 0) {
        printf("cdbreak: %s: cannot open (%d)\n", path, fd);
        return NULL;
    }
    *size = fioLseek(fd, 0, 2);
    fioLseek(fd, 0, 0);
    u8 *buf = *size > 0 ? aligned_alloc(64, (*size + 64) & ~63) : NULL;
    if (buf != NULL) {
        memset(buf, 0, (*size + 64) & ~63);
        if (fioRead(fd, buf, *size) != *size) {
            free(buf);
            buf = NULL;
        }
    }
    fioClose(fd);
    if (buf == NULL)
        printf("cdbreak: %s: cannot read %d bytes\n", path, *size);
    return buf;
}

static void *to_iop(const void *buf, int size)
{
    int size16 = (size + 15) & ~15;
    void *iop = SifAllocIopHeap(size16);
    if (iop == NULL)
        return NULL;
    SifDmaTransfer_t t = {(void *)buf, iop, size16, 0};
    SifWriteBackDCache((void *)buf, size16);
    u32 id = SifSetDma(&t, 1);
    while (SifDmaStat(id) >= 0)
        ;
    return iop;
}

static void sif_up(void)
{
    SifInitRpc(0);
    SifInitIopHeap();
    SifLoadFileInit();
    sbv_patch_enable_lmb();
}

// Reset the IOP with an IOPRP image (NULL: the ROM's modules only)
static int reset_iop(const u8 *img, int img_size, u8 *imgdrv, int imgdrv_size)
{
    if (img == NULL) {
        while (!SifIopReset("", 0))
            ;
        while (!SifIopSync())
            ;
        sif_up();
        return 1;
    }
    sif_up();
    void *iop_img = to_iop(img, img_size);
    if (iop_img == NULL)
        return 0;
    // imgdrv.irx: its img0: is the image in IOP memory
    int i;
    for (i = 0; i < imgdrv_size; i += 4)
        if (*(u32 *)&imgdrv[i] == 0xDEC1DEC1)
            break;
    if (i >= imgdrv_size)
        return 0;
    *(u32 *)&imgdrv[i + 4] = (u32)iop_img;
    *(u32 *)&imgdrv[i + 8] = img_size;
    FlushCache(0);
    if (SifExecModuleBuffer(imgdrv, imgdrv_size, 0, NULL, NULL) < 0)
        return 0;

    _iop_reboot_count++;
    SifSetReg(SIF_REG_SMFLAG, SIF_STAT_BOOTEND);
    _SifLoadModule("rom0:UDNL", 6, "img0:", NULL, LF_F_MOD_LOAD, 1);
    SifSetReg(SIF_REG_SMFLAG, SIF_STAT_SIFINIT);
    SifSetReg(SIF_REG_SMFLAG, SIF_STAT_CMDINIT);
    SifSetReg(SIF_SYSREG_RPCINIT, 0);
    SifSetReg(SIF_SYSREG_SUBADDR, 0);
    _iop_reboot_count++;
    while (!SifIopSync())
        ;
    sif_up();
    return 1;
}

static void put_header(int count, const char *state)
{
    volatile u8 *h = UNCACHED(RESULTS);
    memcpy((void *)h, "CDBRK001", 8);
    *(volatile u32 *)(h + 8) = count;
    int i = 0;
    for (; i < 15 && state[i]; i++)
        h[16 + i] = state[i];
    for (; i < 16; i++)
        h[16 + i] = 0;
}

static int dump(const char *path)
{
    FlushCache(0);
    u32 size = SLOT_SIZE * (MAX_SLOTS + 1);
    int fd = fioOpen(path, IOP_O_WRONLY | IOP_O_CREAT | IOP_O_TRUNC);
    int n = fd >= 0 ? fioWrite(fd, (void *)UNCACHED(RESULTS), size) : fd;
    if (fd >= 0)
        fioClose(fd);
    printf("cdbreak: state %s\n", (const char *)UNCACHED(RESULTS + 16));
    printf("cdbreak: dump to %s: %d bytes, %u versions\n", path, n, *(volatile u32 *)(UNCACHED(RESULTS) + 8));
    return n == (int)size ? 0 : 1;
}

// <dir> next to this program (argv[0]): "host:cdbreak.elf" -> "host:<dir>"
static char *next_to(const char *self, const char *name)
{
    static char path[256];
    const char *end = strrchr(self, '/');
    if (end == NULL)
        end = strchr(self, ':');
    int len = end != NULL ? end - self + 1 : 0;
    if (strchr(name, ':') != NULL || len + strlen(name) >= sizeof(path))
        return (char *)name;
    memcpy(path, self, len);
    strcpy(&path[len], name);
    return path;
}

int main(int argc, char *argv[])
{
    const char *cmd = argc > 1 ? argv[1] : "run";
    if (!strcmp(cmd, "dump"))
        return dump(argc > 2 ? argv[2] : "host:cdbreak.bin");

    char dir[256];
    strcpy(dir, next_to(argv[0], argc > 2 ? argv[2] : "brk"));
    sif_up();

    // Everything from host: first: the resets end the host link
    static u8 *img[NVER];
    static int img_size[NVER];
    char path[300];
    int imgdrv_size;
    sprintf(path, "%s/IMGDRV.IRX", dir);
    u8 *imgdrv = read_file(path, &imgdrv_size);
    if (imgdrv == NULL)
        return 1;
    const char *only = argc > 3 ? argv[3] : NULL;
    for (int v = 1; v < NVER; v++) {
        if (only && !strstr(only, versions[v]))
            continue;
        sprintf(path, "%s/%s.IMG", dir, versions[v]);
        img[v] = read_file(path, &img_size[v]);
        if (img[v] == NULL)
            return 1;
    }
    memset((void *)UNCACHED(RESULTS), 0, SLOT_SIZE * (MAX_SLOTS + 1));
    put_header(0, "read");
    printf("cdbreak: IOPRP images read; the IOP resets now (no more output here)\n");
    printf("@@PS2TEST_END@@ status=0\n");
    fflush(stdout);

    for (int v = 0; v < NVER; v++) {
        if (only && !strstr(only, versions[v]))
            continue;
        char st[16];
        sprintf(st, "%s reset", versions[v]);
        put_header(v, st);
        if (!reset_iop(img[v], img_size[v], imgdrv, imgdrv_size)) {
            sprintf((char *)UNCACHED(RESULTS + SLOT_SIZE * (v + 1)) + 16, "== %s\nreset failed\n", versions[v]);
            continue;
        }
        char args[64];
        int len = sprintf(args, "out=%x", RESULTS + SLOT_SIZE * (v + 1)) + 1;
        len += sprintf(&args[len], "ver=%s", versions[v]) + 1;
        sprintf(st, "%s module", versions[v]);
        put_header(v, st);
        int res = 0;
        int id = SifExecModuleBuffer(cdbreak_irx, cdbreak_irx_end - cdbreak_irx, len, args, &res);
        if (id < 0)
            sprintf((char *)UNCACHED(RESULTS + SLOT_SIZE * (v + 1)) + 16, "== %s\nmodule not loaded: %d\n", versions[v], id);
    }
    put_header(NVER, "done");
    reset_iop(NULL, 0, NULL, 0);
    return 0;
}
