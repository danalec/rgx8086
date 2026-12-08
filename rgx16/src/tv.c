/* SPDX-License-Identifier: Apache-2.0 */

#include "tv.h"
#include "stream.h"
#include "walk.h"
#include <direct.h>
#include <stdio.h>
#include <string.h>

#define TV_MANIFEST_MAGIC   "RGXTVM01"
#define TV_PACK_MAGIC       "RGXTVP01"
#define TV_FORMAT_VERSION   1UL
#define TV_MANIFEST_VERSION 5UL
#define TV_PACK_HDR_SIZE    32U
#define TV_REC_TAIL_SIZE    101U
#define TV_MAX_PACKS        32U
#define TV_PACK_TARGET      2097152UL
#define TV_NOISE_THRESHOLD  3800000000UL
#define TV_IO_SIZE          2048U

/* Exact background byte-frequency rank table from rgx-core/src/frequency.rs */
static const u8 s_rank[256] = {
    55, 52, 51, 50, 49, 48, 47, 46, 45, 103, 242, 66, 67, 229, 44, 43, 42, 41, 40, 39, 38, 37, 36,
    35, 34, 33, 56, 32, 31, 30, 29, 28, 255, 148, 164, 149, 136, 160, 155, 173, 221, 222, 134, 122,
    232, 202, 215, 224, 208, 220, 204, 187, 183, 179, 177, 168, 178, 200, 226, 195, 154, 184, 174,
    126, 120, 191, 157, 194, 170, 189, 162, 161, 150, 193, 142, 137, 171, 176, 185, 167, 186, 112,
    175, 192, 188, 156, 140, 143, 123, 133, 128, 147, 138, 146, 114, 223, 151, 249, 216, 238, 236,
    253, 227, 218, 230, 247, 135, 180, 241, 233, 246, 244, 231, 139, 245, 243, 251, 235, 201, 196,
    240, 214, 152, 182, 205, 181, 127, 27, 212, 211, 210, 213, 228, 197, 169, 159, 131, 172, 105,
    80, 98, 96, 97, 81, 207, 145, 116, 115, 144, 130, 153, 121, 107, 132, 109, 110, 124, 111, 82,
    108, 118, 141, 113, 129, 119, 125, 165, 117, 92, 106, 83, 72, 99, 93, 65, 79, 166, 237, 163,
    199, 190, 225, 209, 203, 198, 217, 219, 206, 234, 248, 158, 239, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255
};

static u32 s_crc_tab[256];
static int s_crc_ready = 0;
static StreamCtx s_tv_stream;
static u8 s_tv_buf[TV_IO_SIZE];

static void init_crc_table(void) {
    u16 i, j;
    if (s_crc_ready) return;
    for (i = 0; i < 256U; i++) {
        u32 c = (u32)i;
        for (j = 0; j < 8U; j++) {
            c = (c & 1UL) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1);
        }
        s_crc_tab[i] = c;
    }
    s_crc_ready = 1;
}

static u32 crc32_update(u32 crc, const u8 *buf, u16 len) {
    u16 i;
    init_crc_table();
    crc = ~crc;
    for (i = 0; i < len; i++) {
        crc = s_crc_tab[(u8)(crc ^ buf[i])] ^ (crc >> 8);
    }
    return ~crc;
}

static u32 rd32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 rd64_le(const u8 *p) {
    u64 lo = (u64)rd32_le(p);
    u64 hi = (u64)rd32_le(p + 4);
    return lo | (hi << 32);
}

static void wr32_le(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFUL);
    p[1] = (u8)((v >> 8) & 0xFFUL);
    p[2] = (u8)((v >> 16) & 0xFFUL);
    p[3] = (u8)((v >> 24) & 0xFFUL);
}

static void wr64_le(u8 *p, u64 v) {
    wr32_le(p, (u32)(v & 0xFFFFFFFFUL));
    wr32_le(p + 4, (u32)((v >> 32) & 0xFFFFFFFFUL));
}

