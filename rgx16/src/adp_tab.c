/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_tab.h"
#include <string.h>

/* --- dBase DBF streaming adapter --- */

typedef struct {
    u8 len;
} DbfField;

int is_dbf_version(u8 v) {
    return v == 0x03U || v == 0x83U || v == 0x04U ||
           v == 0x8BU || v == 0x8EU || v == 0xF5U;
}

int search_dbf(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[32];
    DbfField fields[64];
    u16 nfields = 0;
    u32 num_records;
    u16 header_len, record_len;
    u32 rec_idx;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, 32, fp) != 32) {
        return -2;
    }
    if (!is_dbf_version(hdr[0])) {
        return -2;
    }

    num_records = rd32(hdr + 4);
    header_len = rd16(hdr + 8);
    record_len = rd16(hdr + 10);

    if (header_len < 33U || header_len > 4096U ||
        record_len < 2U || record_len > DBF_REC_MAX) {
        return -2;
    }

    while (nfields < 64U) {
        u8 fd[32];
        int ch = fgetc(fp);
        if (ch == EOF || ch == 0x0D) {
            break;
        }
        fd[0] = (u8)ch;
        if (fread(fd + 1, 1, 31, fp) != 31) {
            break;
        }
        fields[nfields++].len = fd[16];
    }

    if (nfields == 0 || fseek(fp, (long)header_len, SEEK_SET) != 0) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);

    for (rec_idx = 0; rec_idx < num_records && !g_stream.stopped; rec_idx++) {
        u16 off = 1;
        u16 f;
        int first_field = 1;

        if (fread(g_recbuf, 1, record_len, fp) != record_len) {
            break;
        }
        if (g_recbuf[0] == '*') {
            continue;
        }

        for (f = 0; f < nfields; f++) {
            u16 flen = fields[f].len;
            u16 end;
            if ((u32)off + (u32)flen > (u32)record_len) {
                break;
            }
            end = (u16)(off + flen);
            while (end > off && (g_recbuf[end - 1U] == ' ' || g_recbuf[end - 1U] == '\0')) {
                end--;
            }
            if (!first_field) {
                stream_feed(&g_stream, (const u8 *)" | ", 3U);
            }
            first_field = 0;
            if (end > off) {
                stream_feed(&g_stream, g_recbuf + off, (u16)(end - off));
            }
            off = (u16)(off + flen);
        }
        stream_feed(&g_stream, (const u8 *)"\n", 1U);
    }

    return stream_finish(&g_stream);
}

/* --- Lotus 1-2-3 (.WK1/.WKS/.WK3) & Quattro Pro (.WQ1/.WB1) --- */

static int is_lotus_align_prefix(u8 ch) {
    return ch == '\'' || ch == '"' || ch == '^' || ch == '\\' || ch == '|';
}

static int is_lotus_or_qpro_version(u16 ver) {
    return ver == 0x0404U || ver == 0x0405U || ver == 0x0406U || ver == 0x1000U ||
           ver == 0x5120U || ver == 0x5121U || ver == 0x0001U ||
           ver == 0x0002U || ver == 0x1002U;
}

static void emit_cell_bytes(u16 col, u16 row, const u8 *txt, u16 tlen) {
    char hdr_buf[24];
    u16 hdr_len = format_cell_ref(col, row, hdr_buf);
    hdr_buf[hdr_len++] = ':';
    hdr_buf[hdr_len++] = ' ';
    stream_feed(&g_stream, (const u8 *)hdr_buf, hdr_len);
    stream_feed(&g_stream, txt, tlen);
    stream_feed(&g_stream, (const u8 *)"\n", 1U);
}

