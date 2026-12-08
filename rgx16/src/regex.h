/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_REGEX_H
#define RGX16_REGEX_H

#include "rgx16.h"

#define RGX_MAX_PROG   256
#define RGX_MAX_CCLASS 32
#define RGX_STATE_WORDS 16 /* 16 * 16 = 256 states */

enum {
    OP_MATCH = 0,
    OP_LIT,
    OP_ANY,
    OP_BOL,
    OP_EOL,
    OP_CLASS,
    OP_NCLASS,
    OP_SPLIT,
    OP_JMP
};

typedef struct {
    u8 bits[32]; /* 256-bit ASCII/byte bitmap */
} RgxClass;

typedef struct {
    u8 op;
    u8 ch;
    u16 out;
    u16 out1;
} RgxInst;

typedef struct {
    int fixed;
    int icase;
    int word;
    u16 fixed_len;
    const char *fixed_pat;
    u16 ninst;
    u16 start;
    u16 nclass;
    RgxInst prog[RGX_MAX_PROG];
    RgxClass classes[RGX_MAX_CCLASS];
} RgxRegex;

/* Returns 0 on success, -1 on syntax/capacity error (writes errbuf). */
int regex_compile(RgxRegex *re, const char *pat, int fixed, int icase, int word,
                  char *errbuf, u16 errcap);

/* Returns 1 if pattern matches anywhere in line[0..len), 0 otherwise. */
int regex_search_line(const RgxRegex *re, const char *line, u16 len);

#endif /* RGX16_REGEX_H */
