#!/usr/bin/env python3
"""Generate deterministic DOS 8.3 benchmark corpus under bench/data/."""

import os
import struct
import zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")


def write_bytes(rel_path: str, data: bytes) -> None:
    path = os.path.join(ROOT, rel_path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def build_bigtext() -> bytes:
    lines = []
    total_lines = 2000
    for i in range(total_lines):
        if i in (200, 950, 1850):
            lines.append(f"2026-01-01 12:00:{i%60:02d} INFO marker NEEDLE_RARE_9999 seq={i}\r\n".encode())
        elif i % 10 == 0:
            lines.append(f"2026-01-01 12:01:{i%60:02d} WARNING subsystem disk queue depth={i%32}\r\n".encode())
        elif i % 333 == 1:
            tag = "FATAL_ERR" if (i % 2 == 0) else "CRITICAL_99"
            lines.append(f"2026-01-01 12:02:{i%60:02d} {tag} controller reset event={i}\r\n".encode())
        elif i % 166 == 2:
            code = 404 if (i % 2 == 0) else 503
            lines.append(f"2026-01-01 12:03:{i%60:02d} NET err_{code}_timeout retry=3 seq={i}\r\n".encode())
        else:
            lines.append(f"2026-01-01 12:04:{i%60:02d} TRACE normal log payload line_index={i} status=ok\r\n".encode())
    return b"".join(lines)


def build_bigzip() -> bytes:
    path = os.path.join(ROOT, "BIGZIP.ZIP")
    os.makedirs(ROOT, exist_ok=True)
    lines = []
    for i in range(4000):
        if i in (250, 1750, 3550):
            lines.append(f"Archive log entry {i}: ZIP_BENCH_NEEDLE found here\r\n".encode())
        else:
            lines.append(f"Archive log entry {i}: routine heartbeat status=nominal\r\n".encode())
    payload = b"".join(lines)

    with zipfile.ZipFile(path, "w") as zf:
        zi0 = zipfile.ZipInfo("INDEX.TXT", date_time=(1995, 7, 20, 12, 0, 0))
        zi0.compress_type = zipfile.ZIP_STORED
        zf.writestr(zi0, b"Index header\r\nZIP_BENCH_NEEDLE in stored index\r\n")

        zi1 = zipfile.ZipInfo("LOGS.TXT", date_time=(1995, 7, 20, 12, 0, 0))
        zi1.compress_type = zipfile.ZIP_DEFLATED
        zf.writestr(zi1, payload)
    return payload


def build_bigrtf() -> bytes:
    parts = [b"{\\rtf1\\ansi{\\fonttbl{\\f0 Courier New;}{\\f1 Times;}}"]
    for i in range(2000):
        if i % 500 == 125:
            parts.append(f"Paragraph {i}: token RTF_BENCH_NEEDLE appears here.\\par ".encode())
        else:
            parts.append(f"Paragraph {i}: standard rich text filler sentence for throughput.\\par ".encode())
    parts.append(b"}")
    return b"".join(parts)


def build_bigdbf() -> bytes:
    num_records = 2000
    header_len = 32 + 2 * 32 + 1
    record_len = 1 + 16 + 48

    header = bytearray(32)
    header[0] = 0x03
    header[1] = 95
    header[2] = 7
    header[3] = 20
    struct.pack_into("<I", header, 4, num_records)
    struct.pack_into("<H", header, 8, header_len)
    struct.pack_into("<H", header, 10, record_len)

    def make_field(name: bytes, ftype: bytes, length: int) -> bytes:
        d = bytearray(32)
        d[: len(name)] = name
        d[11] = ftype[0]
        d[16] = length
        return bytes(d)

    out = bytearray(header + make_field(b"CODE", b"C", 16) + make_field(b"DESC", b"C", 48) + b"\x0d")
    for i in range(num_records):
        deleted = (i % 10) == 0
        flag = b"*" if deleted else b" "
        code = f"REC_{i:05d}".encode().ljust(16, b" ")
        if i in (101, 503, 1205, 1807):
            desc = b"Active row containing DBF_BENCH_NEEDLE".ljust(48, b" ")
        else:
            desc = f"Ordinary database record number {i}".encode().ljust(48, b" ")
        out.extend(flag + code + desc)
    out.append(0x1A)
    return bytes(out)


def build_tree() -> None:
    for d in range(1, 5):
        for f in range(1, 17):
            lines = []
            for ln in range(64):
                if d in (2, 4) and f == 5 and ln == 30:
                    lines.append(f"Dir {d} file {f} line {ln}: TREE_NEEDLE match\r\n".encode())
                else:
                    lines.append(f"Dir {d} file {f} line {ln}: regular tree filler text\r\n".encode())
            write_bytes(os.path.join("TREE", f"D{d}", f"FILE{f:02d}.TXT"), b"".join(lines))


def main() -> None:
    write_bytes("BIGTEXT.TXT", build_bigtext())
    build_bigzip()
    write_bytes("BIGRTF.RTF", build_bigrtf())
    write_bytes("BIGDBF.DBF", build_bigdbf())
    build_tree()
    print("Generated benchmark corpus in bench/data/")


if __name__ == "__main__":
    main()