int search_lotus(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 rhdr[4];
    u16 opcode;
    u16 rec_len;
    u16 ver;
    BufReader br;

    fseek(fp, 0L, SEEK_SET);
    br_init(&br, fp);

    if (br_read(&br, rhdr, 4U) != 4U) {
        return -2;
    }
    opcode = rd16(rhdr);
    rec_len = rd16(rhdr + 2);
    if (opcode != 0x0000U || rec_len < 2U || rec_len > 64U) {
        return -2;
    }
    if (br_read(&br, g_recbuf, rec_len) != rec_len) {
        return -2;
    }
    ver = rd16(g_recbuf);
    if (!is_lotus_or_qpro_version(ver)) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped && br_read(&br, rhdr, 4U) == 4U) {
        u16 to_read;
        opcode = rd16(rhdr);
        rec_len = rd16(rhdr + 2);
        if (opcode == 0x0001U) {
            break;
        }
        to_read = (rec_len <= (u16)sizeof(g_recbuf)) ? rec_len : (u16)sizeof(g_recbuf);
        if (to_read > 0U && br_read(&br, g_recbuf, to_read) != to_read) {
            break;
        }
        if (rec_len > to_read) {
            br_skip(&br, (u32)(rec_len - to_read));
        }

        if ((opcode == 0x000FU || opcode == 0x0033U) && to_read > 5U) {
            u16 col = rd16(g_recbuf + 1);
            u16 row = rd16(g_recbuf + 3);
            u16 p = 5U;
            u16 end;

            if (opcode == 0x000FU && p < to_read && is_lotus_align_prefix(g_recbuf[p])) {
                p++;
            }
            end = p;
            while (end < to_read && g_recbuf[end] != 0U) {
                end++;
            }
            if (end > p) {
                emit_cell_bytes(col, row, g_recbuf + p, (u16)(end - p));
            }
        } else if (opcode == 0x000DU && rec_len == 7U && to_read == 7U) {
            u16 col = rd16(g_recbuf + 1);
            u16 row = rd16(g_recbuf + 3);
            s16 val = (s16)rd16(g_recbuf + 5);
            char line[40];
            u16 pos = format_cell_ref(col, row, line);
            pos = (u16)(pos + (u16)sprintf(line + pos, ": %d\n", (int)val));
            stream_feed(&g_stream, (const u8 *)line, pos);
        } else if (opcode == 0x0016U && to_read > 4U) {
            u16 col = (u16)g_recbuf[0];
            u16 row = rd16(g_recbuf + 2);
            u16 p = 4U;
            u16 end;

            if (p < to_read && is_lotus_align_prefix(g_recbuf[p])) {
                p++;
            }
            end = p;
            while (end < to_read && g_recbuf[end] != 0U) {
                end++;
            }
            if (end > p) {
                emit_cell_bytes(col, row, g_recbuf + p, (u16)(end - p));
            }
        } else if (opcode == 0x00C9U && to_read > 6U) {
            u16 col = (u16)g_recbuf[0];
            u16 row = rd16(g_recbuf + 2);
            u16 p = 6U;
            u16 end;

            if (p < to_read && is_lotus_align_prefix(g_recbuf[p])) {
                p++;
            }
            end = p;
            while (end < to_read && g_recbuf[end] != 0U) {
                end++;
            }
            if (end > p) {
                emit_cell_bytes(col, row, g_recbuf + p, (u16)(end - p));
            }
        }
    }

    return stream_finish(&g_stream);
}

#ifndef RGX_CLASSIC_SUBSET

/* --- SYLK (.SLK) & DIF (.DIF) line helper --- */

static int br_readline(BufReader *br, char *buf, u16 cap) {
    u16 len = 0;
    int ch;

    while ((ch = br_getc(br)) >= 0) {
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            buf[len] = '\0';
            return (int)len;
        }
        if (len + 1U < cap) {
            buf[len++] = (char)ch;
        }
    }
    buf[len] = '\0';
    return (len > 0U) ? (int)len : -1;
}

static u16 parse_u16_str(const char *s, u16 n) {
    u32 v = 0;
    u16 i;
    for (i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            break;
        }
        v = v * 10UL + (u32)(s[i] - '0');
    }
    return (u16)v;
}

int search_sylk(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    BufReader br;
    char *line = (char *)g_recbuf;
    int llen;
    u16 cur_row = 1U;
    u16 cur_col = 1U;

    fseek(fp, 0L, SEEK_SET);
    br_init(&br, fp);
    llen = br_readline(&br, line, 1024U);
    if (llen < 3 || memcmp(line, "ID;", 3) != 0) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped && (llen = br_readline(&br, line, 1024U)) >= 0) {
        if (line[0] == 'E' && (line[1] == '\0' || line[1] == ';')) {
            break;
        }
        if (line[0] == 'C' && line[1] == ';') {
            u16 p = 2U;
            int has_k = 0;
            u8 valbuf[512];
            u16 vlen = 0;

            while (p < (u16)llen) {
                u16 start = p;
                int in_q = 0;
                u16 flen;

                while (p < (u16)llen) {
                    char ch = line[p];
                    if (ch == '"') {
                        in_q = !in_q;
                        p++;
                    } else if (ch == ';' && !in_q) {
                        if (p + 1U < (u16)llen && line[p + 1U] == ';') {
                            p += 2U;
                        } else {
                            break;
                        }
                    } else {
                        p++;
                    }
                }
                flen = (u16)(p - start);
                if (flen > 1U) {
                    char tag = line[start];
                    if (tag == 'Y') {
                        u16 y = parse_u16_str(line + start + 1U, (u16)(flen - 1U));
                        if (y > 0U) {
                            cur_row = y;
                        }
                    } else if (tag == 'X') {
                        u16 x = parse_u16_str(line + start + 1U, (u16)(flen - 1U));
                        if (x > 0U) {
                            cur_col = x;
                        }
                    } else if (tag == 'K') {
                        u16 ks = (u16)(start + 1U);
                        u16 ke = (u16)(start + flen);
                        u16 j;
                        has_k = 1;
                        vlen = 0;
                        if (ke - ks >= 2U && line[ks] == '"' && line[ke - 1U] == '"') {
                            ks++;
                            ke--;
                        }
                        for (j = ks; j < ke && vlen < sizeof(valbuf); j++) {
                            if (line[j] == ';' && j + 1U < ke && line[j + 1U] == ';') {
                                j++;
                            }
                            valbuf[vlen++] = (u8)line[j];
                        }
                    }
                }
                if (p < (u16)llen && line[p] == ';') {
                    p++;
                }
            }

            if (has_k && vlen > 0U) {
                emit_cell_bytes((u16)(cur_col - 1U), (u16)(cur_row - 1U), valbuf, vlen);
            }
        }
    }

    return stream_finish(&g_stream);
}

