/* SPDX-License-Identifier: Apache-2.0 */

#include "rgx16.h"
#include "regex.h"
#include "walk.h"
#ifdef RGX_FEAT_TV
#include "tv.h"
#endif
#include <stdio.h>
#include <string.h>

#if defined(RGX_FLAVOR_MIN)
#define RGX16_PROG_NAME "RGX16MIN"
#define RGX16_VER_DESC  "16-bit DOS 8086 - Minimal"
#define RGX16_ADP_LIST  "none (core engine)"
#elif defined(RGX_FLAVOR_DOC)
#define RGX16_PROG_NAME "RGX16DOC"
#define RGX16_VER_DESC  "16-bit DOS 8086 - Documents"
#define RGX16_ADP_LIST  "RTF/WS/WPD/DOC/NG/ANS/NFO/DIZ"
#elif defined(RGX_FLAVOR_TAB)
#define RGX16_PROG_NAME "RGX16TAB"
#define RGX16_VER_DESC  "16-bit DOS 8086 - Tables & DBs"
#define RGX16_ADP_LIST  "DBF/DBT/FPT/WK1/WQ1/SLK/DIF"
#elif defined(RGX_FLAVOR_ARC)
#define RGX16_PROG_NAME "RGX16ARC"
#define RGX16_VER_DESC  "16-bit DOS 8086 - Archives"
#define RGX16_ADP_LIST  "ZIP/ARJ/LZH/ARC/ZOO/CAB"
#elif defined(RGX_FLAVOR_BBS)
#define RGX16_PROG_NAME "RGX16BBS"
#define RGX16_VER_DESC  "16-bit DOS 8086 - BBS & Mail"
#define RGX16_ADP_LIST  "QWK/PKT/MSG/MBX/ANS/NFO/DIZ"
#elif defined(RGX_FLAVOR_SYS)
#define RGX16_PROG_NAME "RGX16SYS"
#define RGX16_VER_DESC  "16-bit DOS 8086 - Disk & Binaries"
#define RGX16_ADP_LIST  "IMG/IMA/VFD/EXE/DLL/COM"
#else
#define RGX16_PROG_NAME "RGX16"
#define RGX16_VER_DESC  "16-bit DOS 8086 + Tesla Valve"
#define RGX16_ADP_LIST  "ZIP/RTF/DBF/WS/WPD/WK1"
#endif

static void print_version(void) {
    printf("rgx16 %s (%s)\n", RGX16_VERSION, RGX16_VER_DESC);
}

static void print_help(void) {
    printf("Usage: %s [OPTIONS] PATTERN [PATH...]\n", RGX16_PROG_NAME);
#ifdef RGX_FEAT_TV
    printf("       %s --tv STORE [OPTIONS] PATTERN\n", RGX16_PROG_NAME);
    printf("       %s --tv-build STORE SRC_DIR\n", RGX16_PROG_NAME);
    printf("       %s --tv-inspect STORE\n", RGX16_PROG_NAME);
#endif
    printf("\nOptions:\n");
    printf("  -i, --ignore-case         Case-insensitive search\n");
    printf("  -F, --fixed-strings       Treat pattern as a literal string\n");
    printf("  -n, --line-number         Show 1-based line numbers\n");
    printf("  -c, --count               Print count of matching lines per file\n");
    printf("  -l, --files-with-matches  Print only paths with matches\n");
    printf("  -v, --invert-match        Select non-matching lines\n");
    printf("  -w, --word-regexp         Match whole words only\n");
    printf("  -H, --with-filename       Always print file path\n");
    printf("  -h, --no-filename         Never print file path\n");
    printf("  -a, --text                Search binary files\n");
    printf("      --no-adapters         Disable format adapters (%s)\n", RGX16_ADP_LIST);
#ifdef RGX_FEAT_TV
    printf("      --tv STORE            Search a Tesla Valve pack store\n");
    printf("      --pack STORE          Alias for --tv STORE\n");
    printf("      --tv-build STORE SRC  Build a Tesla Valve pack store from SRC\n");
    printf("      --tv-inspect STORE    Inspect a Tesla Valve pack store manifest\n");
#endif
    printf("  -V, --version             Show version\n");
    printf("      --help                Show this help\n");
}

static int apply_short_flag(RgxOpts *opts, char ch) {
    switch (ch) {
    case 'i': opts->ignore_case = 1; return 0;
    case 'F': opts->fixed_strings = 1; return 0;
    case 'n': opts->line_number = 1; return 0;
    case 'c': opts->count_only = 1; return 0;
    case 'l': opts->files_with_matches = 1; return 0;
    case 'v': opts->invert_match = 1; return 0;
    case 'w': opts->word_regexp = 1; return 0;
    case 'H': opts->show_filename = 1; return 0;
    case 'h': opts->show_filename = 0; return 0;
    case 'a': opts->search_binary = 1; return 0;
    default: return -1;
    }
}

#define MAX_PATHS 32

