// SPDX-License-Identifier: Apache-2.0

//! Spreadsheet & database adapters: DBF, DBT, FPT, Lotus 1-2-3, Quattro Pro, SYLK, DIF.

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;

use super::{be16, be32, push_cell_ref, rd16, rd32};

pub fn is_dbf_version(v: u8) -> bool {
    matches!(v, 0x03 | 0x83 | 0x04 | 0x8B | 0x8E | 0xF5)
}

pub fn extract_dbf(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 33 || !is_dbf_version(raw[0]) {
        return None;
    }
    let num_records = rd32(&raw[4..8]) as usize;
    let header_len = rd16(&raw[8..10]) as usize;
    let record_len = rd16(&raw[10..12]) as usize;
    if header_len < 33 || header_len > raw.len() || record_len < 2 {
        return None;
    }

    let mut fields = Vec::new();
    let mut pos = 32usize;
    while pos + 32 <= header_len && raw[pos] != 0x0D {
        fields.push(raw[pos + 16] as usize);
        pos += 32;
    }
    if fields.is_empty() {
        return None;
    }

    let mut out = Vec::with_capacity(num_records.saturating_mul(record_len));
    let mut rec_off = header_len;
    for _ in 0..num_records {
        if rec_off + record_len > raw.len() {
            break;
        }
        let rec = &raw[rec_off..rec_off + record_len];
        rec_off += record_len;
        if rec[0] == b'*' {
            continue;
        }
        let mut off = 1usize;
        for (fi, &flen) in fields.iter().enumerate() {
            if off + flen > record_len {
                break;
            }
            let mut end = off + flen;
            while end > off && (rec[end - 1] == b' ' || rec[end - 1] == 0) {
                end -= 1;
            }
            if fi > 0 {
                out.extend_from_slice(b" | ");
            }
            out.extend_from_slice(&rec[off..end]);
            off += flen;
        }
        out.push(b'\n');
    }
    Some(out)
}

fn is_lotus_align_prefix(b: u8) -> bool {
    matches!(b, b'\'' | b'"' | b'^' | b'\\' | b'|')
}

fn is_lotus_or_qpro_version(ver: u16) -> bool {
    matches!(
        ver,
        0x0404 | 0x0405 | 0x0406 | 0x1000 | 0x5120 | 0x5121 | 0x0001 | 0x0002 | 0x1002
    )
}

pub fn looks_like_lotus(raw: &[u8]) -> bool {
    raw.len() >= 6
        && rd16(&raw[0..2]) == 0x0000
        && (2..=64).contains(&(rd16(&raw[2..4]) as usize))
        && is_lotus_or_qpro_version(rd16(&raw[4..6]))
}

pub fn extract_lotus(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 6 {
        return None;
    }
    let bof_op = rd16(&raw[0..2]);
    let bof_len = rd16(&raw[2..4]) as usize;
    if bof_op != 0x0000 || !(2..=64).contains(&bof_len) || 4 + bof_len > raw.len() {
        return None;
    }
    let ver = rd16(&raw[4..6]);
    if !is_lotus_or_qpro_version(ver) {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len() / 2);
    let mut pos = 4 + bof_len;
    while pos + 4 <= raw.len() {
        let opcode = rd16(&raw[pos..pos + 2]);
        let rec_len = rd16(&raw[pos + 2..pos + 4]) as usize;
        pos += 4;
        if opcode == 0x0001 {
            break;
        }
        if pos + rec_len > raw.len() {
            break;
        }
        let rec = &raw[pos..pos + rec_len];
        pos += rec_len;

        match opcode {
            0x000F | 0x0033 if rec.len() > 5 => {
                let col = rd16(&rec[1..3]);
                let row = rd16(&rec[3..5]);
                let mut p = 5usize;
                if opcode == 0x000F && p < rec.len() && is_lotus_align_prefix(rec[p]) {
                    p += 1;
                }
                let mut end = p;
                while end < rec.len() && rec[end] != 0 {
                    end += 1;
                }
                if end > p {
                    push_cell_ref(&mut out, col, row);
                    out.extend_from_slice(b": ");
                    out.extend_from_slice(&rec[p..end]);
                    out.push(b'\n');
                }
            }
            0x000D if rec.len() == 7 => {
                let col = rd16(&rec[1..3]);
                let row = rd16(&rec[3..5]);
                let val = i16::from_le_bytes([rec[5], rec[6]]);
                push_cell_ref(&mut out, col, row);
                out.extend_from_slice(format!(": {}\n", val).as_bytes());
            }
            0x0016 if rec.len() > 4 => {
                let col = rec[0] as u16;
                let row = rd16(&rec[2..4]);
                let mut p = 4usize;
                if p < rec.len() && is_lotus_align_prefix(rec[p]) {
                    p += 1;
                }
                let mut end = p;
                while end < rec.len() && rec[end] != 0 {
                    end += 1;
                }
                if end > p {
                    push_cell_ref(&mut out, col, row);
                    out.extend_from_slice(b": ");
                    out.extend_from_slice(&rec[p..end]);
                    out.push(b'\n');
                }
            }
            0x00C9 if rec.len() > 6 => {
                let col = rec[0] as u16;
                let row = rd16(&rec[2..4]);
                let mut p = 6usize;
                if p < rec.len() && is_lotus_align_prefix(rec[p]) {
                    p += 1;
                }
                let mut end = p;
                while end < rec.len() && rec[end] != 0 {
                    end += 1;
                }
                if end > p {
                    push_cell_ref(&mut out, col, row);
                    out.extend_from_slice(b": ");
                    out.extend_from_slice(&rec[p..end]);
                    out.push(b'\n');
                }
            }
            _ => {}
        }
    }

    Some(out)
}

