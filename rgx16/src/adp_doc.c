/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_doc.h"
#include <string.h>

#ifndef RGX_ANSI_ONLY

/* --- RTF streaming adapter --- */

enum {
    RTF_TEXT = 0,
    RTF_ESC,
    RTF_WORD,
    RTF_PARAM,
    RTF_HEX1,
    RTF_HEX2
};

static int is_rtf_skip_dest(const char *w) {
    static const char *const skips[] = {
        "fonttbl", "colortbl", "stylesheet", "info", "pict", "object",
        "fldinst", "header", "footer", "headerl", "headerr", "headerf",
        "footerl", "footerr", "footerf", "footnote", "themedata",
        "colorschememapping", "datastore", "latentstyles", "xmlopen", NULL
    };
    u16 i;
    for (i = 0; skips[i] != NULL; i++) {
        if (strcmp(w, skips[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int is_alpha_c(u8 c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int is_digit_c(u8 c) {
    return (c >= '0' && c <= '9');
}

int search_rtf(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 out[256];
    u16 out_len = 0;
    int state = RTF_TEXT;
    int depth = 0;
    int skip_depth = -1;
    int after_brace = 0;
    char word[32];
    u16 wlen = 0;
    u8 hex_hi = 0;
    size_t got;

    fseek(fp, 0L, SEEK_SET);
    stream_begin(&g_stream, opts, re, path);

    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0 && !g_stream.stopped) {
        u16 i;
        for (i = 0; i < (u16)got && !g_stream.stopped; i++) {
            u8 c = g_iobuf[i];
            int reprocess;
            do {
                reprocess = 0;
                switch (state) {
                case RTF_TEXT:
                    if (c == '{') {
                        depth++;
                        after_brace = 1;
                    } else if (c == '}') {
                        if (skip_depth == depth) {
                            skip_depth = -1;
                        }
                        if (depth > 0) {
                            depth--;
                        }
                        after_brace = 0;
                    } else if (c == '\\') {
                        state = RTF_ESC;
                    } else {
                        after_brace = 0;
                        if (skip_depth < 0 && c != '\r' && c != '\n') {
                            out[out_len++] = c;
                            if (out_len == sizeof(out)) {
                                stream_feed(&g_stream, out, out_len);
                                out_len = 0;
                            }
                        }
                    }
                    break;

                case RTF_ESC:
                    if (c == '*') {
                        if (after_brace && skip_depth < 0) {
                            skip_depth = depth;
                        }
                        after_brace = 0;
                        state = RTF_TEXT;
                    } else if (c == '\'') {
                        after_brace = 0;
                        state = RTF_HEX1;
                    } else if (is_alpha_c(c)) {
                        after_brace = 0;
                        wlen = 0;
                        word[wlen++] = (char)c;
                        state = RTF_WORD;
                    } else {
                        after_brace = 0;
                        if (skip_depth < 0) {
                            u8 emit_c = 0;
                            if (c == '\\' || c == '{' || c == '}') {
                                emit_c = c;
                            } else if (c == '~') {
                                emit_c = ' ';
                            } else if (c == '_' || c == '-') {
                                emit_c = '-';
                            } else if (c == '\r' || c == '\n') {
                                emit_c = '\n';
                            }
                            if (emit_c != 0) {
                                out[out_len++] = emit_c;
                                if (out_len == sizeof(out)) {
                                    stream_feed(&g_stream, out, out_len);
                                    out_len = 0;
                                }
                            }
                        }
                        state = RTF_TEXT;
                    }
                    break;

                case RTF_WORD:
                    if (is_alpha_c(c)) {
                        if (wlen < sizeof(word) - 1U) {
                            word[wlen++] = (char)c;
                        }
                    } else {
                        word[wlen] = '\0';
                        if (skip_depth < 0) {
                            if (is_rtf_skip_dest(word)) {
                                skip_depth = depth;
                            } else if (strcmp(word, "par") == 0 ||
                                       strcmp(word, "line") == 0) {
                                out[out_len++] = '\n';
                            } else if (strcmp(word, "tab") == 0) {
                                out[out_len++] = '\t';
                            }
                            if (out_len >= sizeof(out) - 1U) {
                                stream_feed(&g_stream, out, out_len);
                                out_len = 0;
                            }
                        }
                        if (c == '-' || is_digit_c(c)) {
                            state = RTF_PARAM;
                        } else if (c == ' ') {
                            state = RTF_TEXT;
                        } else {
                            state = RTF_TEXT;
                            reprocess = 1;
                        }
                    }
                    break;

                case RTF_PARAM:
                    if (is_digit_c(c)) {
                        /* consume numeric parameter */
                    } else if (c == ' ') {
                        state = RTF_TEXT;
                    } else {
                        state = RTF_TEXT;
                        reprocess = 1;
                    }
                    break;

                case RTF_HEX1:
                    {
                        int hv = hex_val(c);
                        if (hv >= 0) {
                            hex_hi = (u8)hv;
                            state = RTF_HEX2;
                        } else {
                            state = RTF_TEXT;
                            reprocess = 1;
                        }
                    }
                    break;

                case RTF_HEX2:
                    {
                        int lv = hex_val(c);
                        if (lv >= 0) {
                            u8 val = (u8)((hex_hi << 4) | (u8)lv);
                            if (skip_depth < 0 && val != 0) {
                                out[out_len++] = val;
                                if (out_len == sizeof(out)) {
                                    stream_feed(&g_stream, out, out_len);
                                    out_len = 0;
                                }
                            }
                            state = RTF_TEXT;
                        } else {
                            state = RTF_TEXT;
                            reprocess = 1;
                        }
                    }
                    break;
                }
            } while (reprocess && !g_stream.stopped);
        }
    }

    if (out_len > 0 && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

/* --- WordStar streaming adapter --- */

int search_wordstar(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 out[256];
    u16 out_len = 0;
    int at_sol = 1;
    int skip_line = 0;
    int last_was_cr = 0;
    size_t got;

    fseek(fp, 0L, SEEK_SET);
    stream_begin(&g_stream, opts, re, path);

    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0 && !g_stream.stopped) {
        u16 i;
        for (i = 0; i < (u16)got && !g_stream.stopped; i++) {
            u8 c = (u8)(g_iobuf[i] & 0x7FU);
            if (c == 0x1AU) {
                goto ws_done;
            }
            if (c == '\n' && last_was_cr) {
                last_was_cr = 0;
                continue;
            }
            last_was_cr = (c == '\r');

            if (c == '\r' || c == '\n') {
                if (!skip_line) {
                    out[out_len++] = '\n';
                    if (out_len == sizeof(out)) {
                        stream_feed(&g_stream, out, out_len);
                        out_len = 0;
                    }
                }
                at_sol = 1;
                skip_line = 0;
                continue;
            }

            if (at_sol) {
                at_sol = 0;
                if (c == '.') {
                    skip_line = 1;
                    continue;
                }
            }

            if (!skip_line && (c == '\t' || c >= 0x20U)) {
                out[out_len++] = c;
                if (out_len == sizeof(out)) {
                    stream_feed(&g_stream, out, out_len);
                    out_len = 0;
                }
            }
        }
    }

ws_done:
    if (out_len > 0 && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

/* --- WordPerfect 5.x / 6.x adapter --- */

int search_wordperfect(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[16];
    u32 doc_offset;
    u8 major;
    u16 encrypted;
    BufReader br;
    u8 out[256];
    u16 out_len = 0;
    int ch;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        return -2;
    }
    if (hdr[0] != 0xFFU || hdr[1] != 'W' || hdr[2] != 'P' || hdr[3] != 'C') {
        return -2;
    }
    doc_offset = rd32(hdr + 4);
    major = hdr[10];
    encrypted = rd16(hdr + 12);
    if (doc_offset < 16UL || encrypted != 0U) {
        return -2;
    }
    if (fseek(fp, (long)doc_offset, SEEK_SET) != 0) {
        return -2;
    }

    br_init(&br, fp);
    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped && (ch = br_getc(&br)) >= 0) {
        u8 b = (u8)ch;
        u8 emit = 0;
        int has_emit = 0;

        if (major < 2U) {
            if (b >= 0x20U && b <= 0x7EU) {
                emit = b;
                has_emit = 1;
            } else if (b == 0x80U || b == 0x0DU) {
                emit = ' ';
                has_emit = 1;
            } else if (b == 0x0AU || b == 0x0CU || b == 0x8CU) {
                emit = '\n';
                has_emit = 1;
            } else if (b == 0x09U) {
                emit = '\t';
                has_emit = 1;
            } else if (b == 0xA9U || b == 0xAAU) {
                emit = '-';
                has_emit = 1;
            } else if (b == 0xC0U) {
                u8 args[3];
                if (br_read(&br, args, 3) == 3) {
                    if (args[1] == 0U && args[0] >= 0x20U && args[0] <= 0x7EU) {
                        emit = args[0];
                        has_emit = 1;
                    }
                }
            } else if (b == 0xC1U) {
                br_skip(&br, 8UL);
                emit = '\t';
                has_emit = 1;
            } else if (b == 0xC2U) {
                br_skip(&br, 10UL);
                emit = ' ';
                has_emit = 1;
            } else if (b == 0xC3U || b == 0xC4U) {
                br_skip(&br, 2UL);
            } else if (b >= 0xC5U && b <= 0xCFU) {
                u16 tries = 0;
                while (tries < 16U) {
                    int nx = br_getc(&br);
                    if (nx < 0 || (u8)nx == b) {
                        break;
                    }
                    tries++;
                }
            } else if (b >= 0xD0U) {
                u8 args[3];
                if (br_read(&br, args, 3) == 3) {
                    u16 flen = rd16(args + 1);
                    br_skip(&br, (u32)flen);
                }
            }
        } else {
            if (b >= 0x20U && b <= 0x7EU) {
                emit = b;
                has_emit = 1;
            } else if (b == 0x80U || b == 0xCDU) {
                emit = ' ';
                has_emit = 1;
            } else if (b == 0xCCU) {
                emit = '\n';
                has_emit = 1;
            } else if (b == 0x09U) {
                emit = '\t';
                has_emit = 1;
            } else if (b >= 0xD0U && b <= 0xEFU) {
                u8 args[3];
                if (br_read(&br, args, 3) == 3) {
                    u16 total = rd16(args + 1);
                    if (total > 4U) {
                        br_skip(&br, (u32)(total - 4U));
                    }
                }
            } else if (b == 0xF0U) {
                u8 args[3];
                if (br_read(&br, args, 3) == 3) {
                    if (args[1] == 0U && args[0] >= 0x20U && args[0] <= 0x7EU) {
                        emit = args[0];
                        has_emit = 1;
                    }
                }
            }
        }

        if (has_emit) {
            out[out_len++] = emit;
            if (out_len == sizeof(out)) {
                stream_feed(&g_stream, out, out_len);
                out_len = 0;
            }
        }
    }

    if (out_len > 0 && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

#ifndef RGX_CLASSIC_SUBSET

/* --- Microsoft Word for DOS (.DOC magic 0x31 0xBE) --- */

int search_msword_dos(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[128];
    u32 fc_mac;
    u32 rem;
    u8 out[256];
    u16 out_len = 0;
    int last_cr = 0;

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        return -2;
    }
    if (hdr[0] != 0x31U || hdr[1] != 0xBEU || hdr[2] != 0x00U || hdr[3] != 0x00U) {
        return -2;
    }
    fc_mac = rd32(hdr + 14);
    if (fc_mac <= 0x80UL) {
        return -2;
    }

    rem = fc_mac - 0x80UL;
    stream_begin(&g_stream, opts, re, path);

    while (rem > 0UL && !g_stream.stopped) {
        u16 want = rem > (u32)IO_CHUNK ? IO_CHUNK : (u16)rem;
        size_t got = fread(g_iobuf, 1, want, fp);
        u16 i;
        if (got == 0) {
            break;
        }
        rem -= (u32)got;
        for (i = 0; i < (u16)got && !g_stream.stopped; i++) {
            u8 b = g_iobuf[i];
            u8 emit = 0;
            int has_emit = 0;

            if (b == '\n' && last_cr) {
                last_cr = 0;
                continue;
            }
            last_cr = (b == '\r');

            if (b == '\r' || b == '\n' || b == 0x0BU || b == 0x0CU) {
                emit = '\n';
                has_emit = 1;
            } else if (b == '\t') {
                emit = '\t';
                has_emit = 1;
            } else if (b == 0xA0U) {
                emit = ' ';
                has_emit = 1;
            } else if (b >= 0x20U && b <= 0x7EU) {
                emit = b;
                has_emit = 1;
            }

            if (has_emit) {
                out[out_len++] = emit;
                if (out_len == sizeof(out)) {
                    stream_feed(&g_stream, out, out_len);
                    out_len = 0;
                }
            }
        }
    }

    if (out_len > 0 && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

/* --- Norton Guides (.NG) --- */

static u16 cstr_nlen(const u8 *p, u16 maxlen) {
    u16 n = 0;
    while (n < maxlen && p[n] != '\0') {
        n++;
    }
    while (n > 0U && p[n - 1U] == ' ') {
        n--;
    }
    return n;
}

int search_norton_guide(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    u8 hdr[378];
    u16 tlen;
    u16 k;
    BufReader br;
    u8 rhdr[4];

    fseek(fp, 0L, SEEK_SET);
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        return -2;
    }
    if (hdr[0] != 'N' || hdr[1] != 'G') {
        return -2;
    }

    stream_begin(&g_stream, opts, re, path);
    tlen = cstr_nlen(hdr + 8, 40U);
    if (tlen > 0U) {
        stream_feed(&g_stream, (const u8 *)"Title: ", 7U);
        stream_feed(&g_stream, hdr + 8, tlen);
        stream_feed(&g_stream, (const u8 *)"\n", 1U);
    }
    for (k = 0U; k < 5U && !g_stream.stopped; k++) {
        const u8 *cp = hdr + 48U + k * 66U;
        u16 clen = cstr_nlen(cp, 66U);
        if (clen > 0U) {
            stream_feed(&g_stream, cp, clen);
            stream_feed(&g_stream, (const u8 *)"\n", 1U);
        }
    }

    br_init(&br, fp);
    while (!g_stream.stopped && br_read(&br, rhdr, 4U) == 4U) {
        u16 rec_type = rd16(rhdr);
        u16 rec_size = rd16(rhdr + 2);

        if (rec_type == 5U) {
            break;
        }
        if (rec_type == 0U || rec_type == 1U) {
            u8 sub[22];
            u16 nlines;
            u32 rem = (u32)rec_size;
            u8 out[256];
            u16 out_len = 0;

            if (br_read(&br, sub, 22U) != 22U) {
                break;
            }
            nlines = rd16(sub);
            if (rec_type == 0U && nlines > 0U) {
                br_skip(&br, (u32)nlines * 6UL);
            }

            while (rem > 0UL && !g_stream.stopped) {
                int raw = br_getc(&br);
                u8 b;
                if (raw < 0) {
                    break;
                }
                rem--;
                b = (u8)((u8)raw ^ 0x1AU);
                if (b == 0x00U) {
                    out[out_len++] = '\n';
                } else if (b == 0xFFU) {
                    if (rem > 0UL) {
                        int rc = br_getc(&br);
                        u8 cnt;
                        if (rc < 0) {
                            break;
                        }
                        rem--;
                        cnt = (u8)((u8)rc ^ 0x1AU);
                        while (cnt > 0U) {
                            out[out_len++] = ' ';
                            if (out_len == sizeof(out)) {
                                stream_feed(&g_stream, out, out_len);
                                out_len = 0;
                            }
                            cnt--;
                        }
                    }
                } else if (b == '^') {
                    if (rem > 0UL) {
                        int nc = br_getc(&br);
                        u8 c2;
                        if (nc < 0) {
                            break;
                        }
                        rem--;
                        c2 = (u8)((u8)nc ^ 0x1AU);
                        if (c2 == 'A' || c2 == 'a') {
                            u16 sk = rem < 2UL ? (u16)rem : 2U;
                            br_skip(&br, (u32)sk);
                            rem -= (u32)sk;
                        } else if (c2 == 'B' || c2 == 'b' || c2 == 'N' || c2 == 'n' ||
                                   c2 == 'R' || c2 == 'r' || c2 == 'U' || c2 == 'u') {
                            /* single-letter attribute toggle already consumed */
                        } else if (c2 == '^') {
                            out[out_len++] = '^';
                        } else if (c2 >= 0x20U && c2 <= 0x7EU) {
                            out[out_len++] = '^';
                            if (out_len == sizeof(out)) {
                                stream_feed(&g_stream, out, out_len);
                                out_len = 0;
                            }
                            out[out_len++] = c2;
                        }
                    }
                } else if (b == '\t' || (b >= 0x20U && b <= 0x7EU)) {
                    out[out_len++] = b;
                }
                if (out_len == sizeof(out)) {
                    stream_feed(&g_stream, out, out_len);
                    out_len = 0;
                }
            }
            if (out_len > 0U && !g_stream.stopped) {
                stream_feed(&g_stream, out, out_len);
            }
        } else if (rec_type == 2U) {
            br_skip(&br, (u32)rec_size);
        } else {
            break;
        }
    }

    return stream_finish(&g_stream);
}

#endif /* !RGX_CLASSIC_SUBSET */
#endif /* !RGX_ANSI_ONLY */

#if defined(RGX_ANSI_ONLY) || !defined(RGX_CLASSIC_SUBSET)

/* --- ANSI Art / NFO / DIZ + SAUCE metadata --- */

static void trim_sauce_field(const u8 *src, u16 max_len, u8 *dst, u16 *out_len) {
    u16 len = 0;
    u16 i;
    while (len < max_len && src[len] != '\0') {
        len++;
    }
    while (len > 0U && src[len - 1U] == ' ') {
        len--;
    }
    for (i = 0; i < len; i++) {
        dst[i] = (src[i] >= 0x20U && src[i] <= 0x7EU) ? src[i] : (u8)' ';
    }
    *out_len = len;
}

int search_ansi(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path) {
    BufReader br;
    u8 out[256];
    u16 out_len = 0;
    int last_cr = 0;
    int last_was_space = 1;
    int last_was_nl = 1;
    int ch;

    fseek(fp, 0L, SEEK_SET);
    br_init(&br, fp);
    stream_begin(&g_stream, opts, re, path);

    while (!g_stream.stopped && (ch = br_getc(&br)) >= 0) {
        u8 b = (u8)ch;

        if (b == 0x1AU) {
            u8 sauce[128];
            if (br_read(&br, sauce, 128U) == 128U &&
                memcmp(sauce, "SAUCE00", 7) == 0) {
                u8 f1[36], f2[21], f3[21];
                u16 l1 = 0, l2 = 0, l3 = 0;
                trim_sauce_field(sauce + 7, 35U, f1, &l1);
                trim_sauce_field(sauce + 42, 20U, f2, &l2);
                trim_sauce_field(sauce + 62, 20U, f3, &l3);
                if (out_len > 0U) {
                    stream_feed(&g_stream, out, out_len);
                    out_len = 0;
                }
                if (!last_was_nl) {
                    stream_feed(&g_stream, (const u8 *)"\n", 1U);
                }
                if (l1 > 0U || l2 > 0U || l3 > 0U) {
                    stream_feed(&g_stream, (const u8 *)"SAUCE: ", 7U);
                    stream_feed(&g_stream, f1, l1);
                    stream_feed(&g_stream, (const u8 *)" | ", 3U);
                    stream_feed(&g_stream, f2, l2);
                    stream_feed(&g_stream, (const u8 *)" | ", 3U);
                    stream_feed(&g_stream, f3, l3);
                    stream_feed(&g_stream, (const u8 *)"\n", 1U);
                }
            }
            break;
        }

        if (b == 0x1BU) {
            int nx = br_getc(&br);
            if (nx < 0) {
                break;
            }
            if ((u8)nx == '[') {
                int csi;
                while ((csi = br_getc(&br)) >= 0) {
                    u8 cb = (u8)csi;
                    if (cb >= 0x40U && cb <= 0x7EU) {
                        if (cb == 'C' && !last_was_space) {
                            out[out_len++] = ' ';
                            last_was_space = 1;
                            last_was_nl = 0;
                        }
                        break;
                    }
                }
            }
            last_cr = 0;
            if (out_len == sizeof(out)) {
                stream_feed(&g_stream, out, out_len);
                out_len = 0;
            }
            continue;
        }

        if (b == '\n' && last_cr) {
            last_cr = 0;
            continue;
        }
        last_cr = (b == '\r');

        if (b == '\r' || b == '\n') {
            out[out_len++] = '\n';
            last_was_nl = 1;
            last_was_space = 1;
        } else if (b == '\t') {
            out[out_len++] = '\t';
            last_was_nl = 0;
            last_was_space = 1;
        } else if (b >= 0x20U && b <= 0x7EU) {
            out[out_len++] = b;
            last_was_nl = 0;
            last_was_space = (b == ' ');
        } else if (b >= 0x80U) {
            if (!last_was_space) {
                out[out_len++] = ' ';
                last_was_nl = 0;
                last_was_space = 1;
            }
        }

        if (out_len == sizeof(out)) {
            stream_feed(&g_stream, out, out_len);
            out_len = 0;
        }
    }

    if (out_len > 0U && !g_stream.stopped) {
        stream_feed(&g_stream, out, out_len);
    }
    return stream_finish(&g_stream);
}

#endif /* RGX_ANSI_ONLY || !RGX_CLASSIC_SUBSET */