static void norm_dir(char *dst, u16 cap, const char *src) {
    u16 i = 0;
    while (src[i] != '\0' && i < (u16)(cap - 1U)) {
        dst[i] = (src[i] == '/') ? '\\' : src[i];
        i++;
    }
    dst[i] = '\0';
    while (i > 1U && dst[i - 1U] == '\\') {
        if (i == 3U && dst[1] == ':') break;
        dst[--i] = '\0';
    }
}

static void join_dos(char *dst, u16 cap, const char *dir, const char *name) {
    u16 dlen = (u16)strlen(dir);
    u16 nlen = (u16)strlen(name);
    u16 pos = 0;
    if (strcmp(dir, ".") == 0) {
        if (nlen >= cap) nlen = (u16)(cap - 1U);
        memcpy(dst, name, nlen);
        dst[nlen] = '\0';
        return;
    }
    if (dlen >= cap - 1U) dlen = (u16)(cap - 2U);
    memcpy(dst, dir, dlen);
    pos = dlen;
    if (pos > 0 && dst[pos - 1U] != '\\' && dst[pos - 1U] != ':') {
        dst[pos++] = '\\';
    }
    if (nlen > (u16)(cap - 1U - pos)) nlen = (u16)(cap - 1U - pos);
    memcpy(dst + pos, name, nlen);
    dst[pos + nlen] = '\0';
}

/* --- 512-bit valvular conduit n-gram signature --- */

static void sig512_insert(u64 w[8], const u8 g[4]) {
    u32 cost;
    u64 h1, h2;
    u16 wf, bf, wr, br;

    cost = (u32)s_rank[g[0]] * (u32)s_rank[g[1]];
    cost = cost * (u32)s_rank[g[2]];
    cost = cost * (u32)s_rank[g[3]];
    if (cost > TV_NOISE_THRESHOLD) {
        return;
    }

    h1 = 0xCBF29CE484222325ULL;
    {
        u16 i;
        for (i = 0; i < 4U; i++) {
            u64 r = (u64)s_rank[g[i]];
            h1 ^= (u64)g[i] ^ (r << 4);
            h1 *= 0x100000001B3ULL;
        }
    }
    wf = (u16)((h1 >> 6) & 3ULL);
    bf = (u16)(h1 & 63ULL);
    w[wf] |= (1ULL << bf);

    h2 = 0x9E3779B97F4A7C15ULL;
    {
        s16 i;
        for (i = 3; i >= 0; i--) {
            u64 r = (u64)s_rank[g[i]];
            h2 ^= (u64)g[i] ^ (r << 5);
            h2 = ((h2 << 11) | (h2 >> 53)) * 0x517CC1B727220A95ULL;
        }
    }
    wr = (u16)(4U + (u16)((h2 >> 6) & 3ULL));
    br = (u16)(h2 & 63ULL);
    w[wr] |= (1ULL << br);
}

static int sig512_contains_query(const u64 file_w[8], const u64 q_w[8]) {
    u16 i;
    int all_zero = 1;
    for (i = 0; i < 8U; i++) {
        if (file_w[i] != 0ULL) {
            all_zero = 0;
            break;
        }
    }
    if (all_zero) {
        return 1;
    }
    for (i = 0; i < 8U; i++) {
        if ((file_w[i] & q_w[i]) != q_w[i]) {
            return 0;
        }
    }
    return 1;
}

static int is_plain_literal_pattern(const char *pat) {
    const char *p = pat;
    while (*p != '\0') {
        char c = *p++;
        if (c == '^' || c == '$' || c == '.' || c == '*' || c == '+' ||
            c == '?' || c == '(' || c == ')' || c == '[' || c == ']' ||
            c == '{' || c == '}' || c == '|' || c == '\\') {
            return 0;
        }
    }
    return 1;
}

