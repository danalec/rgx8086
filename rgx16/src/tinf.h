/* SPDX-License-Identifier: Apache-2.0 */

#ifndef RGX16_TINF_H
#define RGX16_TINF_H

#include "rgx16.h"
#include <stdio.h>

typedef int (*TinfEmitFn)(void *ud, const u8 *buf, u16 len);

/*
 * Inflate a raw RFC 1951 DEFLATE stream from `fp`, reading at most `comp_size`
 * bytes (or until EOF if comp_size == 0xFFFFFFFFUL), emitting uncompressed
 * chunks to `emit(ud, buf, len)`.
 *
 * Returns:
 *   0  on clean end-of-stream or early stop requested by emit() returning non-zero
 *  -1  on corrupted stream or I/O error
 */
int tinf_inflate_stream(FILE *fp, u32 comp_size, TinfEmitFn emit, void *ud);

#endif /* RGX16_TINF_H */
