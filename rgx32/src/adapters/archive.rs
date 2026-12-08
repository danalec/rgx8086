// SPDX-License-Identifier: Apache-2.0

//! Archive adapters: ZIP, ARJ, LZH/LHA (-lh0-/-lz4-/-lz5-), ARC (Store/RLE90/Squeezed), ZOO, CAB (None/MSZIP).

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use rgx_core::compress::DeflateDecoder;
use rgx_core::zip::ZipReader;

use super::{is_binary_head, rd16, rd32, search_slice_auto, MAX_ADAPTER_FILE_BYTES};
use crate::search::{CompiledSearcher, RgxOpts};

fn member_search(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    arch_path: &str,
    member: &str,
    data: &[u8],
    depth: u8,
) -> bool {
    if !opts.search_binary && is_binary_head(data) && !super::has_ext(member, ".RTF") {
        // Still allow nested adapters to inspect binaries by extension; otherwise binary sniff skips
    }
    let disp = format!("{}:{}", arch_path, member);
    search_slice_auto(opts, searcher, &disp, data, depth + 1)
}

pub fn search_zip(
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
            if member_search(opts, searcher, path, &meta.name, &member_bytes, depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
    }
    Some(any_match)
}

pub fn search_arj(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if raw.len() < 4 || rd16(&raw[0..2]) != 0xEA60 {
        return None;
    }
    let mut pos = 0usize;
    let skip_ext = |raw: &[u8], pos: &mut usize| -> bool {
        loop {
            if *pos + 2 > raw.len() {
                return false;
            }
            let esz = rd16(&raw[*pos..*pos + 2]) as usize;
            *pos += 2;
            if esz == 0 {
                return true;
            }
            if *pos + esz + 4 > raw.len() {
                return false;
            }
            *pos += esz + 4;
        }
    };

    let main_sz = rd16(&raw[2..4]) as usize;
    pos += 4;
    if main_sz == 0 {
        return Some(false);
    }
    if pos + main_sz + 4 > raw.len() {
        return Some(false);
    }
    pos += main_sz + 4;
    if !skip_ext(raw, &mut pos) {
        return Some(false);
    }

    let mut any_match = false;
    while pos + 4 <= raw.len() {
        if rd16(&raw[pos..pos + 2]) != 0xEA60 {
            break;
        }
        let bsize = rd16(&raw[pos + 2..pos + 4]) as usize;
        pos += 4;
        if bsize == 0 || pos + bsize + 4 > raw.len() {
            break;
        }
        let hdr = &raw[pos..pos + bsize];
        pos += bsize + 4;
        if !skip_ext(raw, &mut pos) || hdr.len() < 20 {
            break;
        }

        let first_sz = hdr[0] as usize;
        let method = hdr[5];
        let ftype = hdr[6];
        let comp_size = rd32(&hdr[12..16]) as usize;
        let mut nlen = 0usize;
        if first_sz < hdr.len() {
            while first_sz + nlen < hdr.len() && hdr[first_sz + nlen] != 0 {
                nlen += 1;
            }
        }
        let member = if nlen > 0 {
            String::from_utf8_lossy(&hdr[first_sz..first_sz + nlen]).into_owned()
        } else {
            String::from("MEMBER")
        };

        let avail = raw.len().saturating_sub(pos);
        let take = comp_size.min(avail);
        let data = &raw[pos..pos + take];
        pos += take;

        if method == 0 && ftype != 3 && !data.is_empty() {
            if member_search(opts, searcher, path, &member, data, depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
    }
    Some(any_match)
}

pub fn looks_like_lzh(raw: &[u8]) -> bool {
    raw.len() >= 21
        && raw[2] == b'-'
        && raw[3] == b'l'
        && (raw[4] == b'h' || raw[4] == b'z')
        && raw[6] == b'-'
}

fn decode_lz5(comp: &[u8], orig_size: usize) -> Vec<u8> {
    let mut ring = [b' '; 4096];
    let mut rpos = 4096usize - 18;
    let mut out = Vec::with_capacity(orig_size.min(MAX_ADAPTER_FILE_BYTES));
    let mut i = 0usize;
    let mut flags: u16 = 0;

    while i < comp.len() && out.len() < orig_size {
        flags >>= 1;
        if (flags & 0x100) == 0 {
            flags = (comp[i] as u16) | 0xFF00;
            i += 1;
            if i >= comp.len() {
                break;
            }
        }
        if (flags & 1) != 0 {
            let c = comp[i];
            i += 1;
            out.push(c);
            ring[rpos] = c;
            rpos = (rpos + 1) & 4095;
        } else {
            if i + 2 > comp.len() {
                break;
            }
            let b0 = comp[i] as usize;
            let b1 = comp[i + 1] as usize;
            i += 2;
            let mut mpos = b0 | ((b1 & 0xF0) << 4);
            let mlen = (b1 & 0x0F) + 3;
            for _ in 0..mlen {
                if out.len() >= orig_size {
                    break;
                }
                let c = ring[mpos & 4095];
                mpos = mpos.wrapping_add(1);
                out.push(c);
                ring[rpos] = c;
                rpos = (rpos + 1) & 4095;
            }
        }
    }
    out
}

pub fn search_lzh(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if !looks_like_lzh(raw) {
        return None;
    }
    let mut pos = 0usize;
    let mut any_match = false;

    while pos + 21 <= raw.len() && looks_like_lzh(&raw[pos..]) {
        let method = &raw[pos + 2..pos + 7];
        let mut comp_size = rd32(&raw[pos + 7..pos + 11]) as usize;
        let orig_size = rd32(&raw[pos + 11..pos + 15]) as usize;
        let level = raw[pos + 20];
        let mut member = String::from("MEMBER");
        let data_off;

        if level == 0 {
            data_off = pos + raw[pos] as usize + 2;
            if pos + 22 <= raw.len() {
                let nlen = raw[pos + 21] as usize;
                if pos + 22 + nlen <= raw.len() && nlen > 0 {
                    member = String::from_utf8_lossy(&raw[pos + 22..pos + 22 + nlen]).into_owned();
                }
            }
        } else if level == 1 {
            let base_end = pos + raw[pos] as usize + 2;
            if pos + 22 <= raw.len() {
                let nlen = raw[pos + 21] as usize;
                if pos + 22 + nlen <= raw.len() && nlen > 0 {
                    member = String::from_utf8_lossy(&raw[pos + 22..pos + 22 + nlen]).into_owned();
                }
            }
            let mut ep = base_end.saturating_sub(2);
            let mut ext_total = 0usize;
            while ep + 2 <= raw.len() {
                let esz = rd16(&raw[ep..ep + 2]) as usize;
                ep += 2;
                if esz == 0 {
                    break;
                }
                ext_total += esz;
                ep = ep.saturating_add(esz.saturating_sub(2));
            }
            data_off = ep;
            comp_size = comp_size.saturating_sub(ext_total);
        } else if level == 2 {
            let tot = rd16(&raw[pos..pos + 2]) as usize;
            if tot < 26 {
                break;
            }
            data_off = pos + tot;
            let mut ep = pos + 24;
            while ep + 2 <= data_off && ep + 2 <= raw.len() {
                let esz = rd16(&raw[ep..ep + 2]) as usize;
                ep += 2;
                if esz < 3 || ep + esz - 2 > raw.len() {
                    break;
                }
                let tag = raw[ep];
                if tag == 0x01 {
                    member = String::from_utf8_lossy(&raw[ep + 1..ep + esz - 2]).into_owned();
                }
                ep += esz - 2;
            }
        } else {
            break;
        }

        if data_off > raw.len() {
            break;
        }
        let end = data_off.saturating_add(comp_size).min(raw.len());
        let comp = &raw[data_off..end];
        pos = end;

        if method == b"-lh0-" || method == b"-lz4-" {
            if member_search(opts, searcher, path, &member, comp, depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        } else if method == b"-lz5-" {
            let decoded = decode_lz5(comp, orig_size);
            if member_search(opts, searcher, path, &member, &decoded, depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
    }

    Some(any_match)
}

fn decode_arc_rle90(comp: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(comp.len());
    let mut in_rle = false;
    let mut last_ch = 0u8;
    for &b in comp {
        if in_rle {
            in_rle = false;
            if b == 0 {
                last_ch = 0x90;
                out.push(0x90);
            } else {
                for _ in 1..b {
                    out.push(last_ch);
                }
            }
        } else if b == 0x90 {
            in_rle = true;
        } else {
            last_ch = b;
            out.push(b);
        }
    }
    out
}

fn decode_arc_squeezed(comp: &[u8]) -> Vec<u8> {
    if comp.len() < 2 {
        return Vec::new();
    }
    let node_count = rd16(&comp[0..2]) as usize;
    let tree_bytes = node_count.saturating_mul(4);
    if node_count == 0 || 2 + tree_bytes > comp.len() {
        return Vec::new();
    }
    let mut nodes = Vec::with_capacity(node_count);
    for i in 0..node_count {
        let off = 2 + i * 4;
        let l = i16::from_le_bytes([comp[off], comp[off + 1]]);
        let r = i16::from_le_bytes([comp[off + 2], comp[off + 3]]);
        nodes.push((l, r));
    }

    let bits = &comp[2 + tree_bytes..];
    let mut byte_idx = 0usize;
    let mut bit_idx = 0u8;
    let mut rle_in = Vec::new();
    let mut cur_node: usize = 0;

    while byte_idx < bits.len() && rle_in.len() < MAX_ADAPTER_FILE_BYTES {
        let bit = (bits[byte_idx] >> bit_idx) & 1;
        bit_idx += 1;
        if bit_idx == 8 {
            bit_idx = 0;
            byte_idx += 1;
        }
        let next = if bit == 0 {
            nodes[cur_node].0
        } else {
            nodes[cur_node].1
        };
        if next < 0 {
            let sym = -(next + 1);
            if sym == 256 {
                break;
            }
            rle_in.push(sym as u8);
            cur_node = 0;
        } else {
            cur_node = next as usize;
            if cur_node >= nodes.len() {
                break;
            }
        }
    }
    decode_arc_rle90(&rle_in)
}

pub fn search_arc(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if raw.len() < 2 || raw[0] != 0x1A || !(1..=9).contains(&raw[1]) {
        return None;
    }
    let mut pos = 0usize;
    let mut any_match = false;

    while pos + 2 <= raw.len() && raw[pos] == 0x1A {
        let method = raw[pos + 1];
        if method == 0 {
            break;
        }
        let hdr_len = if method == 1 { 25usize } else { 29usize };
        if pos + hdr_len > raw.len() {
            break;
        }
        let hdr = &raw[pos..pos + hdr_len];
        let mut nlen = 0usize;
        while nlen < 12 && hdr[2 + nlen] != 0 {
            nlen += 1;
        }
        let member = String::from_utf8_lossy(&hdr[2..2 + nlen]).into_owned();
        let comp_size = rd32(&hdr[15..19]) as usize;
        pos += hdr_len;
        let end = pos.saturating_add(comp_size).min(raw.len());
        let comp = &raw[pos..end];
        pos = end;

        let extracted = match method {
            1 | 2 => Some(comp.to_vec()),
            3 => Some(decode_arc_rle90(comp)),
            4 => Some(decode_arc_squeezed(comp)),
            _ => None,
        };
        if let Some(data) = extracted {
            if member_search(opts, searcher, path, &member, &data, depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
    }

    Some(any_match)
}

pub fn search_zoo(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if raw.len() < 34 || rd32(&raw[20..24]) != 0xFDC4_A7DC {
        return None;
    }
    let mut pos = rd32(&raw[24..28]) as usize;
    let mut any_match = false;
    let mut safety = 0usize;

    while pos != 0 && pos + 51 <= raw.len() && safety < 4096 {
        safety += 1;
        let ent = &raw[pos..];
        if rd32(&ent[0..4]) != 0xFDC4_A7DC {
            break;
        }
        let method = ent[5];
        let next_off = rd32(&ent[6..10]) as usize;
        let data_off = rd32(&ent[10..14]) as usize;
        let comp_size = rd32(&ent[24..28]) as usize;
        let deleted = ent[30];
        if next_off == 0 {
            break;
        }
        let mut nlen = 0usize;
        while nlen < 12 && ent[38 + nlen] != 0 {
            nlen += 1;
        }
        let member = String::from_utf8_lossy(&ent[38..38 + nlen]).into_owned();

        if deleted == 0 && method == 0 && comp_size > 0 && data_off + comp_size <= raw.len() {
            if member_search(opts, searcher, path, &member, &raw[data_off..data_off + comp_size], depth) {
                any_match = true;
                if opts.files_with_matches {
                    return Some(true);
                }
            }
        }
        pos = next_off;
    }
    Some(any_match)
}

pub fn search_cab(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if raw.len() < 36 || &raw[0..4] != b"MSCF" {
        return None;
    }
    let coff_files = rd32(&raw[16..20]) as usize;
    let cfolders = rd16(&raw[26..28]) as usize;
    let cfiles = rd16(&raw[28..30]) as usize;
    let flags = rd16(&raw[30..32]);

    let mut pos = 36usize;
    let mut cb_fld = 0usize;
    let mut cb_dat = 0usize;
    if (flags & 0x0004) != 0 {
        if pos + 4 > raw.len() {
            return Some(false);
        }
        let cb_hdr = rd16(&raw[pos..pos + 2]) as usize;
        cb_fld = raw[pos + 2] as usize;
        cb_dat = raw[pos + 3] as usize;
        pos = pos.saturating_add(4 + cb_hdr);
    }
    let folders_off = pos;

    let mut folder_cache: Vec<Option<Vec<u8>>> = alloc::vec![None; cfolders];
    let mut fpos = coff_files;
    let mut any_match = false;

    for _ in 0..cfiles {
        if fpos + 16 > raw.len() {
            break;
        }
        let cb_file = rd32(&raw[fpos..fpos + 4]) as usize;
        let uoff = rd32(&raw[fpos + 4..fpos + 8]) as usize;
        let ifold = rd16(&raw[fpos + 8..fpos + 10]) as usize;
        fpos += 16;
        let nstart = fpos;
        while fpos < raw.len() && raw[fpos] != 0 {
            fpos += 1;
        }
        let member = String::from_utf8_lossy(&raw[nstart..fpos]).into_owned();
        if fpos < raw.len() {
            fpos += 1;
        }

        if cb_file == 0 || ifold >= cfolders {
            continue;
        }

        if folder_cache[ifold].is_none() {
            let fld_off = folders_off + ifold * (8 + cb_fld);
            if fld_off + 8 > raw.len() {
                continue;
            }
            let data_off = rd32(&raw[fld_off..fld_off + 4]) as usize;
            let cdata = rd16(&raw[fld_off + 4..fld_off + 6]) as usize;
            let ctype = rd16(&raw[fld_off + 6..fld_off + 8]) & 0x000F;
            if ctype > 1 {
                continue;
            }
            let mut decoded_folder = Vec::new();
            let mut dp = data_off;
            let mut decoder = DeflateDecoder::new();
            for _ in 0..cdata {
                if dp + 8 + cb_dat > raw.len() {
                    break;
                }
                let cb_data = rd16(&raw[dp + 4..dp + 6]) as usize;
                let cb_uncomp = rd16(&raw[dp + 6..dp + 8]) as usize;
                dp += 8 + cb_dat;
                if dp + cb_data > raw.len() {
                    break;
                }
                let blk = &raw[dp..dp + cb_data];
                dp += cb_data;
                if ctype == 0 {
                    decoded_folder.extend_from_slice(blk);
                } else if blk.len() >= 2 && &blk[0..2] == b"CK" {
                    if let Ok(bounded) = decoder.decode_bounded(&blk[2..], cb_uncomp as u64) {
                        decoded_folder.extend_from_slice(&bounded.bytes);
                    }
                }
            }
            folder_cache[ifold] = Some(decoded_folder);
        }

        if let Some(ref fbuf) = folder_cache[ifold] {
            if uoff < fbuf.len() {
                let end = (uoff + cb_file).min(fbuf.len());
                if member_search(opts, searcher, path, &member, &fbuf[uoff..end], depth) {
                    any_match = true;
                    if opts.files_with_matches {
                        return Some(true);
                    }
                }
            }
        }
    }

    Some(any_match)
}