static int build_query_sig(const RgxOpts *opts, u64 q_w[8]) {
    u16 len, i;
    int inserted = 0;
    const u8 *bytes;

    memset(q_w, 0, sizeof(u64) * 8U);
    if (opts->invert_match || opts->ignore_case) {
        return 0;
    }
    if (!opts->fixed_strings && !is_plain_literal_pattern(opts->pattern)) {
        return 0;
    }
    len = (u16)strlen(opts->pattern);
    if (len < 4U) {
        return 0;
    }
    bytes = (const u8 *)opts->pattern;
    for (i = 0; (u16)(i + 4U) <= len; i++) {
        sig512_insert(q_w, bytes + i);
        inserted = 1;
    }
    return inserted ? 1 : 0;
}

/* --- Streaming binary readers/writers --- */

static int read_exact(FILE *fp, u8 *buf, u16 len) {
    return fread(buf, 1, len, fp) == (size_t)len ? 0 : -1;
}

static int skip_bytes(FILE *fp, u32 n) {
    return fseek(fp, (long)n, SEEK_CUR) == 0 ? 0 : -1;
}

typedef struct {
    u32 pack_id;
    char filename[20];
    u32 file_count;
    u32 content_len;
    u32 content_crc32;
    FILE *fp;
} TvPackSlot;

static TvPackSlot s_packs[TV_MAX_PACKS];

static int parse_manifest_head(FILE *mf, u64 *out_gen, u32 *out_npacks, u32 *out_nfiles) {
    u8 hdr[44];
    u32 ver, root_len, npacks, i;
    u64 fcnt64;

    if (read_exact(mf, hdr, 44) != 0) return -1;
    if (memcmp(hdr, TV_MANIFEST_MAGIC, 8) != 0) return -1;
    ver = rd32_le(hdr + 8);
    if (ver != TV_MANIFEST_VERSION) return -1;
    *out_gen = rd64_le(hdr + 12);

    if (read_exact(mf, hdr, 4) != 0) return -1;
    root_len = rd32_le(hdr);
    if (root_len > 0UL && skip_bytes(mf, root_len) != 0) return -1;

    if (read_exact(mf, hdr, 4) != 0) return -1;
    npacks = rd32_le(hdr);
    if (npacks > TV_MAX_PACKS) return -1;
    *out_npacks = npacks;

    memset(s_packs, 0, sizeof(s_packs));
    for (i = 0; i < npacks; i++) {
        u8 pb[16];
        u32 fn_len, take;
        if (read_exact(mf, pb, 8) != 0) return -1;
        s_packs[i].pack_id = rd32_le(pb);
        fn_len = rd32_le(pb + 4);
        take = fn_len < 19UL ? fn_len : 19UL;
        if (take > 0UL && read_exact(mf, (u8 *)s_packs[i].filename, (u16)take) != 0) return -1;
        s_packs[i].filename[take] = '\0';
        if (fn_len > take && skip_bytes(mf, fn_len - take) != 0) return -1;
        if (read_exact(mf, pb, 16) != 0) return -1;
        s_packs[i].file_count = rd32_le(pb);
        s_packs[i].content_len = (u32)rd64_le(pb + 4);
        s_packs[i].content_crc32 = rd32_le(pb + 12);
    }

    if (read_exact(mf, hdr, 8) != 0) return -1;
    fcnt64 = rd64_le(hdr);
    *out_nfiles = (u32)fcnt64;
    return 0;
}

