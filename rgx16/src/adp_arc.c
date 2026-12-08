/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_arc.h"
#include "tinf.h"
#include <string.h>

static int stream_stored_slice(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                               const char *arch_path, const char *member,
                               u32 size) {
    u32 rem = size;
    int first = 1;

    build_member_display(arch_path, member);
    stream_begin(&g_stream, opts, re, g_disp);

    while (rem > 0UL && !g_stream.stopped) {
        u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
        size_t got = fread(g_iobuf, 1, want, fp);
        if (got == 0) {
            break;
        }
        if (first) {
            first = 0;
            if (!opts->search_binary && has_nul(g_iobuf, (u16)got)) {
                return 0;
            }
        }
        stream_feed(&g_stream, g_iobuf, (u16)got);
        rem -= (u32)got;
    }
    if (rem > 0UL) {
        (void)fseek(fp, (long)rem, SEEK_CUR);
    }
    return stream_finish(&g_stream);
}

/* --- ARJ adapter (Stored method 0) --- */

static int arj_skip_ext_headers(FILE *fp) {
    for (;;) {
        u8 eb[2];
        u16 esz;
        if (fread(eb, 1, 2, fp) != 2) {
            return 0;
        }
        esz = rd16(eb);
        if (esz == 0U) {
            return 1;
        }
        if (fseek(fp, (long)esz + 4L, SEEK_CUR) != 0) {
            return 0;
        }
    }
}

int search_arj(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 rh[4];
    u16 bsize;
    int any_match = 0;
    char member[128];

    fseek(fp, 0L, SEEK_SET);
    if (fread(rh, 1, 4, fp) != 4) {
        return -2;
    }
    if (rd16(rh) != 0xEA60U) {
        return -2;
    }
    bsize = rd16(rh + 2);
    if (bsize == 0U) {
        return 0;
    }
    if (fseek(fp, (long)bsize + 4L, SEEK_CUR) != 0 || !arj_skip_ext_headers(fp)) {
        return 0;
    }

    for (;;) {
        u16 take, first_sz, nlen;
        u8 method, ftype;
        u32 comp_size;

        if (fread(rh, 1, 4, fp) != 4) {
            break;
        }
        if (rd16(rh) != 0xEA60U) {
            break;
        }
        bsize = rd16(rh + 2);
        if (bsize == 0U) {
            break;
        }

        take = bsize <= 512U ? bsize : 512U;
        if (fread(g_recbuf, 1, take, fp) != take) {
            break;
        }
        if (bsize > take && fseek(fp, (long)(bsize - take), SEEK_CUR) != 0) {
            break;
        }
        if (fseek(fp, 4L, SEEK_CUR) != 0 || !arj_skip_ext_headers(fp)) {
            break;
        }
        if (take < 20U) {
            break;
        }

        first_sz = g_recbuf[0];
        method = g_recbuf[5];
        ftype = g_recbuf[6];
        comp_size = rd32(g_recbuf + 12);

        nlen = 0U;
        if (first_sz < take) {
            while (nlen < 127U && (u16)(first_sz + nlen) < take &&
                   g_recbuf[first_sz + nlen] != 0U) {
                member[nlen] = (char)g_recbuf[first_sz + nlen];
                nlen++;
            }
        }
        if (nlen == 0U) {
            strcpy(member, "MEMBER");
        } else {
            member[nlen] = '\0';
        }

        if (method == 0U && ftype != 3U && comp_size > 0UL) {
            if (stream_stored_slice(fp, opts, re, path, member, comp_size)) {
                any_match = 1;
                if (opts->files_with_matches) {
                    return 1;
                }
            }
        } else if (comp_size > 0UL) {
            if (fseek(fp, (long)comp_size, SEEK_CUR) != 0) {
                break;
            }
        }
    }

    return any_match;
}

/* --- LZH / LHA adapter (-lh0- / -lz4-) --- */

