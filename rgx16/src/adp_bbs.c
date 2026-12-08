/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_bbs.h"
#include "adp_zip.h"
#include "tinf.h"
#include <string.h>

/* --- QWK MESSAGES.DAT stateful 128-byte block decoder --- */

typedef struct {
    u8 blk[128];
    u16 bpos;
    u32 blk_idx;
    u32 body_left;
} QwkDatCtx;

static u16 trim_ascii_end(const u8 *p, u16 maxlen, u8 *dst) {
    u16 n = maxlen;
    u16 i;
    while (n > 0U && (p[n - 1U] == ' ' || p[n - 1U] == '\0')) {
        n--;
    }
    for (i = 0U; i < n; i++) {
        dst[i] = (p[i] >= 0x20U && p[i] <= 0x7EU) ? p[i] : (u8)' ';
    }
    return n;
}

static u32 parse_ascii_u32(const u8 *p, u16 n) {
    u32 v = 0UL;
    u16 i;
    for (i = 0U; i < n; i++) {
        if (p[i] >= '0' && p[i] <= '9') {
            v = v * 10UL + (u32)(p[i] - '0');
        }
    }
    return v;
}

static void qwk_process_block(QwkDatCtx *qc) {
    if (qc->blk_idx == 0UL) {
        qc->blk_idx++;
        return;
    }
    qc->blk_idx++;

    if (qc->body_left == 0UL) {
        u8 to[26], from[26], subj[26];
        u16 lt, lf, ls;
        u32 total_blks = parse_ascii_u32(qc->blk + 116, 6U);

        lt = trim_ascii_end(qc->blk + 21, 25U, to);
        lf = trim_ascii_end(qc->blk + 46, 25U, from);
        ls = trim_ascii_end(qc->blk + 71, 25U, subj);

        stream_feed(&g_stream, (const u8 *)"From: ", 6U);
        stream_feed(&g_stream, from, lf);
        stream_feed(&g_stream, (const u8 *)" | To: ", 7U);
        stream_feed(&g_stream, to, lt);
        stream_feed(&g_stream, (const u8 *)" | Subject: ", 12U);
        stream_feed(&g_stream, subj, ls);
        stream_feed(&g_stream, (const u8 *)"\n", 1U);

        qc->body_left = (total_blks > 1UL) ? (total_blks - 1UL) : 0UL;
    } else {
        u16 end = 128U;
        u16 i;
        u8 out[128];

        if (qc->body_left == 1UL) {
            while (end > 0U && (qc->blk[end - 1U] == ' ' || qc->blk[end - 1U] == 0x00U)) {
                end--;
            }
        }
        for (i = 0U; i < end; i++) {
            u8 b = qc->blk[i];
            if (b == 0xE3U || b == '\r') {
                out[i] = '\n';
            } else if (b == '\n' || b == '\t' || (b >= 0x20U && b <= 0x7EU)) {
                out[i] = b;
            } else {
                out[i] = ' ';
            }
        }
        if (end > 0U) {
            stream_feed(&g_stream, out, end);
        }
        if (qc->body_left == 1UL && (end == 0U || out[end - 1U] != '\n')) {
            stream_feed(&g_stream, (const u8 *)"\n", 1U);
        }
        qc->body_left--;
    }
}

static void qwk_feed_chunk(QwkDatCtx *qc, const u8 *buf, u16 len) {
    u16 i = 0U;
    while (i < len && !g_stream.stopped) {
        u16 need = (u16)(128U - qc->bpos);
        u16 avail = (u16)(len - i);
        u16 take = avail < need ? avail : need;
        memcpy(qc->blk + qc->bpos, buf + i, take);
        qc->bpos = (u16)(qc->bpos + take);
        i = (u16)(i + take);
        if (qc->bpos == 128U) {
            qwk_process_block(qc);
            qc->bpos = 0U;
        }
    }
}

static int qwk_tinf_cb(void *ud, const u8 *buf, u16 len) {
    QwkDatCtx *qc = (QwkDatCtx *)ud;
    qwk_feed_chunk(qc, buf, len);
    return g_stream.stopped ? 1 : 0;
}

int search_qwk_dat(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    QwkDatCtx qc;
    size_t got;

    fseek(fp, 0L, SEEK_SET);
    if (!has_basename(path, "MESSAGES.DAT")) {
        u8 head[12];
        if (fread(head, 1, 12U, fp) != 12U || memcmp(head, "Produced by ", 12) != 0) {
            return -2;
        }
        fseek(fp, 0L, SEEK_SET);
    }

    memset(&qc, 0, sizeof(qc));
    stream_begin(&g_stream, opts, re, path);
    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0 && !g_stream.stopped) {
        qwk_feed_chunk(&qc, g_iobuf, (u16)got);
    }
    return stream_finish(&g_stream);
}

static int qwk_zip_member_cb(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                             const char *arch_path, const char *member,
                             u16 method, u32 comp_size, void *ud) {
    (void)ud;
    if (has_basename(member, "MESSAGES.DAT")) {
        QwkDatCtx qc;
        memset(&qc, 0, sizeof(qc));
        build_member_display(arch_path, member);
        stream_begin(&g_stream, opts, re, g_disp);

        if (method == 0U) {
            u32 rem = comp_size;
            while (rem > 0UL && !g_stream.stopped) {
                u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
                size_t got = fread(g_iobuf, 1, want, fp);
                if (got == 0) {
                    break;
                }
                qwk_feed_chunk(&qc, g_iobuf, (u16)got);
                rem -= (u32)got;
            }
            return stream_finish(&g_stream);
        } else if (method == 8U) {
            if (tinf_inflate_stream(fp, comp_size, qwk_tinf_cb, &qc) != 0) {
                return 0;
            }
            return stream_finish(&g_stream);
        }
        return 0;
    }
    return stream_zip_member_default(fp, opts, re, arch_path, member, method, comp_size, NULL);
}