int tv_inspect_store(const char *store_dir) {
    char clean_dir[128], mpath[144];
    FILE *mf;
    long fsize;
    u32 payload_rem, crc_calc = 0, crc_stored;
    u64 gen = 0;
    u32 npacks = 0, nfiles = 0, active = 0, i;
    u32 total_payload = 0;

    norm_dir(clean_dir, sizeof(clean_dir), store_dir);
    join_dos(mpath, sizeof(mpath), clean_dir, "MANIFEST.TVM");
    mf = fopen(mpath, "rb");
    if (!mf) {
        fprintf(stderr, "rgx16: tv-inspect: cannot open %s\n", mpath);
        return 2;
    }

    if (fseek(mf, 0L, SEEK_END) != 0 || (fsize = ftell(mf)) < 64L) {
        fclose(mf);
        fprintf(stderr, "rgx16: tv-inspect: truncated manifest\n");
        return 2;
    }

    fseek(mf, 0L, SEEK_SET);
    payload_rem = (u32)(fsize - 4L);
    while (payload_rem > 0UL) {
        u16 want = payload_rem > TV_IO_SIZE ? TV_IO_SIZE : (u16)payload_rem;
        if (read_exact(mf, s_tv_buf, want) != 0) {
            fclose(mf);
            fprintf(stderr, "rgx16: tv-inspect: read error\n");
            return 2;
        }
        crc_calc = crc32_update(crc_calc, s_tv_buf, want);
        payload_rem -= (u32)want;
    }
    if (read_exact(mf, s_tv_buf, 4) != 0) {
        fclose(mf);
        return 2;
    }
    crc_stored = rd32_le(s_tv_buf);
    if (crc_calc != crc_stored) {
        fclose(mf);
        fprintf(stderr, "rgx16: tv-inspect: manifest CRC32 mismatch\n");
        return 2;
    }

    fseek(mf, 0L, SEEK_SET);
    if (parse_manifest_head(mf, &gen, &npacks, &nfiles) != 0) {
        fclose(mf);
        fprintf(stderr, "rgx16: tv-inspect: invalid manifest\n");
        return 2;
    }

    for (i = 0; i < nfiles; i++) {
        u8 rec[TV_REC_TAIL_SIZE];
        u32 plen;
        if (read_exact(mf, rec, 12) != 0) {
            fclose(mf);
            return 2;
        }
        plen = rd32_le(rec + 8);
        if (plen > 0UL && skip_bytes(mf, plen) != 0) {
            fclose(mf);
            return 2;
        }
        if (read_exact(mf, rec, TV_REC_TAIL_SIZE) != 0) {
            fclose(mf);
            return 2;
        }
        if ((rec[100] & 0x02U) == 0U) {
            active++;
        }
    }
    fclose(mf);

    for (i = 0; i < npacks; i++) {
        total_payload += s_packs[i].content_len;
    }

    printf("Tesla Valve Store: %s\n", clean_dir);
    printf("  manifest_version: %lu\n", TV_MANIFEST_VERSION);
    printf("  generation: %lu\n", (u32)gen);
    printf("  packs: %lu\n", npacks);
    printf("  files: %lu active / %lu total\n", active, nfiles);
    printf("  payload_bytes: %lu\n", total_payload);
    for (i = 0; i < npacks; i++) {
        printf("  pack %lu: %s (%lu files, %lu bytes, crc32=0x%08lx)\n",
               s_packs[i].pack_id, s_packs[i].filename, s_packs[i].file_count,
               s_packs[i].content_len, s_packs[i].content_crc32);
    }
    return 0;
}

static TvPackSlot *find_pack_slot(u32 pack_id, u32 npacks) {
    u32 i;
    for (i = 0; i < npacks; i++) {
        if (s_packs[i].pack_id == pack_id) {
            return &s_packs[i];
        }
    }
    return NULL;
}

static void close_pack_slots(u32 npacks) {
    u32 i;
    for (i = 0; i < npacks; i++) {
        if (s_packs[i].fp != NULL) {
            fclose(s_packs[i].fp);
            s_packs[i].fp = NULL;
        }
    }
}