static int is_lzh_sig(const u8 *m) {
    return m[0] == '-' && (m[1] == 'l') && (m[2] == 'h' || m[2] == 'z') && m[4] == '-';
}

int search_lzh(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[24];
    int first = 1;
    int any_match = 0;

    fseek(fp, 0L, SEEK_SET);
    for (;;) {
        long rec_start = ftell(fp);
        u8 level;
        u32 comp_size;
        u32 data_off = 0UL;
        int is_store;
        char member[128];

        if (fread(hdr, 1, 21U, fp) != 21U) {
            return first ? -2 : any_match;
        }
        if (!is_lzh_sig(hdr + 2)) {
            return first ? -2 : any_match;
        }
        first = 0;

        level = hdr[20];
        comp_size = rd32(hdr + 7);
        is_store = (memcmp(hdr + 2, "-lh0-", 5) == 0 || memcmp(hdr + 2, "-lz4-", 5) == 0);
        strcpy(member, "MEMBER");

        if (level == 0U) {
            u8 nlen = 0U;
            u16 take;
            data_off = (u32)rec_start + (u32)hdr[0] + 2UL;
            if (fread(&nlen, 1, 1, fp) == 1 && nlen > 0U) {
                take = nlen < 127U ? (u16)nlen : 127U;
                if (fread(member, 1, take, fp) == take) {
                    member[take] = '\0';
                }
            }
        } else if (level == 1U) {
            u8 nlen = 0U;
            u16 take;
            u32 base_end = (u32)rec_start + (u32)hdr[0] + 2UL;
            u32 ext_total = 0UL;
            if (fread(&nlen, 1, 1, fp) == 1 && nlen > 0U) {
                take = nlen < 127U ? (u16)nlen : 127U;
                if (fread(member, 1, take, fp) == take) {
                    member[take] = '\0';
                }
            }
            if (fseek(fp, (long)(base_end - 2UL), SEEK_SET) != 0) {
                break;
            }
            for (;;) {
                u8 eb[2];
                u16 esz;
                if (fread(eb, 1, 2, fp) != 2) {
                    break;
                }
                esz = rd16(eb);
                if (esz == 0U) {
                    break;
                }
                ext_total += (u32)esz;
                if (esz >= 3U && fseek(fp, (long)(esz - 2U), SEEK_CUR) != 0) {
                    break;
                }
            }
            data_off = (u32)ftell(fp);
            comp_size = (comp_size > ext_total) ? (comp_size - ext_total) : 0UL;
        } else if (level == 2U) {
            u16 tot = rd16(hdr);
            if (tot < 26U) {
                break;
            }
            data_off = (u32)rec_start + (u32)tot;
            if (fseek(fp, rec_start + 24L, SEEK_SET) == 0) {
                for (;;) {
                    u8 eb[2];
                    u16 esz;
                    if (fread(eb, 1, 2, fp) != 2) {
                        break;
                    }
                    esz = rd16(eb);
                    if (esz < 3U) {
                        break;
                    }
                    {
                        u8 tag = 0U;
                        u16 rem = (u16)(esz - 3U);
                        if (fread(&tag, 1, 1, fp) != 1) {
                            break;
                        }
                        if (tag == 0x01U && rem > 0U) {
                            u16 take = rem < 127U ? rem : 127U;
                            if (fread(member, 1, take, fp) == take) {
                                member[take] = '\0';
                            }
                            if (rem > take) {
                                fseek(fp, (long)(rem - take), SEEK_CUR);
                            }
                        } else if (rem > 0U) {
                            fseek(fp, (long)rem, SEEK_CUR);
                        }
                    }
                }
            }
        } else {
            break;
        }

        if (fseek(fp, (long)data_off, SEEK_SET) != 0) {
            break;
        }
        if (is_store && comp_size > 0UL) {
            if (stream_stored_slice(fp, opts, re, path, member, comp_size)) {
                any_match = 1;
                if (opts->files_with_matches) {
                    return 1;
                }
            }
        }
        if (fseek(fp, (long)(data_off + comp_size), SEEK_SET) != 0) {
            break;
        }
    }

    return any_match;
}

