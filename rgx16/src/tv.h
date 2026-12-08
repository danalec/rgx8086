/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_TV_H
#define RGX16_TV_H

#include "rgx16.h"
#include "regex.h"

int tv_build_store(const char *store_dir, const char *src_dir);
int tv_inspect_store(const char *store_dir);
int tv_search_store(const char *store_dir, RgxOpts *opts, const RgxRegex *re);

#endif /* RGX16_TV_H */
