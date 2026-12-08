/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_STREAM_H
#define RGX16_STREAM_H

#include "rgx16.h"
#include "regex.h"

#define RGX_LINE_CAP 1024

typedef struct {
    const RgxOpts *opts;
    const RgxRegex *re;
    const char *display_path;
    u32 line_no;
    u32 match_count;
    int stopped;
    int line_trunc;
    u16 line_len;
    char line_buf[RGX_LINE_CAP];
} StreamCtx;

void stream_begin(StreamCtx *ctx, const RgxOpts *opts, const RgxRegex *re,
                  const char *display_path);

void stream_feed(StreamCtx *ctx, const u8 *data, u16 len);

/* Returns 1 if any match occurred, 0 otherwise. */
int stream_finish(StreamCtx *ctx);

#endif /* RGX16_STREAM_H */
