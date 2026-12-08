/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_WALK_H
#define RGX16_WALK_H

#include "rgx16.h"
#include "regex.h"

typedef int (*WalkFileCb)(const char *path, void *ud);

/* Check whether a CLI target is a directory (1), regular file (0), or error (-1). */
int walk_target_is_dir(const char *target);

/* Walk a file or directory tree (using explicit stack, no recursion). */
void walk_path(RgxOpts *opts, const RgxRegex *re, const char *target);

/* Walk a file or directory tree, invoking cb(path, ud) on each regular file. */
int walk_each_file(const char *target, WalkFileCb cb, void *ud);

#endif /* RGX16_WALK_H */
