/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_BBS_H
#define RGX16_ADP_BBS_H

#include "adp_com.h"

int search_qwk_dat(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_qwk_zip(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_fidonet_pkt(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_fidonet_msg(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);
int search_mbx(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_BBS_H */
