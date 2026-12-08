#!/usr/bin/env python3
"""Rewrite ELF32 R_386_PLT32 (4) relocations to R_386_PC32 (2) for Open Watcom wlink."""

import struct
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: fix_relocs.py <obj.o>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    with open(path, "rb") as f:
        data = bytearray(f.read())
    (e_shoff,) = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum = struct.unpack_from("<HH", data, 46)
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_type, _, _, sh_offset, sh_size = struct.unpack_from("<IIIII", data, off + 4)
        if sh_type == 9:  # SHT_REL
            for roff in range(sh_offset, sh_offset + sh_size, 8):
                _, r_info = struct.unpack_from("<II", data, roff)
                if (r_info & 0xFF) == 4:
                    struct.pack_into("<I", data, roff + 4, (r_info & ~0xFF) | 2)
    with open(path, "wb") as f:
        f.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
