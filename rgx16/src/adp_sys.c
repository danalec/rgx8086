/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_sys.h"
#include <string.h>

/* --- FAT12 / FAT16 floppy/disk image adapter (.IMG/.IMA/.VFD) --- */

typedef struct {
    FILE *fp;
    const RgxOpts *opts;
    const RgxRegex *re;
    const char *img_path;
    u16 spc;
    u32 fat_start;
    u32 root_start;
    u16 root_ents;
    u32 data_start;
    u32 max_clus;
    int is_fat16;
    int any_match;
} FatCtx;

static u16 fat_next_cluster(const FatCtx *fc, u16 clus) {
    u8 b[2];
    if (fc->is_fat16) {
        u32 off = fc->fat_start + (u32)clus * 2UL;
        if (fseek(fc->fp, (long)off, SEEK_SET) != 0 || fread(b, 1, 2U, fc->fp) != 2U) {
            return 0xFFFFU;
        }
        return rd16(b);
    } else {
        u32 off = fc->fat_start + (u32)clus + ((u32)clus / 2UL);
        u16 w;
        if (fseek(fc->fp, (long)off, SEEK_SET) != 0 || fread(b, 1, 2U, fc->fp) != 2U) {
            return 0x0FFFU;
        }
        w = rd16(b);
        return (clus & 1U) ? (u16)(w >> 4) : (u16)(w & 0x0FFFU);
    }
}

static int fat_is_eof(const FatCtx *fc, u16 clus) {
    if (clus < 2U || (u32)clus >= fc->max_clus + 2UL) {
        return 1;
    }
    return fc->is_fat16 ? (clus >= 0xFFF8U) : (clus >= 0x0FF8U);
}

static void fat_format_83(const u8 *ent, char *out) {
    u16 i = 8U;
    u16 e = 3U;
    u16 pos = 0U;
    while (i > 0U && ent[i - 1U] == ' ') {
        i--;
    }
    memcpy(out, ent, i);
    pos = i;
    while (e > 0U && ent[8U + e - 1U] == ' ') {
        e--;
    }
    if (e > 0U) {
        out[pos++] = '.';
        memcpy(out + pos, ent + 8, e);
        pos = (u16)(pos + e);
    }
    out[pos] = '\0';
}

static int fat_stream_file(FatCtx *fc, const char *inner, u16 start_clus, u32 file_size) {
    u16 clus = start_clus;
    u32 rem = file_size;
    u32 clus_bytes = (u32)fc->spc * 512UL;
    u16 steps = 0U;
    int first = 1;

    build_member_display(fc->img_path, inner);
    stream_begin(&g_stream, fc->opts, fc->re, g_disp);

    while (rem > 0UL && !fat_is_eof(fc, clus) && !g_stream.stopped && steps < 4096U) {
        u32 clus_off = fc->data_start + ((u32)(clus - 2U) * clus_bytes);
        u32 left_in_c = rem < clus_bytes ? rem : clus_bytes;

        steps++;
        if (fseek(fc->fp, (long)clus_off, SEEK_SET) != 0) {
            break;
        }
        while (left_in_c > 0UL && !g_stream.stopped) {
            u16 want = left_in_c > (u32)IO_CHUNK ? IO_CHUNK : (u16)left_in_c;
            size_t got = fread(g_iobuf, 1, want, fc->fp);
            if (got == 0) {
                break;
            }
            if (first) {
                first = 0;
                if (!fc->opts->search_binary && has_nul(g_iobuf, (u16)got)) {
                    return 0;
                }
            }
            stream_feed(&g_stream, g_iobuf, (u16)got);
            left_in_c -= (u32)got;
            rem -= (u32)got;
        }
        clus = fat_next_cluster(fc, clus);
    }

    return stream_finish(&g_stream);
}

