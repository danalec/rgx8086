// SPDX-License-Identifier: Apache-2.0

//! Disk & binary adapters: FAT12/16 images (.IMG/.IMA/.VFD) and MZ/NE/LE/PE executables.

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;

use super::{rd16, rd32, search_slice_auto, MAX_ADAPTER_FILE_BYTES};
use crate::search::{CompiledSearcher, RgxOpts};

struct FatVol<'a> {
    raw: &'a [u8],
    spc: usize,
    fat_start: usize,
    root_ents: usize,
    data_start: usize,
    max_clus: usize,
    is_fat16: bool,
}

impl<'a> FatVol<'a> {
    fn next_cluster(&self, clus: u16) -> u16 {
        if self.is_fat16 {
            let off = self.fat_start + (clus as usize) * 2;
            if off + 2 > self.raw.len() {
                return 0xFFFF;
            }
            rd16(&self.raw[off..off + 2])
        } else {
            let off = self.fat_start + (clus as usize) + (clus as usize) / 2;
            if off + 2 > self.raw.len() {
                return 0x0FFF;
            }
            let w = rd16(&self.raw[off..off + 2]);
            if (clus & 1) != 0 {
                w >> 4
            } else {
                w & 0x0FFF
            }
        }
    }

    fn is_eof(&self, clus: u16) -> bool {
        if clus < 2 || (clus as usize) >= self.max_clus + 2 {
            return true;
        }
        if self.is_fat16 {
            clus >= 0xFFF8
        } else {
            clus >= 0x0FF8
        }
    }

    fn read_chain(&self, start_clus: u16, limit: usize) -> Vec<u8> {
        let clus_bytes = self.spc * 512;
        let mut out = Vec::with_capacity(limit.min(MAX_ADAPTER_FILE_BYTES));
        let mut clus = start_clus;
        let mut steps = 0usize;
        while out.len() < limit && !self.is_eof(clus) && steps < 8192 {
            steps += 1;
            let coff = self.data_start + ((clus as usize - 2) * clus_bytes);
            if coff >= self.raw.len() {
                break;
            }
            let take = (limit - out.len()).min(clus_bytes).min(self.raw.len() - coff);
            out.extend_from_slice(&self.raw[coff..coff + take]);
            clus = self.next_cluster(clus);
        }
        out
    }
}

fn format_83(ent: &[u8]) -> String {
    let mut name_len = 8usize;
    while name_len > 0 && ent[name_len - 1] == b' ' {
        name_len -= 1;
    }
    let mut ext_len = 3usize;
    while ext_len > 0 && ent[8 + ext_len - 1] == b' ' {
        ext_len -= 1;
    }
    let mut s = String::from_utf8_lossy(&ent[..name_len]).into_owned();
    if ext_len > 0 {
        s.push('.');
        s.push_str(&String::from_utf8_lossy(&ent[8..8 + ext_len]));
    }
    s
}

fn walk_fat_entries(
    vol: &FatVol<'_>,
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    img_path: &str,
    prefix: &str,
    entries: &[u8],
    depth: u8,
    img_depth: u8,
    any_match: &mut bool,
) {
    if depth > 8 {
        return;
    }
    let mut off = 0usize;
    while off + 32 <= entries.len() {
        let ent = &entries[off..off + 32];
        off += 32;
        if ent[0] == 0x00 {
            break;
        }
        if ent[0] == 0xE5 || ent[0] == b'.' {
            continue;
        }
        let attr = ent[11];
        if attr == 0x0F || (attr & 0x08) != 0 {
            continue;
        }
        let name = format_83(ent);
        if name.is_empty() {
            continue;
        }
        let inner = if prefix.is_empty() {
            name
        } else {
            format!("{}/{}", prefix, name)
        };
        let clus = rd16(&ent[26..28]);
        let fsize = rd32(&ent[28..32]) as usize;

        if (attr & 0x10) != 0 {
            if clus >= 2 {
                let sub_raw = vol.read_chain(clus, 512 * 1024);
                walk_fat_entries(
                    vol,
                    opts,
                    searcher,
                    img_path,
                    &inner,
                    &sub_raw,
                    depth + 1,
                    img_depth,
                    any_match,
                );
            }
        } else if fsize > 0 && clus >= 2 {
            let file_bytes = vol.read_chain(clus, fsize.min(MAX_ADAPTER_FILE_BYTES));
            let disp = format!("{}:{}", img_path, inner);
            if search_slice_auto(opts, searcher, &disp, &file_bytes, img_depth + 1) {
                *any_match = true;
                if opts.files_with_matches {
                    return;
                }
            }
        }
        if opts.files_with_matches && *any_match {
            return;
        }
    }
}

