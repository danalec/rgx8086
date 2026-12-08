// SPDX-License-Identifier: Apache-2.0

//! Modular content adapters and dispatcher for `rgx32`.

#[cfg(feature = "adapters-arc")]
pub mod archive;
#[cfg(feature = "adapters-doc")]
pub mod doc;
#[cfg(feature = "adapters-bbs")]
pub mod mail;
#[cfg(feature = "adapters-sys")]
pub mod sys;
#[cfg(feature = "adapters-tab")]
pub mod table;

use alloc::format;
use alloc::vec::Vec;

use crate::dos::DosFile;
use crate::search::{CompiledSearcher, RgxOpts};

pub const MAX_ADAPTER_FILE_BYTES: usize = 16 * 1024 * 1024;
const MAX_NEST_DEPTH: u8 = 4;

pub fn has_ext(path: &str, ext: &str) -> bool {
    let bytes = path.as_bytes();
    let ebytes = ext.as_bytes();
    if bytes.len() < ebytes.len() {
        return false;
    }
    let start = bytes.len() - ebytes.len();
    for i in 0..ebytes.len() {
        if !bytes[start + i].eq_ignore_ascii_case(&ebytes[i]) {
            return false;
        }
    }
    true
}

pub fn has_basename(path: &str, name: &str) -> bool {
    let mut start = 0usize;
    let bytes = path.as_bytes();
    for (i, &b) in bytes.iter().enumerate() {
        if b == b'\\' || b == b'/' || b == b':' {
            start = i + 1;
        }
    }
    let base = &bytes[start..];
    let nbytes = name.as_bytes();
    if base.len() != nbytes.len() {
        return false;
    }
    for i in 0..nbytes.len() {
        if !base[i].eq_ignore_ascii_case(&nbytes[i]) {
            return false;
        }
    }
    true
}

pub fn rd16(b: &[u8]) -> u16 {
    u16::from_le_bytes([b[0], b[1]])
}

pub fn rd32(b: &[u8]) -> u32 {
    u32::from_le_bytes([b[0], b[1], b[2], b[3]])
}

pub fn be16(b: &[u8]) -> u16 {
    u16::from_be_bytes([b[0], b[1]])
}

pub fn be32(b: &[u8]) -> u32 {
    u32::from_be_bytes([b[0], b[1], b[2], b[3]])
}

pub fn push_cell_ref(out: &mut Vec<u8>, col: u16, row: u16) {
    let mut tmp = [0u8; 8];
    let mut n = 0usize;
    let mut c = col as u32;
    loop {
        tmp[n] = b'A' + (c % 26) as u8;
        n += 1;
        if c < 26 {
            break;
        }
        c = (c / 26) - 1;
    }
    while n > 0 {
        n -= 1;
        out.push(tmp[n]);
    }
    let row_str = format!("{}", (row as u32) + 1);
    out.extend_from_slice(row_str.as_bytes());
}

pub fn trim_ascii_field(src: &[u8]) -> Vec<u8> {
    let mut end = src.len();
    for (i, &b) in src.iter().enumerate() {
        if b == 0 {
            end = i;
            break;
        }
    }
    while end > 0 && (src[end - 1] == b' ' || src[end - 1] == 0) {
        end -= 1;
    }
    src[..end]
        .iter()
        .map(|&b| if (0x20..=0x7E).contains(&b) { b } else { b' ' })
        .collect()
}

pub fn is_binary_head(data: &[u8]) -> bool {
    let check = data.len().min(512);
    data[..check].contains(&0)
}