static void fat_walk_dir(FatCtx *fc, const char *prefix, u16 dir_clus, int depth) {
    u32 clus_bytes = (u32)fc->spc * 512UL;
    u16 cur_clus = dir_clus;
    u16 ent_in_clus = (u16)(clus_bytes / 32UL);
    u16 total_root = fc->root_ents;
    u16 idx = 0U;
    u16 steps = 0U;

    if (depth > 8) {
        return;
    }

    for (;;) {
        u32 ent_off;
        u8 ent[32];
        u8 attr;
        u16 clus;
        u32 fsize;
        char name83[16];
        char inner[128];
        u16 plen;

        if (dir_clus == 0U) {
            if (idx >= total_root) {
                break;
            }
            ent_off = fc->root_start + (u32)idx * 32UL;
            idx++;
        } else {
            if (idx >= ent_in_clus) {
                cur_clus = fat_next_cluster(fc, cur_clus);
                idx = 0U;
                steps++;
                if (fat_is_eof(fc, cur_clus) || steps >= 512U) {
                    break;
                }
            }
            ent_off = fc->data_start + ((u32)(cur_clus - 2U) * clus_bytes) + (u32)idx * 32UL;
            idx++;
        }

        if (fseek(fc->fp, (long)ent_off, SEEK_SET) != 0 || fread(ent, 1, 32U, fc->fp) != 32U) {
            break;
        }
        if (ent[0] == 0x00U) {
            break;
        }
        if (ent[0] == 0xE5U || ent[0] == '.') {
            continue;
        }
        attr = ent[11];
        if (attr == 0x0FU || (attr & 0x08U) != 0U) {
            continue;
        }

        fat_format_83(ent, name83);
        if (name83[0] == '\0') {
            continue;
        }

        plen = (u16)strlen(prefix);
        if (plen > 0U) {
            u16 nlen = (u16)strlen(name83);
            if (plen + 1U + nlen >= sizeof(inner)) {
                continue;
            }
            memcpy(inner, prefix, plen);
            inner[plen] = '/';
            memcpy(inner + plen + 1U, name83, nlen + 1U);
        } else {
            strcpy(inner, name83);
        }

        clus = rd16(ent + 26);
        fsize = rd32(ent + 28);

        if ((attr & 0x10U) != 0U) {
            if (clus >= 2U) {
                fat_walk_dir(fc, inner, clus, depth + 1);
            }
        } else if (fsize > 0UL && clus >= 2U) {
            if (fat_stream_file(fc, inner, clus, fsize)) {
                fc->any_match = 1;
                if (fc->opts->files_with_matches) {
                    return;
                }
            }
        }

        if (fc->opts->files_with_matches && fc->any_match) {
            return;
        }
    }
}

int search_fat_img(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 boot[512];
    u16 bps, rsvd, root_ents, tot16, spf;
    u8 spc, nfats;
    u32 tot32, tot_sec, root_secs, data_secs, nclus;
    FatCtx fc;

    fseek(fp, 0L, SEEK_SET);
    if (fread(boot, 1, 512U, fp) != 512U) {
        return -2;
    }
    bps = rd16(boot + 11);
    spc = boot[13];
    rsvd = rd16(boot + 14);
    nfats = boot[16];
    root_ents = rd16(boot + 17);
    tot16 = rd16(boot + 19);
    spf = rd16(boot + 22);
    tot32 = rd32(boot + 32);

    if (bps != 512U || spc == 0U || spc > 64U || (spc & (spc - 1U)) != 0U ||
        rsvd == 0U || nfats == 0U || nfats > 2U || root_ents < 16U || spf == 0U) {
        return -2;
    }
    if (!((boot[510] == 0x55U && boot[511] == 0xAAU) ||
          memcmp(boot + 54, "FAT1", 4) == 0)) {
        return -2;
    }

    tot_sec = (tot16 != 0U) ? (u32)tot16 : tot32;
    root_secs = ((u32)root_ents * 32UL + 511UL) / 512UL;

    fc.fp = fp;
    fc.opts = opts;
    fc.re = re;
    fc.img_path = path;
    fc.spc = spc;
    fc.fat_start = (u32)rsvd * 512UL;
    fc.root_ents = root_ents;
    fc.root_start = fc.fat_start + (u32)nfats * (u32)spf * 512UL;
    fc.data_start = fc.root_start + root_secs * 512UL;
    if (tot_sec <= (fc.data_start / 512UL)) {
        return -2;
    }
    data_secs = tot_sec - (fc.data_start / 512UL);
    nclus = data_secs / (u32)spc;
    if (nclus == 0UL || nclus >= 65525UL) {
        return -2;
    }
    fc.max_clus = nclus;
    fc.is_fat16 = (nclus >= 4085UL) ? 1 : 0;
    fc.any_match = 0;

    fat_walk_dir(&fc, "", 0U, 0);
    return fc.any_match;
}