fn read_line_slice<'a>(raw: &'a [u8], pos: &mut usize) -> Option<&'a [u8]> {
    if *pos >= raw.len() {
        return None;
    }
    let start = *pos;
    while *pos < raw.len() && raw[*pos] != b'\n' {
        *pos += 1;
    }
    let mut end = *pos;
    if *pos < raw.len() && raw[*pos] == b'\n' {
        *pos += 1;
    }
    if end > start && raw[end - 1] == b'\r' {
        end -= 1;
    }
    Some(&raw[start..end])
}

fn parse_u16_bytes(b: &[u8]) -> u16 {
    let mut v = 0u32;
    for &c in b {
        if !c.is_ascii_digit() {
            break;
        }
        v = v * 10 + (c - b'0') as u32;
    }
    v as u16
}

pub fn extract_sylk(raw: &[u8]) -> Option<Vec<u8>> {
    let mut pos = 0usize;
    let first = read_line_slice(raw, &mut pos)?;
    if !first.starts_with(b"ID;") {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len());
    let mut cur_row: u16 = 1;
    let mut cur_col: u16 = 1;

    while let Some(line) = read_line_slice(raw, &mut pos) {
        if line == b"E" || line.starts_with(b"E;") {
            break;
        }
        if line.starts_with(b"C;") {
            let mut p = 2usize;
            let mut has_k = false;
            let mut val = Vec::new();
            while p < line.len() {
                let start = p;
                let mut in_q = false;
                while p < line.len() {
                    let ch = line[p];
                    if ch == b'"' {
                        in_q = !in_q;
                        p += 1;
                    } else if ch == b';' && !in_q {
                        if p + 1 < line.len() && line[p + 1] == b';' {
                            p += 2;
                        } else {
                            break;
                        }
                    } else {
                        p += 1;
                    }
                }
                let field = &line[start..p];
                if field.len() > 1 {
                    match field[0] {
                        b'Y' => {
                            let y = parse_u16_bytes(&field[1..]);
                            if y > 0 {
                                cur_row = y;
                            }
                        }
                        b'X' => {
                            let x = parse_u16_bytes(&field[1..]);
                            if x > 0 {
                                cur_col = x;
                            }
                        }
                        b'K' => {
                            has_k = true;
                            val.clear();
                            let mut ks = 1usize;
                            let mut ke = field.len();
                            if ke - ks >= 2 && field[ks] == b'"' && field[ke - 1] == b'"' {
                                ks += 1;
                                ke -= 1;
                            }
                            let mut j = ks;
                            while j < ke {
                                if field[j] == b';' && j + 1 < ke && field[j + 1] == b';' {
                                    j += 1;
                                }
                                val.push(field[j]);
                                j += 1;
                            }
                        }
                        _ => {}
                    }
                }
                if p < line.len() && line[p] == b';' {
                    p += 1;
                }
            }
            if has_k && !val.is_empty() {
                push_cell_ref(&mut out, cur_col.saturating_sub(1), cur_row.saturating_sub(1));
                out.extend_from_slice(b": ");
                out.extend_from_slice(&val);
                out.push(b'\n');
            }
        }
    }

    Some(out)
}

