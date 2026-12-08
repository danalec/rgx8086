// SPDX-License-Identifier: Apache-2.0

//! BBS & Mail adapters: QWK (.QWK / MESSAGES.DAT), FidoNet (.PKT / .MSG), Mailbox (.MBX).

use alloc::format;
use alloc::vec::Vec;
use rgx_core::zip::ZipReader;

use super::{has_basename, rd16, search_slice_auto, trim_ascii_field, MAX_ADAPTER_FILE_BYTES};
use crate::search::{CompiledSearcher, RgxOpts};

fn parse_ascii_usize(b: &[u8]) -> usize {
    let mut v = 0usize;
    for &c in b {
        if c.is_ascii_digit() {
            v = v.saturating_mul(10).saturating_add((c - b'0') as usize);
        }
    }
    v
}

pub fn extract_qwk_dat(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 128 {
        return None;
    }
    let mut out = Vec::with_capacity(raw.len());
    let mut blk_idx = 0usize;
    let mut body_left = 0usize;

    while (blk_idx + 1) * 128 <= raw.len() {
        let blk = &raw[blk_idx * 128..(blk_idx + 1) * 128];
        let cur = blk_idx;
        blk_idx += 1;
        if cur == 0 {
            continue;
        }
        if body_left == 0 {
            let to = trim_ascii_field(&blk[21..46]);
            let from = trim_ascii_field(&blk[46..71]);
            let subj = trim_ascii_field(&blk[71..96]);
            let total_blks = parse_ascii_usize(&blk[116..122]);
            out.extend_from_slice(b"From: ");
            out.extend_from_slice(&from);
            out.extend_from_slice(b" | To: ");
            out.extend_from_slice(&to);
            out.extend_from_slice(b" | Subject: ");
            out.extend_from_slice(&subj);
            out.push(b'\n');
            body_left = total_blks.saturating_sub(1);
        } else {
            let mut end = 128usize;
            if body_left == 1 {
                while end > 0 && (blk[end - 1] == b' ' || blk[end - 1] == 0) {
                    end -= 1;
                }
            }
            for &b in &blk[..end] {
                if b == 0xE3 || b == b'\r' {
                    out.push(b'\n');
                } else if b == b'\n' || b == b'\t' || (0x20..=0x7E).contains(&b) {
                    out.push(b);
                } else {
                    out.push(b' ');
                }
            }
            if body_left == 1 && (end == 0 || !matches!(blk[end - 1], 0xE3 | b'\r' | b'\n')) {
                out.push(b'\n');
            }
            body_left -= 1;
        }
    }
    Some(out)
}

pub fn search_qwk_zip(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    let reader = ZipReader::with_limit(raw, MAX_ADAPTER_FILE_BYTES as u64).ok()?;
    let entries: Vec<_> = reader.list().to_vec();
    let mut any_match = false;

    for (idx, meta) in entries.iter().enumerate() {
        if meta.name.ends_with('/') || meta.name.ends_with('\\') {
            continue;
        }
        if let Ok(member_bytes) = reader.extract_index(idx) {
            let disp = format!("{}:{}", path, meta.name);
            let matched = if has_basename(&meta.name, "MESSAGES.DAT") {
                if let Some(text) = extract_qwk_dat(&member_bytes) {
                    searcher.search_slice(opts, &disp, &text)
                } else {
                    false
                }
            } else {
                search_slice_auto(opts, searcher, &disp, &member_bytes, depth + 1)
            };
            if matched {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
    }
    Some(any_match)
}

fn read_cstr(raw: &[u8], pos: &mut usize, cap: usize) -> Vec<u8> {
    let start = *pos;
    while *pos < raw.len() && raw[*pos] != 0 {
        *pos += 1;
    }
    let slice = &raw[start..(*pos).min(start + cap)];
    if *pos < raw.len() && raw[*pos] == 0 {
        *pos += 1;
    }
    slice.to_vec()
}

pub fn extract_fidonet_pkt(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 58 || rd16(&raw[18..20]) != 2 {
        return None;
    }
    let mut out = Vec::with_capacity(raw.len());
    let mut pos = 58usize;

    while pos + 2 <= raw.len() {
        let mtype = rd16(&raw[pos..pos + 2]);
        pos += 2;
        if mtype == 0 || mtype != 2 || pos + 12 > raw.len() {
            break;
        }
        pos += 12;
        let _date = read_cstr(raw, &mut pos, 24);
        let to = read_cstr(raw, &mut pos, 40);
        let from = read_cstr(raw, &mut pos, 40);
        let subj = read_cstr(raw, &mut pos, 80);

        out.extend_from_slice(b"From: ");
        out.extend_from_slice(&from);
        out.extend_from_slice(b" | To: ");
        out.extend_from_slice(&to);
        out.extend_from_slice(b" | Subject: ");
        out.extend_from_slice(&subj);
        out.push(b'\n');

        let mut last_cr = false;
        while pos < raw.len() {
            let b = raw[pos];
            pos += 1;
            if b == 0 {
                break;
            }
            if b == 0x8D {
                continue;
            }
            if b == b'\n' && last_cr {
                last_cr = false;
                continue;
            }
            last_cr = b == b'\r';
            out.push(if b == b'\r' { b'\n' } else { b });
        }
        out.push(b'\n');
    }
    Some(out)
}

pub fn extract_fidonet_msg(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 190 {
        return None;
    }
    let mut out = Vec::with_capacity(raw.len());
    let from = trim_ascii_field(&raw[0..36]);
    let to = trim_ascii_field(&raw[36..72]);
    let subj = trim_ascii_field(&raw[72..144]);

    out.extend_from_slice(b"From: ");
    out.extend_from_slice(&from);
    out.extend_from_slice(b" | To: ");
    out.extend_from_slice(&to);
    out.extend_from_slice(b" | Subject: ");
    out.extend_from_slice(&subj);
    out.push(b'\n');

    let mut last_cr = false;
    for &b in &raw[190..] {
        if b == 0 {
            break;
        }
        if b == 0x8D {
            continue;
        }
        if b == b'\n' && last_cr {
            last_cr = false;
            continue;
        }
        last_cr = b == b'\r';
        out.push(if b == b'\r' { b'\n' } else { b });
    }
    Some(out)
}

pub fn extract_mbx(raw: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(raw.len());
    let mut last_cr = false;
    for &b in raw {
        if b == b'\n' && last_cr {
            last_cr = false;
            continue;
        }
        last_cr = b == b'\r';
        if b == b'\r' || b == b'\n' || b == 0x1A || b == 0 {
            out.push(b'\n');
        } else if b == b'\t' || (0x20..=0x7E).contains(&b) {
            out.push(b);
        }
    }
    out
}

#[cfg(not(feature = "adapters-doc"))]
pub fn extract_ansi_fallback(raw: &[u8]) -> Vec<u8> {
    extract_mbx(raw)
}