/* --- MZ / NE / LE / COM executable & strings extractor --- */

static void emit_ne_name_table(FILE *fp, u32 start_off, u32 end_off,
                               const char *first_tag, const char *rest_tag) {
    u32 pos = start_off;
    int first = 1;

    if (fseek(fp, (long)start_off, SEEK_SET) != 0) {
        return;
    }
    while ((end_off == 0UL || pos < end_off) && !g_stream.stopped) {
        u8 plen = 0U;
        u8 nbuf[128];
        u8 ord[2];

        if (fread(&plen, 1, 1U, fp) != 1U || plen == 0U) {
            break;
        }
        pos++;
        if (plen > 127U || fread(nbuf, 1, plen, fp) != plen || fread(ord, 1, 2U, fp) != 2U) {
            break;
        }
        pos += (u32)plen + 2UL;

        stream_feed(&g_stream, (const u8 *)(first ? first_tag : rest_tag),
                    (u16)strlen(first ? first_tag : rest_tag));
        stream_feed(&g_stream, nbuf, plen);
        stream_feed(&g_stream, (const u8 *)"\n", 1U);

        if (end_off == 0UL) {
            break;
        }
        first = 0;
    }
}

int search_exe_bin(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[64];
    size_t hgot;
    u8 run[256];
    u16 rlen = 0U;
    size_t got;

    fseek(fp, 0L, SEEK_SET);
    stream_begin(&g_stream, opts, re, path);

    hgot = fread(hdr, 1, 64U, fp);
    if (hgot >= 64U && hdr[0] == 'M' && hdr[1] == 'Z') {
        u16 lfarlc = rd16(hdr + 24);
        u32 lfanew = rd32(hdr + 60);
        stream_feed(&g_stream, (const u8 *)"HDR: MZ\n", 8U);

        if (lfarlc >= 0x40U && lfanew >= 64UL && fseek(fp, (long)lfanew, SEEK_SET) == 0) {
            u8 nh[64];
            if (fread(nh, 1, 64U, fp) == 64U) {
                if (nh[0] == 'N' && nh[1] == 'E') {
                    u32 res_off = lfanew + (u32)rd16(nh + 38);
                    u32 mod_off = lfanew + (u32)rd16(nh + 40);
                    u32 nres_off = rd32(nh + 44);
                    emit_ne_name_table(fp, res_off, mod_off, "NE-MOD: ", "NE-EXP: ");
                    if (nres_off > 0UL) {
                        emit_ne_name_table(fp, nres_off, 0UL, "NE-DESC: ", "NE-DESC: ");
                    }
                } else if (nh[0] == 'L' && (nh[1] == 'E' || nh[1] == 'X')) {
                    stream_feed(&g_stream, (const u8 *)"HDR: LE/LX\n", 11U);
                } else if (nh[0] == 'P' && nh[1] == 'E' && nh[2] == 0U && nh[3] == 0U) {
                    stream_feed(&g_stream, (const u8 *)"HDR: PE\n", 8U);
                }
            }
        }
    }

    fseek(fp, 0L, SEEK_SET);
    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0 && !g_stream.stopped) {
        u16 i;
        for (i = 0U; i < (u16)got && !g_stream.stopped; i++) {
            u8 b = g_iobuf[i];
            if (b >= 0x20U && b <= 0x7EU) {
                if (rlen < sizeof(run)) {
                    run[rlen++] = b;
                } else {
                    stream_feed(&g_stream, run, rlen);
                    rlen = 0U;
                    run[rlen++] = b;
                }
            } else {
                if (rlen >= 4U) {
                    stream_feed(&g_stream, run, rlen);
                    stream_feed(&g_stream, (const u8 *)"\n", 1U);
                }
                rlen = 0U;
            }
        }
    }
    if (rlen >= 4U && !g_stream.stopped) {
        stream_feed(&g_stream, run, rlen);
        stream_feed(&g_stream, (const u8 *)"\n", 1U);
    }

    return stream_finish(&g_stream);
}