pub fn extract_dif(raw: &[u8]) -> Option<Vec<u8>> {
    let mut pos = 0usize;
    let first = read_line_slice(raw, &mut pos)?;
    if first != b"TABLE" {
        return None;
    }
    read_line_slice(raw, &mut pos)?;
    read_line_slice(raw, &mut pos)?;

    let mut in_data = false;
    while let Some(topic) = read_line_slice(raw, &mut pos) {
        if read_line_slice(raw, &mut pos).is_none() || read_line_slice(raw, &mut pos).is_none() {
            return None;
        }
        if topic == b"DATA" {
            in_data = true;
            break;
        }
    }
    if !in_data {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len());
    let mut row: u16 = 0;
    let mut col: u16 = 0;
    let mut first_bot = true;

    while let Some(l1) = read_line_slice(raw, &mut pos) {
        let l2 = match read_line_slice(raw, &mut pos) {
            Some(l) => l,
            None => break,
        };
        let comma = match l1.iter().position(|&b| b == b',') {
            Some(idx) => idx,
            None => break,
        };
        let t_bytes = &l1[..comma];
        let num_bytes = &l1[comma + 1..];

        if t_bytes == b"-1" {
            if l2 == b"BOT" {
                if !first_bot {
                    row += 1;
                }
                first_bot = false;
                col = 0;
            } else if l2 == b"EOD" {
                break;
            }
        } else if t_bytes == b"0" {
            if !num_bytes.is_empty() {
                push_cell_ref(&mut out, col, row);
                out.extend_from_slice(b": ");
                out.extend_from_slice(num_bytes);
                out.push(b'\n');
            }
            col += 1;
        } else if t_bytes == b"1" {
            let mut s = 0usize;
            let mut e = l2.len();
            if e >= 2 && l2[0] == b'"' && l2[e - 1] == b'"' {
                s = 1;
                e -= 1;
            }
            let mut sbuf = Vec::with_capacity(e - s);
            let mut j = s;
            while j < e {
                if l2[j] == b'"' && j + 1 < e && l2[j + 1] == b'"' {
                    j += 1;
                }
                sbuf.push(l2[j]);
                j += 1;
            }
            if !sbuf.is_empty() {
                push_cell_ref(&mut out, col, row);
                out.extend_from_slice(b": ");
                out.extend_from_slice(&sbuf);
                out.push(b'\n');
            }
            col += 1;
        }
    }

    Some(out)
}

pub fn extract_dbt(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 512 {
        return None;
    }
    let next_free = rd32(&raw[0..4]) as usize;
    if next_free < 1 {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len());
    for blk in 1..next_free {
        let off = blk * 512;
        if off >= raw.len() {
            break;
        }
        let end_blk = (off + 512).min(raw.len());
        let b = &raw[off..end_blk];
        let (start, end) = if b.len() >= 8 && &b[..4] == b"\xFF\xFF\x08\x00" {
            let mlen = rd32(&b[4..8]) as usize;
            (8usize, (8 + mlen).min(b.len()))
        } else {
            let stop = b.iter().position(|&c| c == 0x1A || c == 0x00).unwrap_or(b.len());
            (0usize, stop)
        };
        let slice = &b[start..end];
        if slice.iter().any(|&c| c != 0 && c != 0x1A) {
            out.extend_from_slice(format!("MEMO#{}: ", blk).as_bytes());
            let mut last_cr = false;
            for &c in slice {
                if c == b'\n' && last_cr {
                    last_cr = false;
                    continue;
                }
                last_cr = c == b'\r';
                if c == b'\r' || c == b'\n' {
                    out.push(b'\n');
                } else if c == 0x8D {
                    out.push(b' ');
                } else {
                    out.push(c);
                }
            }
            out.push(b'\n');
        }
    }
    Some(out)
}

pub fn extract_fpt(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 512 {
        return None;
    }
    let next_free = be32(&raw[0..4]);
    let mut blk_size = be16(&raw[6..8]) as usize;
    if blk_size == 0 {
        blk_size = 512;
    }
    if next_free == 0 || !(32..=4096).contains(&blk_size) {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len());
    let mut off = blk_size.max(512);
    while off + 8 <= raw.len() {
        let memo_type = be32(&raw[off..off + 4]);
        let memo_len = be32(&raw[off + 4..off + 8]) as usize;
        let blk_idx = off / blk_size;
        if memo_type == 1 && memo_len > 0 && off + 8 + memo_len <= raw.len() {
            let prefix = format!("MEMO#{}: ", blk_idx);
            out.extend_from_slice(prefix.as_bytes());
            let mut last_cr = false;
            for &c in &raw[off + 8..off + 8 + memo_len] {
                if c == b'\n' && last_cr {
                    last_cr = false;
                    continue;
                }
                last_cr = c == b'\r';
                out.push(if c == b'\r' { b'\n' } else { c });
            }
            out.push(b'\n');
        }
        let step = (8usize.saturating_add(memo_len).saturating_add(blk_size - 1) / blk_size) * blk_size;
        if step == 0 {
            break;
        }
        off = match off.checked_add(step) {
            Some(n) => n,
            None => break,
        };
    }
    let _ = String::new();
    Some(out)
}