/* --- ARC adapter (Stored 1/2 + RLE90 3) --- */

static int stream_arc_rle90(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                            const char *arch_path, const char *member, u32 comp_size) {
    u32 rem = comp_size;
    u8 out[256];
    u16 out_len = 0U;
    u8 last_ch = 0U;
    int in_rle = 0;
    int first = 1;

    build_member_display(arch_path, member);
    stream_begin(&g_stream, opts, re, g_disp);

    while (rem > 0UL && !g_stream.stopped) {
        u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
        size_t got = fread(g_iobuf, 1, want, fp);
        u16 i;
        if (got == 0) {
            break;
        }
        rem -= (u32)got;

        for (i = 0U; i < (u16)got && !g_stream.stopped; i++) {
            u8 b = g_iobuf[i];
            if (in_rle) {
                in_rle = 0;
                if (b == 0x00U) {
                    last_ch = 0x90U;
                    out[out_len++] = 0x90U;
                } else {
                    u16 r;
                    for (r = 1U; r < (u16)b && !g_stream.stopped; r++) {
                        out[out_len++] = last_ch;
                        if (out_len == sizeof(out)) {
                            if (first) {
                                first = 0;
                                if (!opts->search_binary && has_nul(out, out_len)) {
                                    return 0;
                                }
                            }
                            stream_feed(&g_stream, out, out_len);
                            out_len = 0U;
                        }
                    }
                }
            } else if (b == 0x90U) {
                in_rle = 1;
            } else {
                last_ch = b;
                out[out_len++] = b;
            }

            if (out_len == sizeof(out)) {
                if (first) {
                    first = 0;
                    if (!opts->search_binary && has_nul(out, out_len)) {
                        return 0;
                    }
                }
                stream_feed(&g_stream, out, out_len);
                out_len = 0U;
            }
        }
    }

    if (out_len > 0U && !g_stream.stopped) {
        if (!first || opts->search_binary || !has_nul(out, out_len)) {
            stream_feed(&g_stream, out, out_len);
        }
    }
    return stream_finish(&g_stream);
}

int search_arc(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    int first = 1;
    int any_match = 0;

    fseek(fp, 0L, SEEK_SET);
    for (;;) {
        u8 hdr[29];
        u8 method;
        u32 comp_size;
        u16 tail_bytes;
        char member[16];
        u16 k;

        if (fread(hdr, 1, 2, fp) != 2) {
            return first ? -2 : any_match;
        }
        if (hdr[0] != 0x1AU) {
            return first ? -2 : any_match;
        }
        method = hdr[1];
        if (method == 0U) {
            break;
        }
        if (first && method > 9U) {
            return -2;
        }
        first = 0;

        tail_bytes = (method == 1U) ? 23U : 27U;
        if (fread(hdr + 2, 1, tail_bytes, fp) != tail_bytes) {
            break;
        }
        for (k = 0U; k < 12U && hdr[2U + k] != 0U; k++) {
            member[k] = (char)hdr[2U + k];
        }
        member[k] = '\0';
        comp_size = rd32(hdr + 15);

        if (method == 1U || method == 2U) {
            if (comp_size > 0UL && stream_stored_slice(fp, opts, re, path, member, comp_size)) {
                any_match = 1;
                if (opts->files_with_matches) {
                    return 1;
                }
            }
        } else if (method == 3U) {
            long end_pos = ftell(fp) + (long)comp_size;
            if (comp_size > 0UL && stream_arc_rle90(fp, opts, re, path, member, comp_size)) {
                any_match = 1;
                if (opts->files_with_matches) {
                    return 1;
                }
            }
            if (fseek(fp, end_pos, SEEK_SET) != 0) {
                break;
            }
        } else if (comp_size > 0UL) {
            if (fseek(fp, (long)comp_size, SEEK_CUR) != 0) {
                break;
            }
        }
    }

    return any_match;
}

