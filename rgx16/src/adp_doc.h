/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_DOC_H
#define RGX16_ADP_DOC_H

#include "adp_com.h"

int search_rtf(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_wordstar(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_wordperfect(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_msword_dos(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_norton_guide(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_ansi(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_DOC_H */
