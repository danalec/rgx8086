/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_ADAPTERS_H
#define RGX16_ADAPTERS_H

#include "rgx16.h"
#include "regex.h"

/*
 * Search a single file (dispatching to format adapters unless --no-adapters).
 * Returns:
 *   1  if at least one match was found
 *   0  if no match was found
 *  -1  on I/O error opening the file
 */
int search_file(const RgxOpts *opts, const RgxRegex *re, const char *path);

#endif /* RGX16_ADAPTERS_H */