/* --- ZOO adapter (Stored method 0) --- */

int search_zoo(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[42];
    u32 pos;
    u16 safety = 0U;
    int any_match = 0;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, 34U, fp) != 34U) {
        return -2;
    }
    if (rd32(hdr + 20) != 0xFDC4A7DCUL) {
        return -2;
    }
    pos = rd32(hdr + 24);

    while (pos != 0UL && safety < 4096U) {
        u8 ent[51];
        u32 next_off, data_off, comp_size;
        u8 method, deleted;
        char member[16];
        u16 k;

        safety++;
        if (fseek(fp, (long)pos, SEEK_SET) != 0) {
            break;
        }
        if (fread(ent, 1, 51U, fp) != 51U) {
            break;
        }
        if (rd32(ent) != 0xFDC4A7DCUL) {
            break;
        }
        method = ent[5];
        next_off = rd32(ent + 6);
        data_off = rd32(ent + 10);
        comp_size = rd32(ent + 24);
        deleted = ent[30];

        if (next_off == 0UL) {
            break;
        }
        for (k = 0U; k < 12U && ent[38U + k] != 0U; k++) {
            member[k] = (char)ent[38U + k];
        }
        member[k] = '\0';

        if (deleted == 0U && method == 0U && comp_size > 0UL) {
            if (fseek(fp, (long)data_off, SEEK_SET) == 0) {
                if (stream_stored_slice(fp, opts, re, path, member, comp_size)) {
                    any_match = 1;
                    if (opts->files_with_matches) {
                        return 1;
                    }
                }
            }
        }
        pos = next_off;
    }

    return any_match;
}

/* --- Microsoft Cabinet (.CAB, None + MSZIP) --- */

typedef struct {
    u32 folder_pos;
    u32 want_start;
    u32 want_end;
    int first_chunk;
    int binary_aborted;
    int search_binary;
} CabSliceCtx;

static void cab_feed_range(CabSliceCtx *sc, const u8 *buf, u16 len) {
    u32 blk_start = sc->folder_pos;
    u32 blk_end = blk_start + (u32)len;
    sc->folder_pos = blk_end;

    if (blk_end <= sc->want_start || blk_start >= sc->want_end) {
        return;
    }
    {
        u32 ov_start = blk_start > sc->want_start ? blk_start : sc->want_start;
        u32 ov_end = blk_end < sc->want_end ? blk_end : sc->want_end;
        u16 off = (u16)(ov_start - blk_start);
        u16 take = (u16)(ov_end - ov_start);

        if (sc->first_chunk) {
            sc->first_chunk = 0;
            if (!sc->search_binary && has_nul(buf + off, take)) {
                sc->binary_aborted = 1;
                return;
            }
        }
        stream_feed(&g_stream, buf + off, take);
    }
}

static int cab_mszip_emit(void *ud, const u8 *buf, u16 len) {
    CabSliceCtx *sc = (CabSliceCtx *)ud;
    cab_feed_range(sc, buf, len);
    if (sc->binary_aborted || g_stream.stopped || sc->folder_pos >= sc->want_end) {
        return 1;
    }
    return 0;
}

