// Part of neutrino: an LZMA (LZMA1, raw) decoder. See lzma.c.
#ifndef LZMA_H
#define LZMA_H

// Bytes of work memory for the probabilities (2-byte aligned)
unsigned lzma_work_size(int lc, int lp);
// Decode size bytes into out. Returns 0, or -1 on bad data.
int lzma_decode(unsigned char *out, unsigned size, const unsigned char *in, int lc, int lp, int pb, void *work);

#endif
