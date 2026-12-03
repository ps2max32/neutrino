// Part of neutrino: an LZMA (LZMA1, raw) decoder for the packer's stub, after
// the LZMA specification (Igor Pavlov, lzma-specification.txt in the LZMA
// SDK, public domain). The output is one flat buffer, as large as the data:
// no window, no end marker needed.
#include "lzma.h"

#define PROB_INIT 1024
#define TOP       (1u << 24)

typedef unsigned short prob;

struct rc
{
    const unsigned char *in;
    unsigned range;
    unsigned code;
};

static unsigned bit(struct rc *rc, prob *p)
{
    unsigned bound = (rc->range >> 11) * *p;
    unsigned b;

    if (rc->code < bound) {
        rc->range = bound;
        *p += (2048 - *p) >> 5;
        b = 0;
    } else {
        rc->range -= bound;
        rc->code -= bound;
        *p -= *p >> 5;
        b = 1;
    }
    if (rc->range < TOP) {
        rc->range <<= 8;
        rc->code = (rc->code << 8) | *rc->in++;
    }
    return b;
}

static unsigned direct(struct rc *rc, int n)
{
    unsigned res = 0;

    while (n--) {
        rc->range >>= 1;
        unsigned t = (rc->code - rc->range) >> 31; // 1: code < range
        rc->code -= rc->range & (t - 1);
        res = (res << 1) | (1 - t);
        if (rc->range < TOP) {
            rc->range <<= 8;
            rc->code = (rc->code << 8) | *rc->in++;
        }
    }
    return res;
}

static unsigned tree(struct rc *rc, prob *p, int bits)
{
    unsigned m = 1;

    for (int i = 0; i < bits; i++)
        m = (m << 1) | bit(rc, &p[m]);
    return m - (1u << bits);
}

static unsigned tree_reverse(struct rc *rc, prob *p, int bits)
{
    unsigned m = 1, res = 0;

    for (int i = 0; i < bits; i++) {
        unsigned b = bit(rc, &p[m]);
        m          = (m << 1) | b;
        res |= b << i;
    }
    return res;
}

// Probabilities, in this order
#define POS_STATES_MAX 16
struct len_probs
{
    prob choice;
    prob choice2;
    prob low[POS_STATES_MAX][8];
    prob mid[POS_STATES_MAX][8];
    prob high[256];
};

struct probs
{
    prob is_match[12][POS_STATES_MAX];
    prob is_rep[12];
    prob is_rep_g0[12];
    prob is_rep_g1[12];
    prob is_rep_g2[12];
    prob is_rep0_long[12][POS_STATES_MAX];
    prob pos_slot[4][64];
    prob pos[115];
    prob align[16];
    struct len_probs len;
    struct len_probs rep_len;
    prob literal[]; // 0x300 << (lc + lp)
};

static unsigned length(struct rc *rc, struct len_probs *l, unsigned pos_state)
{
    if (!bit(rc, &l->choice))
        return tree(rc, l->low[pos_state], 3);
    if (!bit(rc, &l->choice2))
        return 8 + tree(rc, l->mid[pos_state], 3);
    return 16 + tree(rc, l->high, 8);
}

unsigned lzma_work_size(int lc, int lp) { return sizeof(struct probs) + (0x300u << (lc + lp)) * sizeof(prob); }

int lzma_decode(unsigned char *out, unsigned size, const unsigned char *in, int lc, int lp, int pb, void *work)
{
    struct probs *p = work;
    struct rc rc;
    unsigned n = lzma_work_size(lc, lp) / sizeof(prob);
    unsigned pos = 0, state = 0, rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;

    for (unsigned i = 0; i < n; i++)
        ((prob *)p)[i] = PROB_INIT;

    rc.in    = in + 5; // the first byte is 0
    rc.range = 0xFFFFFFFF;
    rc.code  = (unsigned)in[1] << 24 | (unsigned)in[2] << 16 | (unsigned)in[3] << 8 | in[4];

    while (pos < size) {
        unsigned pos_state = pos & ((1u << pb) - 1);

        if (!bit(&rc, &p->is_match[state][pos_state])) {
            // A literal
            unsigned prev = pos ? out[pos - 1] : 0;
            prob *lit     = &p->literal[0x300 * (((pos & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc)))];
            unsigned sym  = 1;

            if (state >= 7) {
                // After a match: by the byte at rep0, as long as its bits agree
                unsigned match = out[pos - rep0 - 1];
                do {
                    unsigned mbit = (match >> 7) & 1;
                    match <<= 1;
                    unsigned b = bit(&rc, &lit[((1 + mbit) << 8) + sym]);
                    sym        = (sym << 1) | b;
                    if (mbit != b)
                        break;
                } while (sym < 0x100);
            }
            while (sym < 0x100)
                sym = (sym << 1) | bit(&rc, &lit[sym]);

            out[pos++] = sym;
            state      = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }

        unsigned len;
        if (bit(&rc, &p->is_rep[state])) {
            if (!bit(&rc, &p->is_rep_g0[state])) {
                if (!bit(&rc, &p->is_rep0_long[state][pos_state])) {
                    // One byte at rep0
                    state = state < 7 ? 9 : 11;
                    out[pos] = out[pos - rep0 - 1];
                    pos++;
                    continue;
                }
            } else {
                unsigned dist;
                if (!bit(&rc, &p->is_rep_g1[state])) {
                    dist = rep1;
                } else {
                    if (!bit(&rc, &p->is_rep_g2[state])) {
                        dist = rep2;
                    } else {
                        dist = rep3;
                        rep3 = rep2;
                    }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = dist;
            }
            len   = length(&rc, &p->rep_len, pos_state);
            state = state < 7 ? 8 : 11;
        } else {
            rep3  = rep2;
            rep2  = rep1;
            rep1  = rep0;
            len   = length(&rc, &p->len, pos_state);
            state = state < 7 ? 7 : 10;

            unsigned slot = tree(&rc, p->pos_slot[len < 4 ? len : 3], 6);
            if (slot < 4) {
                rep0 = slot;
            } else {
                int bits = (slot >> 1) - 1;
                rep0     = (2 | (slot & 1)) << bits;
                if (slot < 14) {
                    rep0 += tree_reverse(&rc, &p->pos[rep0 - slot], bits);
                } else {
                    rep0 += direct(&rc, bits - 4) << 4;
                    rep0 += tree_reverse(&rc, p->align, 4);
                }
                if (rep0 == 0xFFFFFFFF)
                    return pos == size ? 0 : -1; // the end marker
            }
        }

        len += 2;
        if (rep0 >= pos)
            return -1;
        while (len-- && pos < size) {
            out[pos] = out[pos - rep0 - 1];
            pos++;
        }
    }

    return 0;
}