int search_cab(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[36];
    u32 coff_files;
    u16 cfolders, cfiles, flags;
    u16 cb_hdr = 0U;
    u8 cb_fld = 0U;
    u8 cb_dat = 0U;
    long folders_off;
    u16 fi;
    int any_match = 0;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, 36U, fp) != 36U) {
        return -2;
    }
    if (memcmp(hdr, "MSCF", 4) != 0) {
        return -2;
    }
    coff_files = rd32(hdr + 16);
    cfolders = rd16(hdr + 26);
    cfiles = rd16(hdr + 28);
    flags = rd16(hdr + 30);

    if (flags & 0x0004U) {
        u8 res[4];
        if (fread(res, 1, 4U, fp) != 4U) {
            return 0;
        }
        cb_hdr = rd16(res);
        cb_fld = res[2];
        cb_dat = res[3];
        if (cb_hdr > 0U && fseek(fp, (long)cb_hdr, SEEK_CUR) != 0) {
            return 0;
        }
    }
    folders_off = ftell(fp);

    if (fseek(fp, (long)coff_files, SEEK_SET) != 0) {
        return 0;
    }

    for (fi = 0U; fi < cfiles; fi++) {
        u8 cf[16];
        u32 cb_file, uoff;
        u16 ifold, nlen;
        char member[128];
        long next_cfile;

        if (fread(cf, 1, 16U, fp) != 16U) {
            break;
        }
        nlen = 0U;
        for (;;) {
            int ch = fgetc(fp);
            if (ch == EOF || ch == 0) {
                break;
            }
            if (nlen < 127U) {
                member[nlen++] = (char)ch;
            }
        }
        member[nlen] = '\0';
        next_cfile = ftell(fp);

        cb_file = rd32(cf);
        uoff = rd32(cf + 4);
        ifold = rd16(cf + 8);

        if (cb_file > 0UL && ifold < cfolders) {
            u8 fld[8];
            long fld_pos = folders_off + (long)ifold * (long)(8U + (u16)cb_fld);
            if (fseek(fp, fld_pos, SEEK_SET) == 0 && fread(fld, 1, 8U, fp) == 8U) {
                u32 data_off = rd32(fld);
                u16 cdata = rd16(fld + 4);
                u16 ctype = rd16(fld + 6) & 0x000FU;

                if ((ctype == 0U || ctype == 1U) && fseek(fp, (long)data_off, SEEK_SET) == 0) {
                    CabSliceCtx sc;
                    u16 di;

                    sc.folder_pos = 0UL;
                    sc.want_start = uoff;
                    sc.want_end = uoff + cb_file;
                    sc.first_chunk = 1;
                    sc.binary_aborted = 0;
                    sc.search_binary = opts->search_binary;

                    build_member_display(path, member);
                    stream_begin(&g_stream, opts, re, g_disp);

                    for (di = 0U; di < cdata && !sc.binary_aborted && !g_stream.stopped; di++) {
                        u8 cd[8];
                        u16 cb_data;
                        long after_blk;

                        if (fread(cd, 1, 8U, fp) != 8U) {
                            break;
                        }
                        if (cb_dat > 0U && fseek(fp, (long)cb_dat, SEEK_CUR) != 0) {
                            break;
                        }
                        cb_data = rd16(cd + 4);
                        after_blk = ftell(fp) + (long)cb_data;

                        if (ctype == 0U) {
                            u32 rem = (u32)cb_data;
                            while (rem > 0UL && !sc.binary_aborted && !g_stream.stopped) {
                                u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
                                size_t got = fread(g_iobuf, 1, want, fp);
                                if (got == 0) {
                                    break;
                                }
                                cab_feed_range(&sc, g_iobuf, (u16)got);
                                rem -= (u32)got;
                            }
                        } else if (cb_data >= 2U) {
                            u8 sig[2];
                            if (fread(sig, 1, 2U, fp) == 2U && sig[0] == 'C' && sig[1] == 'K') {
                                (void)tinf_inflate_stream(fp, (u32)(cb_data - 2U),
                                                          cab_mszip_emit, &sc);
                            }
                        }
                        if (sc.folder_pos >= sc.want_end) {
                            break;
                        }
                        if (fseek(fp, after_blk, SEEK_SET) != 0) {
                            break;
                        }
                    }

                    if (!sc.binary_aborted && stream_finish(&g_stream)) {
                        any_match = 1;
                        if (opts->files_with_matches) {
                            return 1;
                        }
                    }
                }
            }
        }

        if (fseek(fp, next_cfile, SEEK_SET) != 0) {
            break;
        }
    }

    return any_match;
}
