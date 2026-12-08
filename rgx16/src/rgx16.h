/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_H
#define RGX16_H

typedef unsigned char    u8;
typedef unsigned short   u16;
typedef unsigned long    u32;
typedef unsigned __int64 u64;
typedef signed short     s16;
typedef signed long      s32;

#define RGX16_VERSION "0.1.0"

typedef struct {
    int ignore_case;        /* -i */
    int fixed_strings;      /* -F */
    int line_number;        /* -n */
    int count_only;         /* -c */
    int files_with_matches; /* -l */
    int invert_match;       /* -v */
    int word_regexp;        /* -w */
    int show_filename;      /* -1=auto, 0=never (-h), 1=always (-H) */
    int search_binary;      /* -a */
    int no_adapters;        /* --no-adapters */
    const char *pattern;
    int match_found;
    int had_error;
} RgxOpts;

#endif /* RGX16_H */
