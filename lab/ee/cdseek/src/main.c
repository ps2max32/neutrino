/*
 * cdseek.elf: loads cdseek.irx (inside it) into the IOP, with the tests to
 * run and, for a replay, a trace file copied to IOP memory. See lab/SEEK.md.
 *
 *   cdseek.elf [tests] [host:<trace>]
 *
 * Run from a host link (ps2link, mxlink) with a disc in the drive; the
 * results come on the IOP's console.
 */

#include <kernel.h>
#include <sifrpc.h>
#include <sifdma.h>
#include <loadfile.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <fileio.h>
#include <io_common.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A file, whole, 64-byte aligned and padded to 16 bytes with zeros
static void *read_file(const char *path, int *size)
{
    int fd = fioOpen(path, IOP_O_RDONLY);
    if (fd < 0) {
        printf("cdseek: %s: cannot open (%d)\n", path, fd);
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
        printf("cdseek: %s: cannot read %d bytes\n", path, *size);
    return buf;
}

// The trace to IOP memory; its address there (NULL: failed)
static void *trace_to_iop(void *buf, int size)
{
    int size16 = (size + 15) & ~15;
    void *iop = SifAllocIopHeap(size16);
    if (iop == NULL)
        return NULL;
    SifDmaTransfer_t t = {buf, iop, size16, 0};
    SifWriteBackDCache(buf, size16);
    u32 id = SifSetDma(&t, 1);
    while (SifDmaStat(id) >= 0)
        ;
    return iop;
}

extern u8 cdseek_irx[], cdseek_irx_end[];

// A path next to this program (argv[0]): "host:cdseek.elf" -> "host:<name>"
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
    const char *tests = argc > 1 ? argv[1] : "iutsrkl";
    const char *trace_path = argc > 2 ? argv[2] : NULL;
    char args[128];
    int args_len, size, res = 0;

    SifInitRpc(0);
    SifInitIopHeap();
    SifLoadFileInit();
    sbv_patch_enable_lmb();

    void *irx = cdseek_irx;
    size = cdseek_irx_end - cdseek_irx;

    args_len = strlen(tests) + 1;
    memcpy(args, tests, args_len);
    if (trace_path != NULL) {
        int tsize;
        void *trace = read_file(next_to(argv[0], trace_path), &tsize);
        void *iop = trace ? trace_to_iop(trace, tsize) : NULL;
        if (iop == NULL) {
            printf("cdseek: cannot read %s, or no IOP memory for it\n", trace_path);
            return 1;
        }
        args_len += sprintf(&args[args_len], "trace=%x:%x", (unsigned)iop, (unsigned)tsize) + 1;
    }

    int id = SifExecModuleBuffer(irx, size, args_len, args, &res);
    printf("cdseek: module %d, result %d\n", id, res);
    return (id < 0 || (res >> 2) != 0) ? 1 : 0;
}