int tv_search_store(const char *store_dir, RgxOpts *opts, const RgxRegex *re) {
    char clean_dir[128], mpath[144];
    FILE *mf;
    u64 gen = 0, qsig[8];
    u32 npacks = 0, nfiles = 0, i;
    int has_qsig;

    norm_dir(clean_dir, sizeof(clean_dir), store_dir);
    join_dos(mpath, sizeof(mpath), clean_dir, "MANIFEST.TVM");
    mf = fopen(mpath, "rb");
    if (!mf) {
        fprintf(stderr, "rgx16: tv: cannot open %s\n", mpath);
        return 2;
    }

    if (parse_manifest_head(mf, &gen, &npacks, &nfiles) != 0) {
        fclose(mf);
        fprintf(stderr, "rgx16: tv: invalid manifest %s\n", mpath);
        return 2;
    }

    has_qsig = build_query_sig(opts, qsig);

    for (i = 0; i < nfiles; i++) {
        u8 head12[12], tail[TV_REC_TAIL_SIZE];
        char rel_path[128];
        u32 plen, take, pack_id, offset, length;
        u64 file_sig[8];
        u8 flags;
        u16 k;
        TvPackSlot *slot;

        if (read_exact(mf, head12, 12) != 0) break;
        plen = rd32_le(head12 + 8);
        take = plen < 127UL ? plen : 127UL;
        if (take > 0UL && read_exact(mf, (u8 *)rel_path, (u16)take) != 0) break;
        rel_path[take] = '\0';
        if (plen > take && skip_bytes(mf, plen - take) != 0) break;

        if (read_exact(mf, tail, TV_REC_TAIL_SIZE) != 0) break;
        pack_id = rd32_le(tail);
        offset = (u32)rd64_le(tail + 4);
        length = (u32)rd64_le(tail + 12);
        flags = tail[100];

        if ((flags & 0x02U) != 0U) continue; /* deleted */
        if ((flags & 0x01U) != 0U || length == 0UL) continue; /* empty */
        if ((flags & 0x04U) != 0U && !opts->search_binary) continue; /* binary */

        if (has_qsig && (flags & 0x08U) == 0U) {
            for (k = 0; k < 8U; k++) {
                file_sig[k] = rd64_le(tail + 36 + (k * 8U));
            }
            if (!sig512_contains_query(file_sig, qsig)) {
                continue;
            }
        }

        slot = find_pack_slot(pack_id, npacks);
        if (!slot) continue;

        if (slot->fp == NULL) {
            char ppath[144];
            u8 phdr[TV_PACK_HDR_SIZE];
            join_dos(ppath, sizeof(ppath), clean_dir, slot->filename);
            slot->fp = fopen(ppath, "rb");
            if (!slot->fp) {
                close_pack_slots(npacks);
                fclose(mf);
                fprintf(stderr, "rgx16: tv: cannot open pack %s\n", ppath);
                return 2;
            }
            if (read_exact(slot->fp, phdr, TV_PACK_HDR_SIZE) != 0 ||
                memcmp(phdr, TV_PACK_MAGIC, 8) != 0 ||
                rd32_le(phdr + 8) != TV_FORMAT_VERSION) {
                close_pack_slots(npacks);
                fclose(mf);
                fprintf(stderr, "rgx16: tv: invalid pack header %s\n", ppath);
                return 2;
            }
        }

        if (fseek(slot->fp, (long)(TV_PACK_HDR_SIZE + offset), SEEK_SET) != 0) {
            continue;
        }

        stream_begin(&s_tv_stream, opts, re, rel_path);
        {
            u32 rem = length;
            while (rem > 0UL && !s_tv_stream.stopped) {
                u16 want = rem > TV_IO_SIZE ? TV_IO_SIZE : (u16)rem;
                size_t got = fread(s_tv_buf, 1, want, slot->fp);
                if (got == 0) break;
                stream_feed(&s_tv_stream, s_tv_buf, (u16)got);
                rem -= (u32)got;
            }
        }
        if (stream_finish(&s_tv_stream)) {
            opts->match_found = 1;
        }
    }

    close_pack_slots(npacks);
    fclose(mf);
    return opts->match_found ? 0 : 1;
}

/* --- Streaming store builder (--tv-build) --- */

