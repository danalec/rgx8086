/* SPDX-License-Identifier: Apache-2.0 */

#include "adp_com.h"
#include <string.h>

StreamCtx g_stream;
u8 g_iobuf[IO_CHUNK];
u8 g_recbuf[DBF_REC_MAX];
char g_disp[256];

u16 rd16(const u8 *p) {
    return (u16)p[0] | ((u16)p[1] << 8);
}

u32 rd32(const u8 *p) {
    return (u32)p[0] |
           ((u32)p[1] << 8) |
           ((u32)p[2] << 16) |
           ((u32)p[3] << 24);
}

u16 be16(const u8 *p) {
    return ((u16)p[0] << 8) | (u16)p[1];
}

u32 be32(const u8 *p) {
    return ((u32)p[0] << 24) |
           ((u32)p[1] << 16) |
           ((u32)p[2] << 8) |
           (u32)p[3];
}

int ci_eq(char a, char b) {
    if (a >= 'A' && a <= 'Z') {
        a = (char)(a + ('a' - 'A'));
    }
    if (b >= 'A' && b <= 'Z') {
        b = (char)(b + ('a' - 'A'));
    }
    return a == b;
}

int has_ext(const char *path, const char *ext) {
    const char *dot = strrchr(path, '.');
    const char *sep1 = strrchr(path, '\\');
    const char *sep2 = strrchr(path, '/');
    const char *last_sep = sep1 > sep2 ? sep1 : sep2;
    u16 i;

    if (!dot || (last_sep && dot < last_sep)) {
        return 0;
    }
    for (i = 0; ext[i] != '\0' && dot[i] != '\0'; i++) {
        if (!ci_eq(dot[i], ext[i])) {
            return 0;
        }
    }
    return ext[i] == '\0' && dot[i] == '\0';
}

int has_basename(const char *path, const char *name) {
    const char *sep1 = strrchr(path, '\\');
    const char *sep2 = strrchr(path, '/');
    const char *base = path;
    u16 i;

    if (sep1 && sep1 + 1 > base) {
        base = sep1 + 1;
    }
    if (sep2 && sep2 + 1 > base) {
        base = sep2 + 1;
    }
    for (i = 0; name[i] != '\0' && base[i] != '\0'; i++) {
        if (!ci_eq(base[i], name[i])) {
            return 0;
        }
    }
    return name[i] == '\0' && base[i] == '\0';
}

int has_nul(const u8 *buf, u16 len) {
    u16 check = len > 512U ? 512U : len;
    u16 i;
    for (i = 0; i < check; i++) {
        if (buf[i] == 0) {
            return 1;
        }
    }
    return 0;
}

void br_init(BufReader *br, FILE *fp) {
    br->fp = fp;
    br->pos = 0;
    br->len = 0;
}

int br_getc(BufReader *br) {
    if (br->pos >= br->len) {
        size_t got = fread(g_iobuf, 1, sizeof(g_iobuf), br->fp);
        if (got == 0) {
            return -1;
        }
        br->pos = 0;
        br->len = (u16)got;
    }
    return (int)g_iobuf[br->pos++];
}

u16 br_read(BufReader *br, u8 *dst, u16 n) {
    u16 done = 0;
    while (done < n) {
        int ch = br_getc(br);
        if (ch < 0) {
            break;
        }
        dst[done++] = (u8)ch;
    }
    return done;
}

void br_skip(BufReader *br, u32 n) {
    u16 avail = (u16)(br->len - br->pos);
    if (n <= (u32)avail) {
        br->pos = (u16)(br->pos + (u16)n);
        return;
    }
    n -= (u32)avail;
    br->pos = br->len;
    if (n >= 64UL) {
        (void)fseek(br->fp, (long)n, SEEK_CUR);
        return;
    }
    while (n > 0) {
        if (br_getc(br) < 0) {
            return;
        }
        n--;
    }
}

void build_member_display(const char *arch_path, const char *member) {
    u16 alen = (u16)strlen(arch_path);
    u16 mlen = (u16)strlen(member);
    u16 pos = 0;

    if (alen > 120U) {
        alen = 120U;
    }
    memcpy(g_disp, arch_path, alen);
    pos = alen;
    g_disp[pos++] = ':';
    if (mlen > (u16)(sizeof(g_disp) - 1U - pos)) {
        mlen = (u16)(sizeof(g_disp) - 1U - pos);
    }
    memcpy(g_disp + pos, member, mlen);
    pos = (u16)(pos + mlen);
    g_disp[pos] = '\0';
}

u16 format_cell_ref(u16 col, u16 row, char *dst) {
    char tmp[8];
    u16 n = 0;
    u16 len = 0;
    u32 c = (u32)col;

    do {
        tmp[n++] = (char)('A' + (c % 26UL));
        if (c < 26UL) {
            break;
        }
        c = (c / 26UL) - 1UL;
    } while (n < sizeof(tmp));

    while (n > 0) {
        dst[len++] = tmp[--n];
    }
    len = (u16)(len + (u16)sprintf(dst + len, "%lu", (unsigned long)row + 1UL));
    return len;
}

int hex_val(u8 c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

int search_plain(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                 const char *path) {
    size_t got;
    int first = 1;

    fseek(fp, 0L, SEEK_SET);
    stream_begin(&g_stream, opts, re, path);

    while ((got = fread(g_iobuf, 1, IO_CHUNK, fp)) > 0) {
        if (first) {
            first = 0;
            if (!opts->search_binary && has_nul(g_iobuf, (u16)got)) {
                return 0;
            }
        }
        stream_feed(&g_stream, g_iobuf, (u16)got);
        if (g_stream.stopped) {
            break;
        }
    }
    return stream_finish(&g_stream);
}
