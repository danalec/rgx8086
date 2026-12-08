/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADP_ZIP_H
#define RGX16_ADP_ZIP_H

#include "adp_com.h"

typedef int (*ZipMemberFn)(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                           const char *arch_path, const char *member,
                           u16 method, u32 comp_size, void *ud);

int zip_walk_members(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                     const char *path, ZipMemberFn cb, void *ud);

int stream_zip_member_default(FILE *fp, const RgxOpts *opts, const RgxRegex *re,
                              const char *zip_path, const char *member,
                              u16 method, u32 comp_size, void *ud);

int search_zip(FILE *fp, const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADP_ZIP_H */
