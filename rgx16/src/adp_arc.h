/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_ARC_H
#define RGX16_ADP_ARC_H

#include "adp_com.h"

int search_arj(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_lzh(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_arc(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_zoo(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_cab(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_ARC_H */