int search_qwk_zip(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    return zip_walk_members(fp, opts, re, path, qwk_zip_member_cb, NULL);
}

/* --- FidoNet Type-2 Packet (.PKT) & Stored Message (.MSG) --- */

static u16 br_read_cstr_cap(BufReader *br, u8 *dst, u16 max_keep) {
    u16 len = 0U;
    int ch;
    while ((ch = br_getc(br)) >= 0) {
        if (ch == 0) {
            break;
        }
        if (len < max_keep) {
            dst[len++] = (u8)ch;
        }
    }
    return len;
}

int search_fidonet_pkt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[58];
    BufReader br;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        return -2;
    }
    if (rd16(hdr + 18) != 2U) {
        return -2;
    }

    br_init(&br, fp);
    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped) {
        u8 mh[14];
        u8 date[24], to[40], from[40], subj[80];
        u16 mtype, lt, lf, ls;
        u8 out[256];
        u16 out_len = 0U;
        int last_cr = 0;
        int ch;

        if (br_read(&br, mh, 2U) != 2U) {
            break;
        }
        mtype = rd16(mh);
        if (mtype == 0U) {
            break;
        }
        if (mtype != 2U || br_read(&br, mh + 2, 12U) != 12U) {
            break;
        }

        (void)br_read_cstr_cap(&br, date, 24U);
        lt = br_read_cstr_cap(&br, to, 40U);
        lf = br_read_cstr_cap(&br, from, 40U);
        ls = br_read_cstr_cap(&br, subj, 80U);

        stream_feed(&g_stream, (const u8 *)"From: ", 6U);
        stream_feed(&g_stream, from, lf);
        stream_feed(&g_stream, (const u8 *)" | To: ", 7U);
        stream_feed(&g_stream, to, lt);
        stream_feed(&g_stream, (const u8 *)" | Subject: ", 12U);
        stream_feed(&g_stream, subj, ls);
        stream_feed(&g_stream, (const u8 *)"\n", 1U);

        while (!g_stream.stopped && (ch = br_getc(&br)) >= 0) {
            u8 b = (u8)ch;
            if (b == 0x00U) {
                break;
            }
            if (b == 0x8DU) {
                continue;
            }
            if (b == '\n' && last_cr) {
                last_cr = 0;
                continue;
            }
            last_cr = (b == '\r');
            out[out_len++] = (b == '\r') ? (u8)'\n' : b;
            if (out_len == sizeof(out)) {
                stream_feed(&g_stream, out, out_len);
                out_len = 0U;
            }
        }
        if (out_len > 0U && !g_stream.stopped) {
            stream_feed(&g_stream, out, out_len);
        }
        if (!g_stream.stopped) {
            stream_feed(&g_stream, (const u8 *)"\n", 1U);
        }
    }

    return stream_finish(&g_stream);
}

int search_fidonet_msg(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[190];
    u8 from[36], to[36], subj[72];
    u16 lf, lt, ls;
    BufReader br;
    u8 out[256];
    u16 out_len = 0U;
    int last_cr = 0;
    int ch;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        return -2;
    }

    lf = trim_ascii_end(hdr, 36U, from);
    lt = trim_ascii_end(hdr + 36, 36U, to);
    ls = trim_ascii_end(hdr + 72, 72U, subj);

    stream_begin(&g_stream, opts, re, path);
    stream_feed(&g_stream, (const u8 *)"From: ", 6U);
    stream_feed(&g_stream, from, lf);
    stream_feed(&g_stream, (const u8 *)" | To: ", 7U);
    stream_feed(&g_stream, to, lt);
    stream_feed(&g_stream, (const u8 *)" | Subject: ", 12U);
    stream_feed(&g_stream, subj, ls);
    stream_feed(&g_stream, (const u8 *)"\n", 1U);

    br_init(&br, fp);
    while (!g_stream.stopped && (ch = br_getc(&br)) >= 0) {
        u8 b = (u8)ch;
        if (b == 0x00U) {
            break;
        }
        if (b == 0x8DU) {
            continue;
        }
        if (b == '\n' && last_cr) {
            last_cr = 0;
            continue;
        }
        last_cr = (b == '\r');
        out[out_len++] = (b == '\r') ? (u8)'\n' : b;
        if (out_len == sizeof(out)) {
            stream_feed(&g_stream, out, out_len);
            out_len = 0U;
        }
    }
    if (out_len > 0U && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

/* --- DOS Mailbox (.MBX) --- */

int search_mbx(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 out[256];
    u16 out_len = 0U;
    int last_cr = 0;
    size_t got;

    fseek(fp, 0L, SEEK_SET);
    stream_begin(&g_stream, opts, re, path);

    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0 && !g_stream.stopped) {
        u16 i;
        for (i = 0U; i < (u16)got && !g_stream.stopped; i++) {
            u8 b = g_iobuf[i];
            if (b == '\n' && last_cr) {
                last_cr = 0;
                continue;
            }
            last_cr = (b == '\r');
            if (b == '\r' || b == '\n' || b == 0x1AU || b == 0x00U) {
                out[out_len++] = '\n';
            } else if (b == '\t' || (b >= 0x20U && b <= 0x7EU)) {
                out[out_len++] = b;
            }
            if (out_len == sizeof(out)) {
                stream_feed(&g_stream, out, out_len);
                out_len = 0U;
            }
        }
    }
    if (out_len > 0U && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}
