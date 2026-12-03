// Part of neutrino: the packer's stub (pack.py). The program's segments, as
// one LZMA stream, follow the stub; this unpacks them to where they belong.
#include "lzma.h"

struct payload
{
    unsigned magic; // "NPK1"
    unsigned dest;  // the lowest address of the program's segments
    unsigned size;  // up to the end of the last one's data
    unsigned entry;
    unsigned char lc, lp, pb, pad;
    unsigned char data[];
};

extern struct payload _payload;
extern char _work[];

static void flush_cache(int op)
{
    register int a0 __asm__("$4") = op;
    register int v1 __asm__("$3") = 100; // FlushCache
    // The BIOS returns its result in v0 and may change the other
    // caller-saved registers
    __asm__ volatile("syscall"
                     : "+r"(v1), "+r"(a0)
                     :
                     : "$1", "$2", "$5", "$6", "$7", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15",
                       "$24", "$25", "$31", "memory");
}

static void halt(void)
{
    for (;;)
        __asm__ volatile("nop");
}

unsigned unpack(void)
{
    struct payload *p = &_payload;

    if (p->magic != 0x314b504e || lzma_decode((unsigned char *)p->dest, p->size, p->data, p->lc, p->lp, p->pb, _work) < 0)
        halt();

    flush_cache(0); // write back the data cache
    flush_cache(2); // invalidate the instruction cache
    return p->entry;
}