typedef struct {
    char store_dir[128];
    FILE *pack_fp;
    FILE *recs_fp;
    u32 pack_id;
    u32 pack_files;
    u32 pack_bytes;
    u32 pack_crc;
    u32 total_files;
    u32 total_bytes;
    u32 npacks;
    TvPackSlot packs[TV_MAX_PACKS];
    int failed;
} TvBuildCtx;

static TvBuildCtx s_build;

static int open_new_pack(TvBuildCtx *b) {
    char ppath[144];
    u8 zeros[TV_PACK_HDR_SIZE];

    if (b->pack_id >= TV_MAX_PACKS) {
        return -1;
    }
    sprintf(b->packs[b->pack_id].filename, "PACK%04lu.TVP", b->pack_id);
    b->packs[b->pack_id].pack_id = b->pack_id;
    join_dos(ppath, sizeof(ppath), b->store_dir, b->packs[b->pack_id].filename);

    b->pack_fp = fopen(ppath, "w+b");
    if (!b->pack_fp) return -1;
    memset(zeros, 0, sizeof(zeros));
    if (fwrite(zeros, 1, TV_PACK_HDR_SIZE, b->pack_fp) != TV_PACK_HDR_SIZE) {
        return -1;
    }
    b->pack_files = 0;
    b->pack_bytes = 0;
    b->pack_crc = 0;
    return 0;
}

static int finalize_current_pack(TvBuildCtx *b) {
    u8 hdr[TV_PACK_HDR_SIZE];
    u32 idx = b->pack_id;

    memcpy(hdr, TV_PACK_MAGIC, 8);
    wr32_le(hdr + 8, TV_FORMAT_VERSION);
    wr32_le(hdr + 12, idx);
    wr32_le(hdr + 16, b->pack_files);
    wr64_le(hdr + 20, (u64)b->pack_bytes);
    wr32_le(hdr + 28, b->pack_crc);

    if (fseek(b->pack_fp, 0L, SEEK_SET) != 0) return -1;
    if (fwrite(hdr, 1, TV_PACK_HDR_SIZE, b->pack_fp) != TV_PACK_HDR_SIZE) return -1;
    fclose(b->pack_fp);
    b->pack_fp = NULL;

    b->packs[idx].file_count = b->pack_files;
    b->packs[idx].content_len = b->pack_bytes;
    b->packs[idx].content_crc32 = b->pack_crc;
    b->npacks++;
    return 0;
}

static u8 s_win[TV_IO_SIZE + 3U];

