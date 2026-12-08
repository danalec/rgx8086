#!/usr/bin/env python3
"""Generate deterministic DOS 8.3 test fixtures for rgx8086."""

import os
import struct
import zipfile
import zlib

ROOT = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "fixtures",
)


def write_bytes(rel_path: str, data: bytes) -> None:
    path = os.path.join(ROOT, rel_path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def build_dbf() -> bytes:
    # dBase III+ table: 2 fields: NAME (C, 16), NOTE (C, 24)
    # Record length = 1 (deletion flag) + 16 + 24 = 41
    # Header length = 32 (main) + 2 * 32 (fields) + 1 (0x0D terminator) = 97
    num_records = 3
    header_len = 32 + 2 * 32 + 1
    record_len = 1 + 16 + 24

    header = bytearray(32)
    header[0] = 0x03  # dBase III+ without memo
    header[1] = 95    # year 1995
    header[2] = 7
    header[3] = 20
    struct.pack_into("<I", header, 4, num_records)
    struct.pack_into("<H", header, 8, header_len)
    struct.pack_into("<H", header, 10, record_len)

    def make_field(name: bytes, ftype: bytes, length: int) -> bytes:
        desc = bytearray(32)
        desc[0 : len(name)] = name
        desc[11] = ftype[0]
        desc[16] = length
        return bytes(desc)

    f1 = make_field(b"NAME", b"C", 16)
    f2 = make_field(b"NOTE", b"C", 24)

    def make_record(deleted: bool, name: bytes, note: bytes) -> bytes:
        flag = b"*" if deleted else b" "
        return flag + name.ljust(16, b" ")[:16] + note.ljust(24, b" ")[:24]

    r1 = make_record(False, b"ALICE", b"DBF_NEEDLE_ALPHA")
    r2 = make_record(True, b"GHOST", b"DELETED_SECRET")
    r3 = make_record(False, b"BOB", b"DBF_NEEDLE_BETA")

    return bytes(header) + f1 + f2 + b"\x0d" + r1 + r2 + r3 + b"\x1a"


def build_wordstar() -> bytes:
    # Classic WordStar encoding:
    # - Dot-command lines start with '.' and are ignored
    # - High bit (0x80) set on last character of words and soft CRs
    def ws_line(text: str) -> bytes:
        words = text.split(" ")
        out = bytearray()
        for idx, w in enumerate(words):
            if idx > 0:
                out.append(ord(" "))
            if not w:
                continue
            for ch in w[:-1]:
                out.append(ord(ch))
            out.append(ord(w[-1]) | 0x80)
        out.append(0x8D)  # soft/WordStar CR with high bit
        out.append(0x0A)
        return bytes(out)

    lines = [
        b".PA\r\n",
        b".HE HEADER_IGNORED\r\n",
        ws_line("Classic WordStar document for MS-DOS"),
        ws_line("Contains WORDSTAR_NEEDLE_86 inside text"),
    ]
    return b"".join(lines)


def build_wordperfect() -> bytes:
    """Build a deterministic WordPerfect 5.x document with header and control codes."""
    header_magic = b"\xffWPC"
    doc_offset = 32
    # product=1, file_type=10 (WP doc), major=0 (WP5), minor=1, encrypted=0, reserved=0
    hdr = bytearray(
        header_magic
        + struct.pack("<IBBBBHH", doc_offset, 1, 10, 0, 1, 0, 0)
    )
    # Pad header bytes [16..32] with a sentinel that must be skipped by doc_offset
    hdr.extend(b"WP_HEADER_SKIP\x00\x00")
    assert len(hdr) == doc_offset

    body = bytearray()
    body.extend(b"WordPerfect 5.1 document line\x0a")
    # Variable function code 0xD0: subfn=1, len=13, 13 bytes payload that must be skipped
    body.extend(b"\xd0\x01" + struct.pack("<H", 13) + b"WP5_FUNC_SKIP")
    # Extended character (0xC0 ch set 0xC0) + tab-code (0xC1 + 8B) + soft space (0x80)
    body.extend(b"WP5")
    body.extend(b"\xc0_\x00\xc0")
    body.extend(b"NEEDLE_ALPHA\x0a")
    body.extend(b"Col1\xc1" + b"\x00" * 8 + b"Col2\x80WP5\xa9DASH\x0c")
    return bytes(hdr) + bytes(body)


def build_lotus() -> bytes:
    """Build a deterministic Lotus 1-2-3 .WK1 spreadsheet with BOF, cells, and EOF."""
    out = bytearray()

    def rec(opcode: int, payload: bytes) -> None:
        out.extend(struct.pack("<HH", opcode, len(payload)))
        out.extend(payload)

    # BOF (0x0000), version 0x0406 (1-2-3 Release 2 .WK1)
    rec(0x0000, struct.pack("<H", 0x0406))
    # LABEL (0x000F): fmt=0xFF, col=0 (A), row=0 (1), alignment prefix '\''
    rec(0x000F, struct.pack("<BHH", 0xFF, 0, 0) + b"'Quarter Revenue\x00")
    # LABEL (0x000F): fmt=0xFF, col=1 (B), row=0 (1), alignment prefix '"'
    rec(0x000F, struct.pack("<BHH", 0xFF, 1, 0) + b'"LOTUS_LABEL_NEEDLE\x00')
    # INTEGER (0x000D): fmt=0xFF, col=1 (B), row=1 (2), value=1994
    rec(0x000D, struct.pack("<BHHh", 0xFF, 1, 1, 1994))
    # INTEGER (0x000D): fmt=0xFF, col=2 (C), row=1 (2), value=-42
    rec(0x000D, struct.pack("<BHHh", 0xFF, 2, 1, -42))
    # STRING (0x0033): fmt=0xFF, col=26 (AA), row=9 (10)
    rec(0x0033, struct.pack("<BHH", 0xFF, 26, 9) + b"LOTUS_AA10_CELL\x00")
    # EOF (0x0001)
    rec(0x0001, b"")
    # Post-EOF record that must not be read
    rec(0x000F, struct.pack("<BHH", 0xFF, 0, 99) + b"'LOTUS_AFTER_EOF\x00")
    return bytes(out)


def build_arj() -> bytes:
    out = bytearray()
    main_hdr = bytearray(30)
    main_hdr[0] = 30
    main_hdr[1] = 6
    main_hdr[2] = 1
    main_hdr[6] = 2
    out.extend(struct.pack("<HH", 0xEA60, len(main_hdr)))
    out.extend(main_hdr)
    out.extend(struct.pack("<I", zlib.crc32(main_hdr) & 0xFFFFFFFF))
    out.extend(struct.pack("<H", 0))

    payload = b"ARJ stored line\r\nARJ_NEEDLE_01\r\n"
    fh = bytearray(30)
    fh[0] = 30
    fh[1] = 6
    fh[2] = 1
    fh[5] = 0
    fh[6] = 0
    struct.pack_into("<III", fh, 12, len(payload), len(payload), zlib.crc32(payload) & 0xFFFFFFFF)
    fh.extend(b"ARJNOTE.TXT\x00\x00")
    out.extend(struct.pack("<HH", 0xEA60, len(fh)))
    out.extend(fh)
    out.extend(struct.pack("<I", zlib.crc32(fh) & 0xFFFFFFFF))
    out.extend(struct.pack("<H", 0))
    out.extend(payload)
    out.extend(struct.pack("<HH", 0xEA60, 0))
    return bytes(out)


def encode_lz5(data: bytes) -> bytes:
    """Minimal LZ5 encoder using 4 KB ring buffer matching decode_lz5."""
    ring = bytearray(b" " * 4096)
    rpos = 4096 - 18
    out = bytearray()
    i = 0
    while i < len(data):
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= len(data):
                break
            best_len = 0
            best_off = 0
            if i + 3 <= len(data):
                max_l = min(18, len(data) - i)
                # Search recent window in ring buffer
                for delta in range(1, min(i, 200) + 1):
                    cand = (rpos - delta) & 4095
                    ml = 0
                    while ml < max_l and ring[(cand + ml) & 4095] == data[i + ml]:
                        ml += 1
                    if ml >= 3 and ml > best_len:
                        best_len = ml
                        best_off = cand
            if best_len >= 3:
                out.append(best_off & 0xFF)
                out.append(((best_off >> 4) & 0xF0) | (best_len - 3))
                for _ in range(best_len):
                    ring[rpos] = data[i]
                    rpos = (rpos + 1) & 4095
                    i += 1
            else:
                flags |= 1 << bit
                c = data[i]
                out.append(c)
                ring[rpos] = c
                rpos = (rpos + 1) & 4095
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def build_lzh() -> bytes:
    def lzh_ent(method: bytes, name: bytes, comp: bytes, orig_len: int) -> bytes:
        hdr_size = 22 + len(name)
        body = bytearray(hdr_size)
        body[0] = hdr_size
        body[1] = 0
        body[2:7] = method
        struct.pack_into("<III", body, 7, len(comp), orig_len, 0)
        body[20] = 0
        body[21] = len(name)
        body[22 : 22 + len(name)] = name
        body[1] = sum(body[2:]) & 0xFF
        return bytes(body) + struct.pack("<H", 0) + comp

    m1 = b"Stored inside LZH\r\nLZH_STORE_NEEDLE\r\n"
    raw2 = b"LZ5 match block: LZH_LZ5_NEEDLE and again LZH_LZ5_NEEDLE\r\n"
    comp2 = encode_lz5(raw2)
    return (
        lzh_ent(b"-lh0-", b"LZH0.TXT", m1, len(m1))
        + lzh_ent(b"-lz5-", b"LZH5.TXT", comp2, len(raw2))
        + b"\x00"
    )


def build_arc() -> bytes:
    def arc_ent(method: int, name: bytes, comp: bytes, orig_len: int) -> bytes:
        hdr = bytearray(29)
        hdr[0] = 0x1A
        hdr[1] = method
        hdr[2 : 2 + min(len(name), 12)] = name[:12]
        struct.pack_into("<IHHH I", hdr, 15, len(comp), 0, 0, 0, orig_len)
        return bytes(hdr) + comp

    m1 = b"ARC stored member: ARC_STORE_NEEDLE\r\n"
    rle_raw = b"ARC_RLE_AAAAABBB\r\n"
    rle_comp = b"ARC_RLE_A\x90\x05B\x90\x03\r\n"
    return (
        arc_ent(2, b"ARCST.TXT", m1, len(m1))
        + arc_ent(3, b"ARCRLE.TXT", rle_comp, len(rle_raw))
        + b"\x1a\x00"
    )


def build_zoo() -> bytes:
    hdr = bytearray(42)
    banner = b"ZOO 2.10 Archive.\x1a"
    hdr[: len(banner)] = banner
    struct.pack_into("<III", hdr, 20, 0xFDC4A7DC, 42, (0 - 42) & 0xFFFFFFFF)

    def zoo_ent(
        pos: int, next_off: int, method: int, deleted: int, name: bytes, payload: bytes
    ) -> bytes:
        ent = bytearray(56)
        data_off = pos + 56
        struct.pack_into("<IBBII", ent, 0, 0xFDC4A7DC, 2, method, next_off, data_off)
        struct.pack_into("<II", ent, 20, len(payload), len(payload))
        ent[30] = deleted
        ent[38 : 38 + min(len(name), 12)] = name[:12]
        return bytes(ent) + payload

    p1 = b"Active ZOO file\r\nZOO_ACTIVE_NEEDLE\r\n"
    p2 = b"ZOO_DELETED_SKIP\r\n"
    off1 = 42
    off2 = off1 + 56 + len(p1)
    off_eof = off2 + 56 + len(p2)
    e1 = zoo_ent(off1, off2, 0, 0, b"ZOOACT.TXT", p1)
    e2 = zoo_ent(off2, off_eof, 0, 1, b"ZOODEL.TXT", p2)
    eof = bytearray(51)
    struct.pack_into("<II", eof, 0, 0xFDC4A7DC, 0)
    return bytes(hdr) + e1 + e2 + bytes(eof)


def build_cab() -> bytes:
    plain = b"Cabinet plain: CAB_NONE_NEEDLE\r\n"
    mszip_plain = (
        b"Repetitive filler for MSZIP cabinet.\r\n" * 6
        + b"Cabinet compressed: CAB_MSZIP_NEEDLE\r\n"
    )
    comp = zlib.compressobj(level=6, wbits=-15)
    mszip_deflate = comp.compress(mszip_plain) + comp.flush()
    mszip_blk = b"CK" + mszip_deflate

    cfdata0 = struct.pack("<IHH", 0, len(plain), len(plain)) + plain
    cfdata1 = struct.pack("<IHH", 0, len(mszip_blk), len(mszip_plain)) + mszip_blk

    files = bytearray()
    files.extend(struct.pack("<IIHHHH", len(plain), 0, 0, 0, 0, 0x20) + b"PLAIN.TXT\x00")
    files.extend(struct.pack("<IIHHHH", len(mszip_plain), 0, 1, 0, 0, 0x20) + b"MSZIP.TXT\x00")

    coff_files = 36 + 2 * 8
    data0_off = coff_files + len(files)
    data1_off = data0_off + len(cfdata0)
    total_size = data1_off + len(cfdata1)

    cfhdr = struct.pack("<IIIIII BB HHHH", 0x4643534D, 0, total_size, 0, coff_files, 0, 3, 1, 2, 2, 0, 1)
    # Append 2B iCabinet to reach 36B CFHEADER
    cfhdr += struct.pack("<H", 0)
    assert len(cfhdr) == 36
    cffld0 = struct.pack("<IHH", data0_off, 1, 0)
    cffld1 = struct.pack("<IHH", data1_off, 1, 1)
    return cfhdr + cffld0 + cffld1 + bytes(files) + cfdata0 + cfdata1


def build_msword_dos() -> bytes:
    body = b"Microsoft Word for DOS 5.0\r\nToken: WORDDOS_NEEDLE_1\r\n"
    fc_mac = 128 + len(body)
    hdr = bytearray(128)
    hdr[0:4] = b"\x31\xbe\x00\x00"
    struct.pack_into("<I", hdr, 14, fc_mac)
    return bytes(hdr) + body + b"WORDDOS_TAIL_SKIP\x00"


def build_norton_guide() -> bytes:
    hdr = bytearray(378)
    hdr[0:2] = b"NG"
    title = b"DOS Interrupt Guide"
    hdr[8 : 8 + len(title)] = title

    raw_text = b"INT 21h Service\x00\xff\x04Text: ^A0FNG_NEEDLE_INT21\x00"
    enc_text = bytes(b ^ 0x1A for b in raw_text)
    sub = struct.pack("<HH", 2, 0) + b"\x00" * 18
    rec1 = struct.pack("<HH", 1, len(enc_text)) + sub + enc_text
    rec_eof = struct.pack("<HH", 5, 0)
    return bytes(hdr) + rec1 + rec_eof


def build_ansi() -> bytes:
    body = b"\x1b[31;1mANSI\x1b[5CNEEDLE_ART\x1b[0m\r\n\x1a"
    sauce = bytearray(128)
    sauce[0:7] = b"SAUCE00"
    sauce[7 : 7 + 12] = b"Retro Banner"
    sauce[42 : 42 + 7] = b"danalec"
    sauce[62 : 62 + 3] = b"RGX"
    return body + bytes(sauce)


def build_winhelp() -> bytes:
    def fhdr(payload: bytes) -> bytes:
        return struct.pack("<iiB", len(payload) + 9, len(payload), 4) + payload

    # Build |SYSTEM (flags=4 -> Zeck 4KB)
    sys_hdr = struct.pack("<HHH I H", 0x036C, 21, 1, 0, 4)
    t_bytes = b"WinHelp Demo\x00"
    sys_body = sys_hdr + struct.pack("<HH", 1, len(t_bytes)) + t_bytes
    sys_file = fhdr(sys_body)

    # Build |TOPIC (1 TOPICLINK inside 1 Zeck-encoded block)
    txt = b"WinHelp body: WINHELP_ZECK_NEEDLE\x00"
    link_bsize = 21 + len(txt)
    link = struct.pack("<iiiii B", link_bsize, len(txt), -1, -1, 21, 0x20) + txt
    # Encode Zeck with flag bytes 0x00 (all literal chunks)
    zeck = bytearray()
    for off in range(0, len(link), 8):
        zeck.append(0x00)
        zeck.extend(link[off : off + 8])
    topic_blk = struct.pack("<iii", -1, 12, -1) + bytes(zeck)
    topic_file = fhdr(topic_blk)

    # Build B+ tree directory (page_size=1024, nlevels=1)
    dir_start = 16
    sys_off = dir_start + 9 + 38 + 1024
    topic_off = sys_off + len(sys_file)

    page = bytearray(1024)
    p = 8
    for key, off in [(b"|SYSTEM\x00", sys_off), (b"|TOPIC\x00", topic_off)]:
        page[p : p + len(key)] = key
        p += len(key)
        struct.pack_into("<I", page, p, off)
        p += 4
    struct.pack_into("<Hhhh", page, 0, 0, 2, -1, -1)

    bt_hdr = struct.pack("<HHH16sHHHHHHI", 0x293B, 0, 1024, b"", 0, 0, 0, 0xFFFF, 1, 1, 2)
    assert len(bt_hdr) == 38
    dir_file = fhdr(bt_hdr + bytes(page))
    total_size = topic_off + len(topic_file)
    hlp_hdr = struct.pack("<IIII", 0x00035F3F, dir_start, 0xFFFFFFFF, total_size)
    return hlp_hdr + dir_file + sys_file + topic_file


def build_wq1() -> bytes:
    out = bytearray()

    def rec(op: int, pay: bytes) -> None:
        out.extend(struct.pack("<HH", op, len(pay)))
        out.extend(pay)

    rec(0x0000, struct.pack("<H", 0x5120))
    rec(0x000F, struct.pack("<BHH", 0xFF, 0, 0) + b"'Quattro Budget\x00")
    rec(0x000D, struct.pack("<BHHh", 0xFF, 1, 1, 2026))
    rec(0x0033, struct.pack("<BHH", 0xFF, 2, 2) + b"QPRO_NEEDLE_99\x00")
    rec(0x0001, b"")
    return bytes(out)


def build_dbt() -> bytes:
    b0 = bytearray(512)
    struct.pack_into("<I", b0, 0, 2)
    b1 = bytearray(512)
    msg = b"DBT_MEMO_NEEDLE\x1a\x1aDBT_AFTER_EOF_SKIP"
    b1[: len(msg)] = msg
    return bytes(b0) + bytes(b1)


def build_fpt() -> bytes:
    hdr = bytearray(512)
    struct.pack_into(">IHH", hdr, 0, 10, 0, 64)  # next_free=10, blk_size=64 at offset 6..8
    blk = bytearray(64)
    msg = b"FPT_MEMO_NEEDLE"
    struct.pack_into(">II", blk, 0, 1, len(msg))
    blk[8 : 8 + len(msg)] = msg
    return bytes(hdr) + bytes(blk)


def build_qwk() -> bytes:
    import io

    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as zf:
        zf.writestr("CONTROL.DAT", b"Retro BBS\r\nBBS_CONTROL_TOKEN\r\n")
        b0 = b"Produced by Qmail...".ljust(128, b" ")
        hdr = bytearray(b" " * 128)
        hdr[21:24] = b"ALL"
        hdr[46:51] = b"SYSOP"
        hdr[71:79] = b"QWK Test"
        hdr[116:122] = b"2     "
        body = b"Hello\xe3QWK_MSG_NEEDLE\xe3".ljust(128, b" ")
        zf.writestr("MESSAGES.DAT", b0 + bytes(hdr) + body)
    return buf.getvalue()


def build_pkt() -> bytes:
    hdr = bytearray(58)
    struct.pack_into("<H", hdr, 18, 2)
    msg = (
        struct.pack("<H", 2)
        + b"\x00" * 12
        + b"08 Dec 26\x00Bob\x00Alice\x00Fido Subj\x00Line1\rFIDO_PKT_NEEDLE\r\x00"
    )
    return bytes(hdr) + msg + b"\x00\x00"


def build_msg() -> bytes:
    hdr = bytearray(190)
    hdr[0:5] = b"Sysop"
    hdr[36:40] = b"User"
    hdr[72:82] = b"Stored Msg"
    return bytes(hdr) + b"Msg line\rFIDO_MSG_NEEDLE\r\x00"


def build_fat12_img() -> bytes:
    # 64 sectors * 512 bytes = 32 KB FAT12 floppy image
    # Sector 0: boot, Sec 1: FAT1, Sec 2: FAT2, Sec 3: Root (16 ents), Sec 4+: Data
    img = bytearray(64 * 512)
    boot = bytearray(512)
    boot[0:3] = b"\xeb\x3c\x90"
    boot[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBHHBHHH", boot, 11, 512, 1, 1, 2, 16, 64, 0xF0, 1, 8, 1)
    boot[54:62] = b"FAT12   "
    boot[510:512] = b"\x55\xaa"
    img[0:512] = boot

    def put_fat12(clus: int, val: int) -> None:
        for foff in (512, 1024):
            off = foff + clus + (clus // 2)
            cur = struct.unpack_from("<H", img, off)[0]
            if clus & 1:
                cur = (cur & 0x000F) | ((val & 0x0FFF) << 4)
            else:
                cur = (cur & 0xF000) | (val & 0x0FFF)
            struct.pack_into("<H", img, off, cur)

    put_fat12(0, 0xFF0)
    put_fat12(1, 0xFFF)
    put_fat12(2, 0xFFF)  # README.TXT
    put_fat12(3, 0xFFF)  # DOCS dir
    put_fat12(4, 0xFFF)  # INSIDE.TXT
    put_fat12(5, 0xFFF)  # NOTE.RTF

    def dir_ent(name8: bytes, ext3: bytes, attr: int, clus: int, size: int) -> bytes:
        e = bytearray(32)
        e[0:8] = name8.ljust(8, b" ")
        e[8:11] = ext3.ljust(3, b" ")
        e[11] = attr
        struct.pack_into("<HI", e, 26, clus, size)
        return bytes(e)

    readme = b"Root file: FAT12_ROOT_NEEDLE\r\n"
    inside = b"Subdir file: FAT12_SUBDIR_NEEDLE\r\n"
    rtf = b"{\\rtf1\\ansi Inside image: FAT12_NESTED_RTF\\par}"

    # Root directory (sector 3 = offset 1536)
    img[1536 : 1536 + 32] = dir_ent(b"README", b"TXT", 0x20, 2, len(readme))
    img[1536 + 32 : 1536 + 64] = dir_ent(b"DOCS", b"", 0x10, 3, 0)

    # Data sectors start at sector 4 = offset 2048
    img[2048 : 2048 + len(readme)] = readme  # cluster 2
    img[2560 : 2560 + 32] = dir_ent(b"INSIDE", b"TXT", 0x20, 4, len(inside))  # cluster 3
    img[2560 + 32 : 2560 + 64] = dir_ent(b"NOTE", b"RTF", 0x20, 5, len(rtf))
    img[3072 : 3072 + len(inside)] = inside  # cluster 4
    img[3584 : 3584 + len(rtf)] = rtf  # cluster 5
    return bytes(img)


def build_ne_dll() -> bytes:
    buf = bytearray(256)
    buf[0:2] = b"MZ"
    struct.pack_into("<H", buf, 24, 0x40)
    struct.pack_into("<I", buf, 60, 0x40)
    # NE header at 0x40 (64 bytes, 0x40..0x80)
    buf[0x40:0x42] = b"NE"
    # Resident table at +0x40 -> 0x80, modtab at +0x60 -> 0xA0
    struct.pack_into("<HH", buf, 0x40 + 38, 0x40, 0x60)
    # Non-resident table absolute at 0xA4
    struct.pack_into("<I", buf, 0x40 + 44, 0xA4)

    # Resident Name Table at 0x80: DEMO16 + EXPORT_FN
    p = 0x80
    for s in (b"DEMO16", b"EXPORT_FN"):
        buf[p] = len(s)
        buf[p + 1 : p + 1 + len(s)] = s
        p += 1 + len(s) + 2
    buf[p] = 0

    # Non-Resident Name Table at 0xA4
    desc = b"Demo 16-bit Module"
    buf[0xA4] = len(desc)
    buf[0xA5 : 0xA5 + len(desc)] = desc

    # Embedded string tail
    extra = b"\x00NE_EMBEDDED_STRING\x00"
    buf[0xC0 : 0xC0 + len(extra)] = extra
    return bytes(buf)


def main() -> None:
    write_bytes(
        "HELLO.TXT",
        (
            b"Hello from MS-DOS\r\n"
            b"HELLO uppercase line\r\n"
            b"hello lowercase line\r\n"
            b"\r\n"
            b"Order item-42 processed\r\n"
            b"Warning: error 503 on drive A\r\n"
            b"A cat sat on the mat\r\n"
            b"A catalog of bobcat parts\r\n"
            b"Good dog stays loyal\r\n"
        ),
    )

    write_bytes(
        os.path.join("SUBDIR", "NESTED.TXT"),
        b"Nested directory entry\r\nFound DEEP_NEEDLE_8086 here\r\n",
    )

    write_bytes(
        "BINARY.DAT",
        b"\x4d\x5a\x00\x00\x01\x02\x00\x00PAYLOAD_HDR\x00HIDDEN_IN_BIN\x00\r\n",
    )

    write_bytes(
        "SAMPLE.RTF",
        (
            b"{\\rtf1\\ansi{\\fonttbl{\\f0 Courier;}}"
            b"{\\colortbl;\\red0\\green0\\blue0;}"
            b"Hello RTF world\\par "
            b"Secret token: RTF_NEEDLE_99\\par "
            b"Hex: \\'41\\'42\\'43\\par}"
        ),
    )

    write_bytes("SAMPLE.DBF", build_dbf())
    write_bytes("SAMPLE.WS", build_wordstar())
    write_bytes("SAMPLE.WPD", build_wordperfect())
    write_bytes("SAMPLE.WK1", build_lotus())
    write_bytes("SAMPLE.ARJ", build_arj())
    write_bytes("SAMPLE.LZH", build_lzh())
    write_bytes("SAMPLE.ARC", build_arc())
    write_bytes("SAMPLE.ZOO", build_zoo())
    write_bytes("SAMPLE.CAB", build_cab())
    write_bytes("SAMPLE.DOC", build_msword_dos())
    write_bytes("SAMPLE.NG", build_norton_guide())
    write_bytes("SAMPLE.ANS", build_ansi())
    write_bytes("SAMPLE.HLP", build_winhelp())
    write_bytes("SAMPLE.WQ1", build_wq1())
    write_bytes("SAMPLE.SLK", b'ID;PXL\r\nC;Y1;X1;K"SYLK_NEEDLE_A1"\r\nC;Y2;X2;K4096\r\nE\r\n')
    write_bytes(
        "SAMPLE.DIF",
        b'TABLE\r\n0,1\r\n"TEST"\r\nDATA\r\n0,0\r\n""\r\n-1,0\r\nBOT\r\n1,0\r\n"DIF_NEEDLE_R1C1"\r\n0,777\r\nV\r\n-1,0\r\nEOD\r\n',
    )
    write_bytes("SAMPLE.DBT", build_dbt())
    write_bytes("SAMPLE.FPT", build_fpt())
    write_bytes("SAMPLE.QWK", build_qwk())
    write_bytes("SAMPLE.PKT", build_pkt())
    write_bytes("SAMPLE.MSG", build_msg())
    write_bytes("SAMPLE.MBX", b"First mail: MBX_MSG_ONE\r\n\x1aSecond mail: MBX_MSG_TWO\r\n")
    write_bytes("SAMPLE.IMG", build_fat12_img())
    write_bytes("SAMPLE.DLL", build_ne_dll())

    zip_path = os.path.join(ROOT, "SAMPLE.ZIP")
    with zipfile.ZipFile(zip_path, "w") as zf:
        info_store = zipfile.ZipInfo("STORED.TXT", date_time=(1995, 7, 20, 12, 0, 0))
        info_store.compress_type = zipfile.ZIP_STORED
        zf.writestr(info_store, b"First line in store\r\nZIP_STORE_NEEDLE_1\r\n")

        deflate_body = (
            b"Repetitive filler line for DEFLATE compression window testing.\r\n" * 64
            + b"Target inside compressed stream: ZIP_DEFLATE_NEEDLE_2\r\n"
            + b"Trailing repetitive line for DEFLATE compression.\r\n" * 16
        )
        info_deflate = zipfile.ZipInfo("DEFLATE.TXT", date_time=(1995, 7, 20, 12, 0, 0))
        info_deflate.compress_type = zipfile.ZIP_DEFLATED
        zf.writestr(info_deflate, deflate_body)


if __name__ == "__main__":
    main()