int search_dif(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    BufReader br;
    char *l1 = (char *)g_recbuf;
    char *l2 = (char *)(g_recbuf + 1024U);
    int n1, n2;
    u16 row = 0U, col = 0U;
    int first_bot = 1;
    int in_data = 0;

    fseek(fp, 0L, SEEK_SET);
    br_init(&br, fp);
    n1 = br_readline(&br, l1, 1024U);
    if (n1 < 0 || strcmp(l1, "TABLE") != 0) {
        return -2;
    }
    if (br_readline(&br, l2, 1024U) < 0 || br_readline(&br, l2, 1024U) < 0) {
        return -2;
    }

    /* Skip header tuples until DATA + vec + str */
    while ((n1 = br_readline(&br, l1, 1024U)) >= 0) {
        if (strcmp(l1, "DATA") == 0) {
            if (br_readline(&br, l2, 1024U) < 0 || br_readline(&br, l2, 1024U) < 0) {
                return -2;
            }
            in_data = 1;
            break;
        }
        if (br_readline(&br, l2, 1024U) < 0 || br_readline(&br, l2, 1024U) < 0) {
            break;
        }
    }
    if (!in_data) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped && (n1 = br_readline(&br, l1, 1024U)) >= 0) {
        const char *comma;
        int t = 0;
        const char *num_s;

        n2 = br_readline(&br, l2, 1024U);
        if (n2 < 0) {
            break;
        }
        comma = strchr(l1, ',');
        if (!comma) {
            break;
        }
        if (l1[0] == '-' && l1[1] == '1') {
            t = -1;
        } else if (l1[0] == '0') {
            t = 0;
        } else if (l1[0] == '1') {
            t = 1;
        } else {
            continue;
        }
        num_s = comma + 1;

        if (t == -1) {
            if (strcmp(l2, "BOT") == 0) {
                if (!first_bot) {
                    row++;
                }
                first_bot = 0;
                col = 0U;
            } else if (strcmp(l2, "EOD") == 0) {
                break;
            }
        } else if (t == 0) {
            u16 nlen = (u16)strlen(num_s);
            if (nlen > 0U) {
                emit_cell_bytes(col, row, (const u8 *)num_s, nlen);
            }
            col++;
        } else if (t == 1) {
            u16 s = 0U;
            u16 e = (u16)n2;
            u8 sbuf[512];
            u16 slen = 0U;
            u16 j;

            if (e >= 2U && l2[0] == '"' && l2[e - 1U] == '"') {
                s = 1U;
                e--;
            }
            for (j = s; j < e && slen < sizeof(sbuf); j++) {
                if (l2[j] == '"' && j + 1U < e && l2[j + 1U] == '"') {
                    j++;
                }
                sbuf[slen++] = (u8)l2[j];
            }
            if (slen > 0U) {
                emit_cell_bytes(col, row, sbuf, slen);
            }
            col++;
        }
    }

    return stream_finish(&g_stream);
}

/* --- dBase Memo (.DBT) --- */