pub fn search_slice_auto(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> bool {
    if opts.no_adapters || depth > MAX_NEST_DEPTH {
        return searcher.search_slice(opts, path, raw);
    }

    #[cfg(feature = "adapters-bbs")]
    {
        if has_ext(path, ".QWK") && raw.len() >= 4 && &raw[..4] == b"PK\x03\x04" {
            if let Some(matched) = mail::search_qwk_zip(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_basename(path, "MESSAGES.DAT")
            || (has_ext(path, ".DAT") && raw.len() >= 12 && &raw[..12] == b"Produced by ")
        {
            if let Some(text) = mail::extract_qwk_dat(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".PKT") {
            if let Some(text) = mail::extract_fidonet_pkt(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".MSG") {
            if let Some(text) = mail::extract_fidonet_msg(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".MBX") {
            let text = mail::extract_mbx(raw);
            return searcher.search_slice(opts, path, &text);
        }
    }

    #[cfg(feature = "adapters-arc")]
    {
        if has_ext(path, ".ZIP") || (raw.len() >= 4 && &raw[..4] == b"PK\x03\x04") {
            if let Some(matched) = archive::search_zip(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".ARJ") || (raw.len() >= 2 && raw[0] == 0x60 && raw[1] == 0xEA) {
            if let Some(matched) = archive::search_arj(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".LZH") || has_ext(path, ".LHA") || archive::looks_like_lzh(raw) {
            if let Some(matched) = archive::search_lzh(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".ARC")
            || (raw.len() >= 2 && raw[0] == 0x1A && (1..=9).contains(&raw[1]))
        {
            if let Some(matched) = archive::search_arc(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".ZOO") || (raw.len() >= 4 && &raw[..4] == b"ZOO ") {
            if let Some(matched) = archive::search_zoo(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".CAB") || (raw.len() >= 4 && &raw[..4] == b"MSCF") {
            if let Some(matched) = archive::search_cab(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
    }

    #[cfg(feature = "adapters-doc")]
    {
        if has_ext(path, ".RTF") || (raw.len() >= 5 && &raw[..5] == b"{\\rtf") {
            let text = doc::extract_rtf(raw);
            return searcher.search_slice(opts, path, &text);
        }
        if has_ext(path, ".WS") || has_ext(path, ".WS3") || has_ext(path, ".WS4") {
            let text = doc::extract_wordstar(raw);
            return searcher.search_slice(opts, path, &text);
        }
        if has_ext(path, ".WPD")
            || has_ext(path, ".WP")
            || has_ext(path, ".WP5")
            || has_ext(path, ".WP6")
            || (raw.len() >= 4 && &raw[..4] == b"\xFFWPC")
        {
            if let Some(text) = doc::extract_wordperfect(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".DOC")
            || (raw.len() >= 4 && &raw[..4] == b"\x31\xBE\x00\x00")
        {
            if let Some(text) = doc::extract_msword_dos(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".NG") || (raw.len() >= 2 && &raw[..2] == b"NG") {
            if let Some(text) = doc::extract_norton_guide(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".HLP")
            || (raw.len() >= 4 && &raw[..4] == b"\x3F\x5F\x03\x00")
        {
            if let Some(text) = doc::extract_winhelp(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
    }

    #[cfg(any(feature = "adapters-doc", feature = "adapters-bbs"))]
    {
        if has_ext(path, ".ANS") || has_ext(path, ".NFO") || has_ext(path, ".DIZ") {
            let text = extract_ansi_dispatch(raw);
            return searcher.search_slice(opts, path, &text);
        }
    }

    #[cfg(feature = "adapters-tab")]
    {
        if has_ext(path, ".DBF") && !raw.is_empty() && table::is_dbf_version(raw[0]) {
            if let Some(text) = table::extract_dbf(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".WK1")
            || has_ext(path, ".WKS")
            || has_ext(path, ".WK3")
            || has_ext(path, ".WQ1")
            || has_ext(path, ".WB1")
            || table::looks_like_lotus(raw)
        {
            if let Some(text) = table::extract_lotus(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".SLK") || (raw.len() >= 3 && &raw[..3] == b"ID;") {
            if let Some(text) = table::extract_sylk(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".DIF") || (raw.len() >= 5 && &raw[..5] == b"TABLE") {
            if let Some(text) = table::extract_dif(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".DBT") {
            if let Some(text) = table::extract_dbt(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
        if has_ext(path, ".FPT") {
            if let Some(text) = table::extract_fpt(raw) {
                return searcher.search_slice(opts, path, &text);
            }
        }
    }

    #[cfg(feature = "adapters-sys")]
    {
        if has_ext(path, ".IMG") || has_ext(path, ".IMA") || has_ext(path, ".VFD") {
            if let Some(matched) = sys::search_fat_img(opts, searcher, path, raw, depth) {
                return matched;
            }
        }
        if has_ext(path, ".EXE") || has_ext(path, ".DLL") || has_ext(path, ".COM") {
            let text = sys::extract_exe_bin(raw);
            return searcher.search_slice(opts, path, &text);
        }
    }

    searcher.search_slice(opts, path, raw)
}

#[cfg(feature = "adapters-doc")]
fn extract_ansi_dispatch(raw: &[u8]) -> Vec<u8> {
    doc::extract_ansi(raw)
}

#[cfg(all(not(feature = "adapters-doc"), feature = "adapters-bbs"))]
fn extract_ansi_dispatch(raw: &[u8]) -> Vec<u8> {
    mail::extract_ansi_fallback(raw)
}

fn should_buffer_for_adapter(path: &str, head: &[u8]) -> bool {
    if has_ext(path, ".ZIP")
        || has_ext(path, ".QWK")
        || has_ext(path, ".ARJ")
        || has_ext(path, ".LZH")
        || has_ext(path, ".LHA")
        || has_ext(path, ".ARC")
        || has_ext(path, ".ZOO")
        || has_ext(path, ".CAB")
        || has_ext(path, ".RTF")
        || has_ext(path, ".WS")
        || has_ext(path, ".WS3")
        || has_ext(path, ".WS4")
        || has_ext(path, ".WPD")
        || has_ext(path, ".WP")
        || has_ext(path, ".WP5")
        || has_ext(path, ".WP6")
        || has_ext(path, ".DOC")
        || has_ext(path, ".NG")
        || has_ext(path, ".HLP")
        || has_ext(path, ".ANS")
        || has_ext(path, ".NFO")
        || has_ext(path, ".DIZ")
        || has_ext(path, ".DBF")
        || has_ext(path, ".DBT")
        || has_ext(path, ".FPT")
        || has_ext(path, ".WK1")
        || has_ext(path, ".WKS")
        || has_ext(path, ".WK3")
        || has_ext(path, ".WQ1")
        || has_ext(path, ".WB1")
        || has_ext(path, ".SLK")
        || has_ext(path, ".DIF")
        || has_basename(path, "MESSAGES.DAT")
        || has_ext(path, ".PKT")
        || has_ext(path, ".MSG")
        || has_ext(path, ".MBX")
        || has_ext(path, ".IMG")
        || has_ext(path, ".IMA")
        || has_ext(path, ".VFD")
        || has_ext(path, ".EXE")
        || has_ext(path, ".DLL")
        || has_ext(path, ".COM")
    {
        return true;
    }

    (head.len() >= 4 && &head[..4] == b"PK\x03\x04")
        || (head.len() >= 5 && &head[..5] == b"{\\rtf")
        || (head.len() >= 4 && &head[..4] == b"\xFFWPC")
        || (head.len() >= 4 && &head[..4] == b"\x31\xBE\x00\x00")
        || (head.len() >= 2 && &head[..2] == b"NG")
        || (head.len() >= 4 && &head[..4] == b"\x3F\x5F\x03\x00")
        || (head.len() >= 3 && &head[..3] == b"ID;")
        || (head.len() >= 5 && &head[..5] == b"TABLE")
        || (head.len() >= 2 && head[0] == 0x60 && head[1] == 0xEA)
        || (head.len() >= 2 && head[0] == 0x1A && (1..=9).contains(&head[1]))
        || (head.len() >= 4 && &head[..4] == b"ZOO ")
        || (head.len() >= 4 && &head[..4] == b"MSCF")
        || (head.len() >= 8 && &head[..8] == b"Produced")
        || (head.len() >= 6
            && head[0] == 0x00
            && head[1] == 0x00
            && head[2] == 0x02
            && head[3] == 0x00
            && matches!(head[4], 0x04 | 0x05 | 0x06)
            && head[5] == 0x04)
        || (head.len() >= 7
            && head[2] == b'-'
            && head[3] == b'l'
            && (head[4] == b'h' || head[4] == b'z')
            && head[6] == b'-')
}

pub fn search_file(opts: &RgxOpts, searcher: &CompiledSearcher, path: &str) -> Result<bool, ()> {
    let mut file = DosFile::open_rb(path).ok_or(())?;

    if !opts.no_adapters {
        let mut head = [0u8; 8];
        let hgot = file.read(&mut head);
        if should_buffer_for_adapter(path, &head[..hgot]) {
            if let Some(raw) = file.read_all_capped(MAX_ADAPTER_FILE_BYTES) {
                return Ok(search_slice_auto(opts, searcher, path, &raw, 0));
            }
        }
        let _ = file.seek_set(0);
    }

    Ok(searcher.search_file(opts, path, &mut file))
}
