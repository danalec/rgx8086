/* SPDX-License-Identifier: Apache-2.0 */

#include "tinf.h"
#include <string.h>

#define WIN_SIZE 32768U
#define WIN_MASK 32767U
#define INBUF_SIZE 2048U
#define OUTBUF_SIZE 1024U

typedef struct {
    u16 counts[16];
    u16 trans[288];
} TinfTree;

typedef struct {
    FILE *fp;
    u32 rem_in;
    u16 in_pos;
    u16 in_len;
    u32 bitbuf;
    u8 bitcnt;
    u16 win_pos;
    u16 out_pos;
    TinfEmitFn emit;
    void *ud;
    int stopped;
    TinfTree ltree;
    TinfTree dtree;
    u8 inbuf[INBUF_SIZE];
    u8 outbuf[OUTBUF_SIZE];
} TinfState;

/* Kept outside TinfState so it sits cleanly in its own 32 KB far segment */
static u8 s_win[WIN_SIZE];
static TinfState s_tinf;

static int flush_out(TinfState *s) {
    if (s->out_pos > 0) {
        if (s->emit(s->ud, s->outbuf, s->out_pos) != 0) {
            s->stopped = 1;
            s->out_pos = 0;
            return -1;
        }
        s->out_pos = 0;
    }
    return 0;
}

static int emit_byte(TinfState *s, u8 b) {
    s_win[s->win_pos] = b;
    s->win_pos = (u16)((s->win_pos + 1U) & WIN_MASK);
    s->outbuf[s->out_pos++] = b;
    if (s->out_pos == OUTBUF_SIZE) {
        return flush_out(s);
    }
    return 0;
}

static int next_byte(TinfState *s) {
    if (s->in_pos >= s->in_len) {
        u32 want = INBUF_SIZE;
        size_t got;
        if (s->rem_in == 0) {
            return -1;
        }
        if (s->rem_in < want) {
            want = s->rem_in;
        }
        got = fread(s->inbuf, 1, (size_t)want, s->fp);
        if (got == 0) {
            return -1;
        }
        s->rem_in -= (u32)got;
        s->in_pos = 0;
        s->in_len = (u16)got;
    }
    return (int)s->inbuf[s->in_pos++];
}

static int getbit(TinfState *s) {
    if (s->bitcnt == 0) {
        int b = next_byte(s);
        if (b < 0) return -1;
        s->bitbuf = (u32)b;
        s->bitcnt = 8;
    }
    {
        int bit = (int)(s->bitbuf & 1UL);
        s->bitbuf >>= 1;
        s->bitcnt--;
        return bit;
    }
}

static s32 read_bits(TinfState *s, u8 n) {
    u32 val = 0;
    u8 i;
    for (i = 0; i < n; i++) {
        int b = getbit(s);
        if (b < 0) return -1;
        val |= ((u32)b) << i;
    }
    return (s32)val;
}

static int build_tree(TinfTree *t, const u8 *lengths, u16 num) {
    u16 offs[16];
    u16 i;
    u16 total = 0;

    memset(t->counts, 0, sizeof(t->counts));
    for (i = 0; i < num; i++) {
        u8 l = lengths[i];
        if (l > 15) return -1;
        if (l > 0) {
            t->counts[l]++;
        }
    }

    for (i = 1; i <= 15; i++) {
        offs[i] = total;
        total = (u16)(total + t->counts[i]);
    }
    if (total > 288) return -1;

    for (i = 0; i < num; i++) {
        u8 l = lengths[i];
        if (l > 0) {
            t->trans[offs[l]++] = i;
        }
    }
    return 0;
}

static s16 decode_symbol(TinfState *s, const TinfTree *t) {
    s32 offs = 0;
    s32 cur = 0;
    u16 len;

    for (len = 1; len <= 15; len++) {
        int bit = getbit(s);
        u16 count;
        if (bit < 0) return -1;
        cur = (cur << 1) | bit;
        count = t->counts[len];
        if (cur < (s32)count) {
            return (s16)t->trans[(u16)offs + (u16)cur];
        }
        offs += (s32)count;
        cur -= (s32)count;
    }
    return -1;
}

static void build_fixed_trees(TinfTree *lt, TinfTree *dt) {
    u8 lengths[288];
    u16 i;

    for (i = 0; i <= 143; i++) lengths[i] = 8;
    for (i = 144; i <= 255; i++) lengths[i] = 9;
    for (i = 256; i <= 279; i++) lengths[i] = 7;
    for (i = 280; i <= 287; i++) lengths[i] = 8;
    build_tree(lt, lengths, 288);

    for (i = 0; i < 32; i++) lengths[i] = 5;
    build_tree(dt, lengths, 32);
}

