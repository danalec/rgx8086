/* SPDX-License-Identifier: Apache-2.0 */

#include "stream.h"
#include <stdio.h>
#include <string.h>

static void flush_line(StreamCtx *ctx) {
    u16 len = ctx->line_len;
    int matched;

    if (len > 0 && ctx->line_buf[len - 1] == '\r') {
        len--;
    }

    ctx->line_no++;
    matched = regex_search_line(ctx->re, ctx->line_buf, len);
    if (ctx->opts->invert_match) {
        matched = !matched;
    }

    if (matched) {
        ctx->match_count++;
        if (ctx->opts->files_with_matches) {
            ctx->stopped = 1;
        } else if (!ctx->opts->count_only) {
            int show_path = (ctx->opts->show_filename == 1);
            if (show_path && ctx->opts->line_number) {
                printf("%s:%lu:", ctx->display_path, ctx->line_no);
            } else if (show_path) {
                printf("%s:", ctx->display_path);
            } else if (ctx->opts->line_number) {
                printf("%lu:", ctx->line_no);
            }
            if (len > 0) {
                fwrite(ctx->line_buf, 1, len, stdout);
            }
            putchar('\n');
        }
    }

    ctx->line_len = 0;
    ctx->line_trunc = 0;
}

void stream_begin(StreamCtx *ctx, const RgxOpts *opts, const RgxRegex *re,
                  const char *display_path) {
    ctx->opts = opts;
    ctx->re = re;
    ctx->display_path = display_path;
    ctx->line_no = 0;
    ctx->match_count = 0;
    ctx->stopped = 0;
    ctx->line_trunc = 0;
    ctx->line_len = 0;
}

void stream_feed(StreamCtx *ctx, const u8 *data, u16 len) {
    u16 i;

    if (ctx->stopped) {
        return;
    }

    for (i = 0; i < len; i++) {
        u8 b = data[i];
        if (b == '\n') {
            flush_line(ctx);
            if (ctx->stopped) {
                return;
            }
        } else if (!ctx->line_trunc) {
            if (ctx->line_len < RGX_LINE_CAP - 1) {
                ctx->line_buf[ctx->line_len++] = (char)b;
            } else {
                ctx->line_trunc = 1;
            }
        }
    }
}

int stream_finish(StreamCtx *ctx) {
    if (!ctx->stopped && ctx->line_len > 0) {
        flush_line(ctx);
    }

    if (ctx->match_count > 0) {
        if (ctx->opts->files_with_matches) {
            printf("%s\n", ctx->display_path);
        } else if (ctx->opts->count_only) {
            if (ctx->opts->show_filename == 1) {
                printf("%s:%lu\n", ctx->display_path, ctx->match_count);
            } else {
                printf("%lu\n", ctx->match_count);
            }
        }
        return 1;
    }
    return 0;
}
