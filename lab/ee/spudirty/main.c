/*
 * spudirty.elf [args]: makes the SPU2 dirty (spudirty.irx, next to it), then
 * starts neutrino.elf, next to it as well, with the same arguments. To find games that depend on the
 * SPU2 state a disc boot gives them.
 */

#include <kernel.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <stdio.h>

int main(int argc, char *argv[])
{
    SifInitRpc(0);
    printf("LIBSD %d\n", SifLoadModule("rom0:LIBSD", 0, NULL));
    printf("SPUDIRTY %d\n", SifLoadModule("host:spudirty.irx", 0, NULL));
    LoadExecPS2("host:neutrino.elf", argc - 1, &argv[1]);
    return 0;
}
