/* SPDX-License-Identifier: Apache-2.0 */

#include "walk.h"
#include "adapters.h"
#include <dos.h>
#include <stdio.h>
#include <string.h>

#define WALK_MAX_DEPTH 16
#define WALK_PATH_MAX  128

typedef struct {
    char dir[WALK_PATH_MAX];
    struct find_t ft;
    int started;
} WalkFrame;

static WalkFrame s_stack[WALK_MAX_DEPTH];

static void normalize_path(char *dst, u16 cap, const char *src) {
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

static int is_root_or_dot(const char *p) {
    u16 len = (u16)strlen(p);
    if (strcmp(p, ".") == 0 || strcmp(p, "..") == 0) return 1;
    if (strcmp(p, "\\") == 0) return 1;
    if (len == 2U && p[1] == ':') return 1;
    if (len == 3U && p[1] == ':' && p[2] == '\\') return 1;
    return 0;
}

static void join_path(char *dst, u16 cap, const char *dir, const char *name) {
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
    if (nlen > (u16)(cap - 1U - pos)) {
        nlen = (u16)(cap - 1U - pos);
    }
    memcpy(dst + pos, name, nlen);
    dst[pos + nlen] = '\0';
}

int walk_target_is_dir(const char *target) {
    char norm[WALK_PATH_MAX];
    struct find_t ft;
    unsigned rc;

    normalize_path(norm, sizeof(norm), target);
    if (is_root_or_dot(norm)) {
        return 1;
    }

    rc = _dos_findfirst(norm,
                        _A_NORMAL | _A_RDONLY | _A_HIDDEN | _A_SYSTEM |
                        _A_ARCH | _A_SUBDIR,
                        &ft);
    if (rc != 0) {
        return -1;
    }
    return (ft.attrib & _A_SUBDIR) ? 1 : 0;
}

static void run_file(RgxOpts *opts, const RgxRegex *re, const char *path) {
    int r = search_file(opts, re, path);
    if (r > 0) {
        opts->match_found = 1;
    } else if (r < 0) {
        fprintf(stderr, "rgx16: cannot open %s\n", path);
        opts->had_error = 1;
    }
}

void walk_path(RgxOpts *opts, const RgxRegex *re, const char *target) {
    char norm[WALK_PATH_MAX];
    int kind;
    int sp = 0;

    normalize_path(norm, sizeof(norm), target);
    kind = walk_target_is_dir(norm);
    if (kind < 0) {
        fprintf(stderr, "rgx16: %s: no such file or directory\n", target);
        opts->had_error = 1;
        return;
    }
    if (kind == 0) {
        run_file(opts, re, norm);
        return;
    }

    strncpy(s_stack[0].dir, norm, WALK_PATH_MAX - 1);
    s_stack[0].dir[WALK_PATH_MAX - 1] = '\0';
    s_stack[0].started = 0;
    sp = 1;

    while (sp > 0) {
        WalkFrame *fr = &s_stack[sp - 1];
        unsigned rc;

        if (!fr->started) {
            char pat[WALK_PATH_MAX];
            join_path(pat, sizeof(pat), fr->dir, "*.*");
            fr->started = 1;
            rc = _dos_findfirst(pat,
                                _A_NORMAL | _A_RDONLY | _A_ARCH | _A_SUBDIR,
                                &fr->ft);
        } else {
            rc = _dos_findnext(&fr->ft);
        }

        if (rc != 0) {
            sp--;
            continue;
        }

        if (strcmp(fr->ft.name, ".") == 0 || strcmp(fr->ft.name, "..") == 0) {
            continue;
        }

        {
            char child[WALK_PATH_MAX];
            join_path(child, sizeof(child), fr->dir, fr->ft.name);

            if (fr->ft.attrib & _A_SUBDIR) {
                if (sp < WALK_MAX_DEPTH) {
                    strncpy(s_stack[sp].dir, child, WALK_PATH_MAX - 1);
                    s_stack[sp].dir[WALK_PATH_MAX - 1] = '\0';
                    s_stack[sp].started = 0;
                    sp++;
                }
            } else {
                run_file(opts, re, child);
            }
        }
    }
}

int walk_each_file(const char *target, WalkFileCb cb, void *ud) {
    char norm[WALK_PATH_MAX];
    int kind;
    int sp = 0;

    normalize_path(norm, sizeof(norm), target);
    kind = walk_target_is_dir(norm);
    if (kind < 0) {
        return -1;
    }
    if (kind == 0) {
        return cb(norm, ud);
    }

    strncpy(s_stack[0].dir, norm, WALK_PATH_MAX - 1);
    s_stack[0].dir[WALK_PATH_MAX - 1] = '\0';
    s_stack[0].started = 0;
    sp = 1;

    while (sp > 0) {
        WalkFrame *fr = &s_stack[sp - 1];
        unsigned rc;

        if (!fr->started) {
            char pat[WALK_PATH_MAX];
            join_path(pat, sizeof(pat), fr->dir, "*.*");
            fr->started = 1;
            rc = _dos_findfirst(pat,
                                _A_NORMAL | _A_RDONLY | _A_ARCH | _A_SUBDIR,
                                &fr->ft);
        } else {
            rc = _dos_findnext(&fr->ft);
        }

        if (rc != 0) {
            sp--;
            continue;
        }

        if (strcmp(fr->ft.name, ".") == 0 || strcmp(fr->ft.name, "..") == 0) {
            continue;
        }

        {
            char child[WALK_PATH_MAX];
            join_path(child, sizeof(child), fr->dir, fr->ft.name);

            if (fr->ft.attrib & _A_SUBDIR) {
                if (sp < WALK_MAX_DEPTH) {
                    strncpy(s_stack[sp].dir, child, WALK_PATH_MAX - 1);
                    s_stack[sp].dir[WALK_PATH_MAX - 1] = '\0';
                    s_stack[sp].started = 0;
                    sp++;
                }
            } else {
                if (cb(child, ud) != 0) {
                    return -1;
                }
            }
        }
    }
    return 0;
}