int main(int argc, char **argv) {
    static RgxOpts opts;
    static RgxRegex re;
    const char *paths[MAX_PATHS];
#ifdef RGX_FEAT_TV
    const char *tv_search_arg = NULL;
    const char *tv_inspect_arg = NULL;
    const char *tv_build_store_arg = NULL;
    const char *tv_build_src_arg = NULL;
#endif
    int npaths = 0;
    int end_of_flags = 0;
    int i;
    char errbuf[128];

    memset(&opts, 0, sizeof(opts));
    opts.show_filename = -1;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_of_flags && strcmp(arg, "--") == 0) {
            end_of_flags = 1;
            continue;
        }

        if (!end_of_flags && arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "--help") == 0) {
                print_help();
                return 0;
            }
            if (strcmp(arg, "--version") == 0 || strcmp(arg, "-V") == 0) {
                print_version();
                return 0;
            }
            if (strcmp(arg, "--ignore-case") == 0) { opts.ignore_case = 1; continue; }
            if (strcmp(arg, "--fixed-strings") == 0) { opts.fixed_strings = 1; continue; }
            if (strcmp(arg, "--line-number") == 0) { opts.line_number = 1; continue; }
            if (strcmp(arg, "--count") == 0) { opts.count_only = 1; continue; }
            if (strcmp(arg, "--files-with-matches") == 0) { opts.files_with_matches = 1; continue; }
            if (strcmp(arg, "--invert-match") == 0) { opts.invert_match = 1; continue; }
            if (strcmp(arg, "--word-regexp") == 0) { opts.word_regexp = 1; continue; }
            if (strcmp(arg, "--with-filename") == 0) { opts.show_filename = 1; continue; }
            if (strcmp(arg, "--no-filename") == 0) { opts.show_filename = 0; continue; }
            if (strcmp(arg, "--text") == 0) { opts.search_binary = 1; continue; }
            if (strcmp(arg, "--no-adapters") == 0) { opts.no_adapters = 1; continue; }

#ifdef RGX_FEAT_TV
            if (strcmp(arg, "--tv") == 0 || strcmp(arg, "--pack") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "rgx16: missing store path after --tv\n");
                    return 2;
                }
                tv_search_arg = argv[++i];
                continue;
            }
            if (strcmp(arg, "--tv-inspect") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "rgx16: missing store path after --tv-inspect\n");
                    return 2;
                }
                tv_inspect_arg = argv[++i];
                continue;
            }
            if (strcmp(arg, "--tv-build") == 0) {
                if (i + 2 >= argc) {
                    fprintf(stderr, "rgx16: missing args after --tv-build\n");
                    return 2;
                }
                tv_build_store_arg = argv[++i];
                tv_build_src_arg = argv[++i];
                continue;
            }
#else
            if (strcmp(arg, "--tv") == 0 || strcmp(arg, "--pack") == 0 ||
                strcmp(arg, "--tv-inspect") == 0 || strcmp(arg, "--tv-build") == 0) {
                fprintf(stderr, "rgx16: --tv requires classic RGX16.EXE\n");
                return 2;
            }
#endif

            if (arg[1] == '-') {
                fprintf(stderr, "rgx16: unknown option: %s\n", arg);
                return 2;
            }

            {
                const char *p = arg + 1;
                while (*p != '\0') {
                    if (apply_short_flag(&opts, *p) != 0) {
                        fprintf(stderr, "rgx16: unknown option: -%c\n", *p);
                        return 2;
                    }
                    p++;
                }
            }
            continue;
        }

        if (opts.pattern == NULL) {
            opts.pattern = arg;
        } else {
            if (npaths >= MAX_PATHS) {
                fprintf(stderr, "rgx16: too many paths\n");
                return 2;
            }
            paths[npaths++] = arg;
        }
    }

#ifdef RGX_FEAT_TV
    if (tv_build_store_arg != NULL) {
        return tv_build_store(tv_build_store_arg, tv_build_src_arg);
    }

    if (tv_inspect_arg != NULL) {
        return tv_inspect_store(tv_inspect_arg);
    }
#endif

    if (opts.pattern == NULL) {
        fprintf(stderr, "rgx16: missing pattern (try --help)\n");
        return 2;
    }

#ifdef RGX_FEAT_TV
    if (tv_search_arg != NULL) {
        if (opts.show_filename == -1) {
            opts.show_filename = 1;
        }
        errbuf[0] = '\0';
        if (regex_compile(&re, opts.pattern, opts.fixed_strings,
                          opts.ignore_case, opts.word_regexp,
                          errbuf, sizeof(errbuf)) != 0) {
            fprintf(stderr, "rgx16: regex error: %s\n",
                    errbuf[0] ? errbuf : "invalid pattern");
            return 2;
        }
        return tv_search_store(tv_search_arg, &opts, &re);
    }
#endif

    if (npaths == 0) {
        paths[npaths++] = ".";
    }

    if (opts.show_filename == -1) {
        if (npaths > 1) {
            opts.show_filename = 1;
        } else {
            opts.show_filename = (walk_target_is_dir(paths[0]) == 1) ? 1 : 0;
        }
    }

    errbuf[0] = '\0';
    if (regex_compile(&re, opts.pattern, opts.fixed_strings,
                      opts.ignore_case, opts.word_regexp,
                      errbuf, sizeof(errbuf)) != 0) {
        fprintf(stderr, "rgx16: regex error: %s\n",
                errbuf[0] ? errbuf : "invalid pattern");
        return 2;
    }

    for (i = 0; i < npaths; i++) {
        walk_path(&opts, &re, paths[i]);
    }

    if (opts.had_error) {
        return 2;
    }
    return opts.match_found ? 0 : 1;
}