static int tv_build_file_cb(const char *path, void *ud) {
    TvBuildCtx *b = (TvBuildCtx *)ud;
    FILE *in;
    long fsize_l;
    u32 fsize, file_crc = 0, offset;
    int is_binary = 0, is_empty;
    u64 sig[8];
    u8 tail3[3];
    u16 tail_len = 0;
    size_t got;

    in = fopen(path, "rb");
    if (!in) {
        fprintf(stderr, "rgx16: tv-build: cannot open %s\n", path);
        b->failed = 1;
        return -1;
    }
    if (fseek(in, 0L, SEEK_END) != 0 || (fsize_l = ftell(in)) < 0L) {
        fclose(in);
        b->failed = 1;
        return -1;
    }
    fseek(in, 0L, SEEK_SET);
    fsize = (u32)fsize_l;

    if (b->pack_files > 0UL && (b->pack_bytes + fsize) > TV_PACK_TARGET) {
        if (finalize_current_pack(b) != 0) {
            fclose(in);
            b->failed = 1;
            return -1;
        }
        b->pack_id++;
        if (open_new_pack(b) != 0) {
            fclose(in);
            b->failed = 1;
            return -1;
        }
    }

    offset = b->pack_bytes;
    is_empty = (fsize == 0UL);
    memset(sig, 0, sizeof(sig));

    while ((got = fread(s_tv_buf, 1, TV_IO_SIZE, in)) > 0) {
        u16 n = (u16)got;
        u16 i;
        if (fwrite(s_tv_buf, 1, n, b->pack_fp) != n) {
            fclose(in);
            b->failed = 1;
            return -1;
        }
        b->pack_crc = crc32_update(b->pack_crc, s_tv_buf, n);
        file_crc = crc32_update(file_crc, s_tv_buf, n);
        b->pack_bytes += (u32)n;

        for (i = 0; i < n; i++) {
            if (s_tv_buf[i] == 0) is_binary = 1;
        }
        if (!is_binary) {
            u16 wlen = (u16)(tail_len + n);
            if (tail_len > 0U) memcpy(s_win, tail3, tail_len);
            memcpy(s_win + tail_len, s_tv_buf, n);
            for (i = 0; (u16)(i + 4U) <= wlen; i++) {
                sig512_insert(sig, s_win + i);
            }
            if (wlen >= 3U) {
                memcpy(tail3, s_win + wlen - 3U, 3U);
                tail_len = 3U;
            } else {
                memcpy(tail3, s_win, wlen);
                tail_len = wlen;
            }
        }
    }
    fclose(in);

    if (is_empty || is_binary) {
        memset(sig, 0, sizeof(sig));
    }

    {
        u32 plen = (u32)strlen(path);
        u8 head12[12], tail[TV_REC_TAIL_SIZE];
        u16 k;
        u8 flags = 0;
        if (is_empty) flags |= 0x01U;
        if (is_binary) flags |= 0x04U;

        wr64_le(head12, (u64)b->total_files);
        wr32_le(head12 + 8, plen);
        if (fwrite(head12, 1, 12, b->recs_fp) != 12) { b->failed = 1; return -1; }
        if (fwrite(path, 1, (size_t)plen, b->recs_fp) != (size_t)plen) { b->failed = 1; return -1; }

        wr32_le(tail, b->pack_id);
        wr64_le(tail + 4, (u64)offset);
        wr64_le(tail + 12, (u64)fsize);
        wr64_le(tail + 20, 0ULL);
        wr32_le(tail + 28, 0UL);
        wr32_le(tail + 32, file_crc);
        for (k = 0; k < 8U; k++) {
            wr64_le(tail + 36 + (k * 8U), sig[k]);
        }
        tail[100] = flags;
        if (fwrite(tail, 1, TV_REC_TAIL_SIZE, b->recs_fp) != TV_REC_TAIL_SIZE) {
            b->failed = 1;
            return -1;
        }
    }

    b->pack_files++;
    b->total_files++;
    b->total_bytes += fsize;
    return 0;
}

static int write_crc_chunk(FILE *mf, u32 *crc, const u8 *buf, u16 len) {
    if (len == 0U) return 0;
    *crc = crc32_update(*crc, buf, len);
    return fwrite(buf, 1, len, mf) == (size_t)len ? 0 : -1;
}

