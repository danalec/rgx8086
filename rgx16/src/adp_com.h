/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_COM_H
#define RGX16_ADP_COM_H

#include "rgx16.h"
#include "regex.h"
#include "stream.h"
#include <stdio.h>

#define IO_CHUNK    2048U
#define DBF_REC_MAX 4096U

extern StreamCtx g_stream;
extern u8 g_iobuf[IO_CHUNK];
extern u8 g_recbuf[DBF_REC_MAX];
extern char g_disp[256];

typedef struct {
    FILE *fp;
    u16 pos;
    u16 len;
} BufReader;

u16 rd16(const u8 *p);
u32 rd32(const u8 *p);
u16 be16(const u8 *p);
u32 be32(const u8 *p);
int ci_eq(char a, char b);
int has_ext(const char *path, const char *ext);
int has_basename(const char *path, const char *name);
int has_nul(const u8 *buf, u16 len);

void br_init(BufReader *br, FILE *fp);
int br_getc(BufReader *br);
u16 br_read(BufReader *br, u8 *dst, u16 n);
void br_skip(BufReader *br, u32 n);

void build_member_display(const char *arch_path, const char *member);
u16 format_cell_ref(u16 col, u16 row, char *dst);
int hex_val(u8 c);

int search_plain(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_COM_H */