static int decode_trees(TinfState *s, TinfTree *lt, TinfTree *dt) {
    static const u8 clcidx[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    TinfTree ctree;
    u8 lengths[320];
    s32 hlit, hdist, hclen;
    u16 num, i;

    hlit = read_bits(s, 5);
    hdist = read_bits(s, 5);
    hclen = read_bits(s, 4);
    if (hlit < 0 || hdist < 0 || hclen < 0) return -1;

    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > 286 || hdist > 32) return -1;

    memset(lengths, 0, 19);
    for (i = 0; i < (u16)hclen; i++) {
        s32 v = read_bits(s, 3);
        if (v < 0) return -1;
        lengths[clcidx[i]] = (u8)v;
    }
    if (build_tree(&ctree, lengths, 19) != 0) return -1;

    num = 0;
    while (num < (u16)(hlit + hdist)) {
        s16 sym = decode_symbol(s, &ctree);
        if (sym < 0) return -1;
        if (sym < 16) {
            lengths[num++] = (u8)sym;
        } else {
            u8 val = 0;
            u16 rep = 0;
            s32 ex;
            if (sym == 16) {
                if (num == 0) return -1;
                val = lengths[num - 1];
                ex = read_bits(s, 2);
                if (ex < 0) return -1;
                rep = (u16)(3 + ex);
            } else if (sym == 17) {
                ex = read_bits(s, 3);
                if (ex < 0) return -1;
                rep = (u16)(3 + ex);
            } else {
                ex = read_bits(s, 7);
                if (ex < 0) return -1;
                rep = (u16)(11 + ex);
            }
            if ((u16)(num + rep) > (u16)(hlit + hdist)) return -1;
            while (rep-- > 0) {
                lengths[num++] = val;
            }
        }
    }

    if (build_tree(lt, lengths, (u16)hlit) != 0) return -1;
    if (build_tree(dt, lengths + hlit, (u16)hdist) != 0) return -1;
    return 0;
}

static int inflate_block_data(TinfState *s, const TinfTree *lt, const TinfTree *dt) {
    static const u16 len_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const u8 len_bits[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const u16 dist_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
        12289, 16385, 24577
    };
    static const u8 dist_bits[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        s16 sym = decode_symbol(s, lt);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (emit_byte(s, (u8)sym) != 0) {
                return s->stopped ? 0 : -1;
            }
        } else if (sym == 256) {
            return 0;
        } else {
            u16 lidx = (u16)(sym - 257);
            u16 length;
            s32 ex;
            s16 dsym;
            u16 dist;
            u16 k;

            if (lidx >= 29) return -1;
            ex = read_bits(s, len_bits[lidx]);
            if (ex < 0) return -1;
            length = (u16)(len_base[lidx] + (u16)ex);

            dsym = decode_symbol(s, dt);
            if (dsym < 0 || dsym >= 30) return -1;
            ex = read_bits(s, dist_bits[dsym]);
            if (ex < 0) return -1;
            dist = (u16)(dist_base[dsym] + (u16)ex);
            if (dist == 0 || dist > WIN_SIZE) return -1;

            for (k = 0; k < length; k++) {
                u8 b = s_win[(u16)((s->win_pos - dist) & WIN_MASK)];
                if (emit_byte(s, b) != 0) {
                    return s->stopped ? 0 : -1;
                }
            }
        }
    }
}

static int inflate_uncompressed(TinfState *s) {
    u8 hdr[4];
    u16 i, len, nlen;

    /* Align to byte boundary */
    s->bitbuf = 0;
    s->bitcnt = 0;

    for (i = 0; i < 4; i++) {
        int b = next_byte(s);
        if (b < 0) return -1;
        hdr[i] = (u8)b;
    }
    len = (u16)hdr[0] | ((u16)hdr[1] << 8);
    nlen = (u16)hdr[2] | ((u16)hdr[3] << 8);
    if ((u16)(len ^ 0xFFFFU) != nlen) {
        return -1;
    }

    for (i = 0; i < len; i++) {
        int b = next_byte(s);
        if (b < 0) return -1;
        if (emit_byte(s, (u8)b) != 0) {
            return s->stopped ? 0 : -1;
        }
    }
    return 0;
}

int tinf_inflate_stream(FILE *fp, u32 comp_size, TinfEmitFn emit, void *ud) {
    TinfState *s = &s_tinf;
    int bfinal;

    memset(s, 0, sizeof(*s));
    s->fp = fp;
    s->rem_in = comp_size;
    s->emit = emit;
    s->ud = ud;

    do {
        s32 btype;
        bfinal = getbit(s);
        if (bfinal < 0) return -1;
        btype = read_bits(s, 2);
        if (btype < 0) return -1;

        if (btype == 0) {
            if (inflate_uncompressed(s) != 0) return -1;
        } else if (btype == 1) {
            build_fixed_trees(&s->ltree, &s->dtree);
            if (inflate_block_data(s, &s->ltree, &s->dtree) != 0) return -1;
        } else if (btype == 2) {
            if (decode_trees(s, &s->ltree, &s->dtree) != 0) return -1;
            if (inflate_block_data(s, &s->ltree, &s->dtree) != 0) return -1;
        } else {
            return -1;
        }
        if (s->stopped) {
            return 0;
        }
    } while (!bfinal);

    if (flush_out(s) != 0 && !s->stopped) {
        return -1;
    }
    return 0;
}