int tv_build_store(const char *store_dir, const char *src_dir) {
    char clean_src[128], tmp_path[144], mpath[144];
    FILE *mf;
    u32 crc = 0;
    u32 i;

    memset(&s_build, 0, sizeof(s_build));
    norm_dir(s_build.store_dir, sizeof(s_build.store_dir), store_dir);
    norm_dir(clean_src, sizeof(clean_src), src_dir);
    mkdir(s_build.store_dir);

    join_dos(tmp_path, sizeof(tmp_path), s_build.store_dir, "RECS.TMP");
    s_build.recs_fp = fopen(tmp_path, "w+b");
    if (!s_build.recs_fp) {
        fprintf(stderr, "rgx16: tv-build: cannot create %s\n", tmp_path);
        return 2;
    }

    if (open_new_pack(&s_build) != 0) {
        fclose(s_build.recs_fp);
        remove(tmp_path);
        fprintf(stderr, "rgx16: tv-build: cannot create pack file\n");
        return 2;
    }

    if (walk_each_file(clean_src, tv_build_file_cb, &s_build) != 0 || s_build.failed) {
        if (s_build.pack_fp) fclose(s_build.pack_fp);
        fclose(s_build.recs_fp);
        remove(tmp_path);
        return 2;
    }

    if (finalize_current_pack(&s_build) != 0) {
        fclose(s_build.recs_fp);
        remove(tmp_path);
        return 2;
    }

    join_dos(mpath, sizeof(mpath), s_build.store_dir, "MANIFEST.TVM");
    mf = fopen(mpath, "wb");
    if (!mf) {
        fclose(s_build.recs_fp);
        remove(tmp_path);
        fprintf(stderr, "rgx16: tv-build: cannot create %s\n", mpath);
        return 2;
    }

    {
        u8 mhdr[48];
        u32 rlen = (u32)strlen(clean_src);
        memcpy(mhdr, TV_MANIFEST_MAGIC, 8);
        wr32_le(mhdr + 8, TV_MANIFEST_VERSION);
        wr64_le(mhdr + 12, 1ULL);
        wr64_le(mhdr + 20, 0ULL);
        wr64_le(mhdr + 28, 0ULL);
        wr64_le(mhdr + 36, 0ULL);
        wr32_le(mhdr + 44, rlen);
        if (write_crc_chunk(mf, &crc, mhdr, 48) != 0 ||
            write_crc_chunk(mf, &crc, (const u8 *)clean_src, (u16)rlen) != 0) {
            fclose(mf); fclose(s_build.recs_fp); remove(tmp_path); return 2;
        }
    }

    {
        u8 cnt4[4];
        wr32_le(cnt4, s_build.npacks);
        if (write_crc_chunk(mf, &crc, cnt4, 4) != 0) {
            fclose(mf); fclose(s_build.recs_fp); remove(tmp_path); return 2;
        }
        for (i = 0; i < s_build.npacks; i++) {
            u8 p1[8], p2[16];
            u32 fnlen = (u32)strlen(s_build.packs[i].filename);
            wr32_le(p1, s_build.packs[i].pack_id);
            wr32_le(p1 + 4, fnlen);
            wr32_le(p2, s_build.packs[i].file_count);
            wr64_le(p2 + 4, (u64)s_build.packs[i].content_len);
            wr32_le(p2 + 12, s_build.packs[i].content_crc32);
            if (write_crc_chunk(mf, &crc, p1, 8) != 0 ||
                write_crc_chunk(mf, &crc, (const u8 *)s_build.packs[i].filename, (u16)fnlen) != 0 ||
                write_crc_chunk(mf, &crc, p2, 16) != 0) {
                fclose(mf); fclose(s_build.recs_fp); remove(tmp_path); return 2;
            }
        }
    }

    {
        u8 fcnt8[8];
        size_t got;
        wr64_le(fcnt8, (u64)s_build.total_files);
        if (write_crc_chunk(mf, &crc, fcnt8, 8) != 0) {
            fclose(mf); fclose(s_build.recs_fp); remove(tmp_path); return 2;
        }
        fseek(s_build.recs_fp, 0L, SEEK_SET);
        while ((got = fread(s_tv_buf, 1, TV_IO_SIZE, s_build.recs_fp)) > 0) {
            if (write_crc_chunk(mf, &crc, s_tv_buf, (u16)got) != 0) {
                fclose(mf); fclose(s_build.recs_fp); remove(tmp_path); return 2;
            }
        }
    }

    fclose(s_build.recs_fp);
    remove(tmp_path);

    {
        u8 trailer[4];
        wr32_le(trailer, crc);
        if (fwrite(trailer, 1, 4, mf) != 4) {
            fclose(mf);
            return 2;
        }
    }
    fclose(mf);

    printf("tv-build: %lu files in %lu pack(s) (%lu bytes) -> %s\n",
           s_build.total_files, s_build.npacks, s_build.total_bytes, s_build.store_dir);
    return 0;
}
