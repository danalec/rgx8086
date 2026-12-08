/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_TAB_H
#define RGX16_ADP_TAB_H

#include "adp_com.h"

int is_dbf_version(u8 v);
int search_dbf(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_lotus(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_sylk(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_dif(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_dbt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_fpt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_TAB_H */
