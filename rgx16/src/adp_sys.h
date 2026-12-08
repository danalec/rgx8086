/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_SYS_H
#define RGX16_ADP_SYS_H

#include "adp_com.h"

int search_fat_img(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_exe_bin(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_SYS_H */