static void emit_memo_bytes(u32 blk_idx, const u8 *data, u16 len) {
    char prefix[24];
    u16 plen;
    u16 i;
    int last_cr = 0;
    u8 norm[256];
    u16 nlen = 0U;
    int has_content = 0;

    for (i = 0U; i < len; i++) {
        if (data[i] != 0x00U && data[i] != 0x1AU) {
            has_content = 1;
            break;
        }
    }
    if (!has_content) {
        return;
    }

    plen = (u16)sprintf(prefix, "MEMO#%lu: ", (unsigned long)blk_idx);
    stream_feed(&g_stream, (const u8 *)prefix, plen);

    for (i = 0U; i < len && !g_stream.stopped; i++) {
        u8 b = data[i];
        if (b == 0x1AU || b == 0x00U) {
            break;
        }
        if (b == '\n' && last_cr) {
            last_cr = 0;
            continue;
        }
        last_cr = (b == '\r');

        if (b == '\r' || b == '\n') {
            norm[nlen++] = '\n';
        } else if (b == 0x8DU) {
            norm[nlen++] = ' ';
        } else {
            norm[nlen++] = b;
        }
        if (nlen == sizeof(norm)) {
            stream_feed(&g_stream, norm, nlen);
            nlen = 0U;
        }
    }
    if (nlen > 0U && !g_stream.stopped) {
        stream_feed(&g_stream, norm, nlen);
    }
    if (!g_stream.stopped) {
        stream_feed(&g_stream, (const u8 *)"\n", 1U);
    }
}

int search_dbt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u32 next_free;
    u32 blk;

    fseek(fp, 0L, SEEK_SET);
    if (fread(g_recbuf, 1, 512U, fp) != 512U) {
        return -2;
    }
    next_free = rd32(g_recbuf);
    if (next_free < 1UL) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);

    for (blk = 1UL; blk < next_free && !g_stream.stopped; blk++) {
        size_t got = fread(g_recbuf, 1, 512U, fp);
        u16 start = 0U;
        u16 end;

        if (got == 0) {
            break;
        }
        end = (u16)got;
        if (got >= 8 && g_recbuf[0] == 0xFFU && g_recbuf[1] == 0xFFU &&
            g_recbuf[2] == 0x08U && g_recbuf[3] == 0x00U) {
            u32 mlen = rd32(g_recbuf + 4);
            start = 8U;
            if ((u32)start + mlen < (u32)end) {
                end = (u16)(start + (u16)mlen);
            }
        } else {
            u16 j;
            for (j = 0U; j < (u16)got; j++) {
                if (g_recbuf[j] == 0x1AU || g_recbuf[j] == 0x00U) {
                    end = j;
                    break;
                }
            }
        }
        if (end > start) {
            emit_memo_bytes(blk, g_recbuf + start, (u16)(end - start));
        }
    }

    return stream_finish(&g_stream);
}

/* --- FoxPro Memo (.FPT, big-endian) --- */

int search_fpt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u32 next_free;
    u16 blk_size;
    u32 off;

    fseek(fp, 0L, SEEK_SET);
    if (fread(g_recbuf, 1, 512U, fp) != 512U) {
        return -2;
    }
    next_free = be32(g_recbuf);
    blk_size = be16(g_recbuf + 6);
    if (blk_size == 0U) {
        blk_size = 512U;
    }
    if (next_free == 0UL || blk_size < 32U || blk_size > 4096U) {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);
    off = (blk_size > 512U) ? (u32)blk_size : 512UL;

    while (!g_stream.stopped) {
        u8 mh[8];
        u32 memo_type, memo_len, blk_idx, step;

        if (fseek(fp, (long)off, SEEK_SET) != 0) {
            break;
        }
        if (fread(mh, 1, 8U, fp) != 8U) {
            break;
        }
        memo_type = be32(mh);
        memo_len = be32(mh + 4);
        blk_idx = off / (u32)blk_size;

        if (memo_type == 1UL && memo_len > 0UL && memo_len <= 65535UL) {
            char prefix[24];
            u16 plen = (u16)sprintf(prefix, "MEMO#%lu: ", (unsigned long)blk_idx);
            u32 rem = memo_len;
            int last_cr = 0;

            stream_feed(&g_stream, (const u8 *)prefix, plen);
            while (rem > 0UL && !g_stream.stopped) {
                u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
                size_t got = fread(g_iobuf, 1, want, fp);
                u16 i;
                if (got == 0) {
                    break;
                }
                rem -= (u32)got;
                for (i = 0U; i < (u16)got; i++) {
                    if (g_iobuf[i] == '\n' && last_cr) {
                        last_cr = 0;
                        continue;
                    }
                    last_cr = (g_iobuf[i] == '\r');
                    stream_feed(&g_stream,
                                (g_iobuf[i] == '\r') ? (const u8 *)"\n" : (g_iobuf + i), 1U);
                }
            }
            if (!g_stream.stopped) {
                stream_feed(&g_stream, (const u8 *)"\n", 1U);
            }
        }

        step = ((8UL + memo_len + (u32)blk_size - 1UL) / (u32)blk_size) * (u32)blk_size;
        if (step == 0UL || off + step <= off) {
            break;
        }
        off += step;
    }

    return stream_finish(&g_stream);
}

#endif /* !RGX_CLASSIC_SUBSET */
