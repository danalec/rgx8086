/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_zip.h"
#include "tinf.h"
#include <string.h>

typedef struct {
    StreamCtx *stream;
    int search_binary;
    int first_chunk;
    int binary_aborted;
} ZipEmitCtx;

static int zip_emit_cb(void *ud, const u8 *buf, u16 len) {
    ZipEmitCtx *zc = (ZipEmitCtx *)ud;
    if (zc->first_chunk) {
        zc->first_chunk = 0;
        if (!zc->search_binary && has_nul(buf, len)) {
            zc->binary_aborted = 1;
            return 1;
        }
    }
    stream_feed(zc->stream, buf, len);
    return zc->stream->stopped ? 1 : 0;
}

int stream_zip_member_default(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                              const char *zip_path, const char *member,
                              u16 method, u32 comp_size, void *ud) {
    (void)ud;
    build_member_display(zip_path, member);
    stream_begin(&g_stream, opts, re, g_disp);

    if (method == 0U) {
        u32 rem = comp_size;
        int first = 1;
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
        return stream_finish(&g_stream);
    } else if (method == 8U) {
        ZipEmitCtx zc;
        zc.stream = &g_stream;
        zc.search_binary = opts->search_binary;
        zc.first_chunk = 1;
        zc.binary_aborted = 0;
        if (tinf_inflate_stream(fp, comp_size, zip_emit_cb, &zc) != 0) {
            return 0;
        }
        if (zc.binary_aborted) {
            return 0;
        }
        return stream_finish(&g_stream);
    }
    return 0;
}

static int find_eocd(FILE *fp, u16 *out_entries, u32 *out_cd_off) {
    long fsize;
    u16 scan_len;
    long start;
    s16 i;

    if (fseek(fp, 0L, SEEK_END) != 0) {
        return 0;
    }
    fsize = ftell(fp);
    if (fsize < 22L) {
        return 0;
    }

    scan_len = fsize > 1024L ? 1024U : (u16)fsize;
    start = fsize - (long)scan_len;
    if (fseek(fp, start, SEEK_SET) != 0) {
        return 0;
    }
    if (fread(g_iobuf, 1, scan_len, fp) != scan_len) {
        return 0;
    }

    for (i = (s16)(scan_len - 22U); i >= 0; i--) {
        if (g_iobuf[i] == 0x50U && g_iobuf[i + 1] == 0x4BU &&
            g_iobuf[i + 2] == 0x05U && g_iobuf[i + 3] == 0x06U) {
            *out_entries = rd16(g_iobuf + i + 10);
            *out_cd_off = rd32(g_iobuf + i + 16);
            return 1;
        }
    }
    return 0;
}

int zip_walk_members(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                     const char *path, ZipMemberFn cb, void *ud) {
    u16 entries = 0;
    u32 cd_off = 0;
    int any_match = 0;
    char member[128];

    if (find_eocd(fp, &entries, &cd_off)) {
        u16 idx;
        if (fseek(fp, (long)cd_off, SEEK_SET) != 0) {
            return 0;
        }
        for (idx = 0; idx < entries; idx++) {
            u8 cd[46];
            u16 method, fn_len, ex_len, cm_len, take;
            u32 comp_size, loc_off;
            long next_cd;
            u8 lhdr[30];
            u16 l_fn, l_ex;

            if (fread(cd, 1, 46, fp) != 46) {
                break;
            }
            if (rd32(cd) != 0x02014B50UL) {
                break;
            }

            method = rd16(cd + 10);
            comp_size = rd32(cd + 20);
            fn_len = rd16(cd + 28);
            ex_len = rd16(cd + 30);
            cm_len = rd16(cd + 32);
            loc_off = rd32(cd + 42);

            take = fn_len < 127U ? fn_len : 127U;
            if (take > 0 && fread(member, 1, take, fp) != take) {
                break;
            }
            member[take] = '\0';

            next_cd = ftell(fp) + (long)(fn_len - take) + (long)ex_len + (long)cm_len;

            if (take > 0 && member[take - 1] != '/' && member[take - 1] != '\\') {
                if (fseek(fp, (long)loc_off, SEEK_SET) == 0 &&
                    fread(lhdr, 1, 30, fp) == 30 &&
                    rd32(lhdr) == 0x04034B50UL) {
                    l_fn = rd16(lhdr + 26);
                    l_ex = rd16(lhdr + 28);
                    if (fseek(fp, (long)l_fn + (long)l_ex, SEEK_CUR) == 0) {
                        if (cb(fp, opts, re, path, member, method, comp_size, ud) > 0) {
                            any_match = 1;
                            if (opts->files_with_matches) {
                                return 1;
                            }
                        }
                    }
                }
            }
            if (fseek(fp, next_cd, SEEK_SET) != 0) {
                break;
            }
        }
        return any_match;
    }

    /* Fallback: walk local file headers sequentially */
    fseek(fp, 0L, SEEK_SET);
    for (;;) {
        u8 lhdr[30];
        u16 flags, method, fn_len, ex_len, take;
        u32 comp_size;
        long data_pos;

        if (fread(lhdr, 1, 30, fp) != 30) {
            break;
        }
        if (rd32(lhdr) != 0x04034B50UL) {
            break;
        }

        flags = rd16(lhdr + 6);
        method = rd16(lhdr + 8);
        comp_size = rd32(lhdr + 18);
        fn_len = rd16(lhdr + 26);
        ex_len = rd16(lhdr + 28);

        if ((flags & 0x0008U) != 0 && comp_size == 0UL) {
            break;
        }

        take = fn_len < 127U ? fn_len : 127U;
        if (take > 0 && fread(member, 1, take, fp) != take) {
            break;
        }
        member[take] = '\0';
        if (fseek(fp, (long)(fn_len - take) + (long)ex_len, SEEK_CUR) != 0) {
            break;
        }

        data_pos = ftell(fp);
        if (take > 0 && member[take - 1] != '/' && member[take - 1] != '\\') {
            if (cb(fp, opts, re, path, member, method, comp_size, ud) > 0) {
                any_match = 1;
                if (opts->files_with_matches) {
                    return 1;
                }
            }
        }
        if (fseek(fp, data_pos + (long)comp_size, SEEK_SET) != 0) {
            break;
        }
    }
    return any_match;
}

int search_zip(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    return zip_walk_members(fp, opts, re, path, stream_zip_member_default, NULL);
}