pub fn search_fat_img(
    opts: &RgxOpts,
    searcher: &CompiledSearcher,
    path: &str,
    raw: &[u8],
    depth: u8,
) -> Option<bool> {
    if raw.len() < 512 {
        return None;
    }
    let bps = rd16(&raw[11..13]) as usize;
    let spc = raw[13] as usize;
    let rsvd = rd16(&raw[14..16]) as usize;
    let nfats = raw[16] as usize;
    let root_ents = rd16(&raw[17..19]) as usize;
    let tot16 = rd16(&raw[19..21]) as usize;
    let spf = rd16(&raw[22..24]) as usize;
    let tot32 = rd32(&raw[32..36]) as usize;

    if bps != 512
        || spc == 0
        || spc > 64
        || !spc.is_power_of_two()
        || rsvd == 0
        || !(1..=2).contains(&nfats)
        || root_ents < 16
        || spf == 0
    {
        return None;
    }
    if !((raw[510] == 0x55 && raw[511] == 0xAA) || &raw[54..58] == b"FAT1") {
        return None;
    }

    let tot_sec = if tot16 != 0 { tot16 } else { tot32 };
    let fat_start = rsvd * 512;
    let root_start = fat_start + nfats * spf * 512;
    let root_bytes = root_ents * 32;
    let root_secs = (root_bytes + 511) / 512;
    let data_start = root_start + root_secs * 512;
    if tot_sec <= data_start / 512 || root_start + root_bytes > raw.len() {
        return None;
    }
    let data_secs = tot_sec - data_start / 512;
    let nclus = data_secs / spc;
    if nclus == 0 || nclus >= 65525 {
        return None;
    }

    let vol = FatVol {
        raw,
        spc,
        fat_start,
        root_ents,
        data_start,
        max_clus: nclus,
        is_fat16: nclus >= 4085,
    };
    let mut any_match = false;
    let _ = vol.root_ents;
    walk_fat_entries(
        &vol,
        opts,
        searcher,
        path,
        "",
        &raw[root_start..root_start + root_bytes],
        0,
        depth,
        &mut any_match,
    );
    Some(any_match)
}

fn push_ne_table(
    raw: &[u8],
    start: usize,
    end: usize,
    first_tag: &[u8],
    rest_tag: &[u8],
    out: &mut Vec<u8>,
) {
    let mut pos = start;
    let limit = if end == 0 { raw.len() } else { end.min(raw.len()) };
    let mut first = true;
    while pos < limit {
        let plen = raw[pos] as usize;
        pos += 1;
        if plen == 0 || pos + plen + 2 > limit {
            break;
        }
        out.extend_from_slice(if first { first_tag } else { rest_tag });
        out.extend_from_slice(&raw[pos..pos + plen]);
        out.push(b'\n');
        pos += plen + 2;
        if end == 0 {
            break;
        }
        first = false;
    }
}

pub fn extract_exe_bin(raw: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(raw.len() / 4);
    if raw.len() >= 64 && &raw[0..2] == b"MZ" {
        out.extend_from_slice(b"HDR: MZ\n");
        let lfarlc = rd16(&raw[24..26]);
        let lfanew = rd32(&raw[60..64]) as usize;
        if lfarlc >= 0x40 && lfanew >= 64 && lfanew + 64 <= raw.len() {
            let nh = &raw[lfanew..lfanew + 64];
            if &nh[0..2] == b"NE" {
                let res_off = lfanew + rd16(&nh[38..40]) as usize;
                let mod_off = lfanew + rd16(&nh[40..42]) as usize;
                let nres_off = rd32(&nh[44..48]) as usize;
                push_ne_table(raw, res_off, mod_off, b"NE-MOD: ", b"NE-EXP: ", &mut out);
                if nres_off > 0 {
                    push_ne_table(raw, nres_off, 0, b"NE-DESC: ", b"NE-DESC: ", &mut out);
                }
            } else if nh[0] == b'L' && (nh[1] == b'E' || nh[1] == b'X') {
                out.extend_from_slice(b"HDR: LE/LX\n");
            } else if &nh[0..4] == b"PE\0\0" {
                out.extend_from_slice(b"HDR: PE\n");
            }
        }
    }

    let mut run_start = None;
    for (i, &b) in raw.iter().enumerate() {
        if (0x20..=0x7E).contains(&b) {
            if run_start.is_none() {
                run_start = Some(i);
            }
        } else if let Some(s) = run_start.take() {
            if i - s >= 4 {
                out.extend_from_slice(&raw[s..i]);
                out.push(b'\n');
            }
        }
    }
    if let Some(s) = run_start {
        if raw.len() - s >= 4 {
            out.extend_from_slice(&raw[s..]);
            out.push(b'\n');
        }
    }
    out
}
