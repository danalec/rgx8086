// SPDX-License-Identifier: Apache-2.0

//! Tesla Valve pack store builder, inspector, and searcher over `rgx_core::tv`.

use alloc::format;
use alloc::string::String;
use alloc::sync::Arc;
use alloc::vec::Vec;
use rgx_core::compress::crc32::crc32;
use rgx_core::memchr::memchr;
use rgx_core::ngram::{build_stored_sig512, query_sig512};
use rgx_core::regex;
use rgx_core::tv::format::{
    FileRecord, Manifest, PackHeader, PackRecord, RawManifest, MANIFEST_VERSION,
};
use rgx_core::tv::plan::{prune_by_ngram, split_locs, PackPlan};
use rgx_core::tv::query::{EngineMode, ReadMode, SearchConfig, Unmap};

use crate::dos::{self, stderr_write, stdout_flush, stdout_write, DosFile, DosOutFile};
use crate::search::{CompiledSearcher, RgxOpts};
use crate::walk;

const DOS_PACK_TARGET_BYTES: usize = 2 * 1024 * 1024;
const MAX_STORE_FILE_BYTES: usize = 8 * 1024 * 1024;
const MAX_MANIFEST_BYTES: usize = 8 * 1024 * 1024;

fn join_dos_path(dir: &str, name: &str) -> String {
    let clean_dir = dir.replace('/', "\\");
    let trimmed = clean_dir.trim_end_matches('\\');
    if trimmed.is_empty() || trimmed == "." {
        String::from(name)
    } else {
        format!("{}\\{}", trimmed, name)
    }
}

fn flush_pack(
    store_dir: &str,
    pack_id: u32,
    file_count: u32,
    payload: &[u8],
    packs: &mut Vec<PackRecord>,
) -> Result<(), String> {
    let fname = format!("PACK{:04}.TVP", pack_id);
    let path = join_dos_path(store_dir, &fname);
    let content_len = payload.len() as u64;
    let content_crc = crc32(payload);
    let hdr = PackHeader::new(pack_id, file_count, content_len, content_crc);

    let mut hdr_buf = Vec::with_capacity(PackHeader::SIZE);
    hdr.extend(&mut hdr_buf);

    let mut out = DosOutFile::create_wb(&path)
        .ok_or_else(|| format!("cannot create pack {}", path))?;
    if !out.write_all(&hdr_buf) || !out.write_all(payload) {
        return Err(format!("write failed on pack {}", path));
    }

    packs.push(PackRecord {
        pack_id,
        filename: fname,
        file_count,
        content_len,
        content_crc32: content_crc,
    });
    Ok(())
}

pub fn build_store(store_dir: &str, src_dir: &str) -> i32 {
    let clean_store = store_dir.replace('/', "\\");
    let _ = dos::mkdir(&clean_store);

    let paths = match walk::collect_files(src_dir) {
        Ok(p) => p,
        Err(e) => {
            let msg = format!("rgx32: tv-build: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };

    let mut packs: Vec<PackRecord> = Vec::new();
    let mut files: Vec<FileRecord> = Vec::with_capacity(paths.len());
    let mut pack_buf: Vec<u8> = Vec::new();
    let mut pack_id: u32 = 0;
    let mut pack_file_count: u32 = 0;
    let mut total_bytes: u64 = 0;

    for (idx, path) in paths.iter().enumerate() {
        let mut f = match DosFile::open_rb(path) {
            Some(fp) => fp,
            None => {
                let msg = format!("rgx32: tv-build: cannot open {}\n", path);
                stderr_write(msg.as_bytes());
                return 2;
            }
        };
        let bytes = match f.read_all_capped(MAX_STORE_FILE_BYTES) {
            Some(b) => b,
            None => {
                let msg = format!("rgx32: tv-build: file too large or unreadable: {}\n", path);
                stderr_write(msg.as_bytes());
                return 2;
            }
        };

        if !pack_buf.is_empty() && pack_buf.len() + bytes.len() > DOS_PACK_TARGET_BYTES {
            if let Err(e) = flush_pack(&clean_store, pack_id, pack_file_count, &pack_buf, &mut packs) {
                let msg = format!("rgx32: tv-build: {}\n", e);
                stderr_write(msg.as_bytes());
                return 2;
            }
            pack_buf.clear();
            pack_id += 1;
            pack_file_count = 0;
        }

        let offset = pack_buf.len() as u64;
        let length = bytes.len() as u64;
        let is_empty = bytes.is_empty();
        let is_binary = memchr(0, &bytes).is_some();
        let file_crc = crc32(&bytes);
        let ngram = if is_empty || is_binary {
            [0u64; 8]
        } else {
            build_stored_sig512(&bytes).into_words()
        };

        pack_buf.extend_from_slice(&bytes);
        pack_file_count += 1;
        total_bytes += length;

        files.push(FileRecord {
            file_id: idx as u64,
            rel_path: path.clone(),
            pack_id,
            offset,
            length,
            mtime_secs: 0,
            mtime_nanos: 0,
            crc32: file_crc,
            is_empty,
            is_deleted: false,
            is_binary,
            sig_covers_adapter: false,
            ngram,
        });
    }

    if !pack_buf.is_empty() || packs.is_empty() {
        if let Err(e) = flush_pack(&clean_store, pack_id, pack_file_count, &pack_buf, &mut packs) {
            let msg = format!("rgx32: tv-build: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    }

    let mut manifest = Manifest::new_at(src_dir.replace('/', "\\"), 1, 0);
    manifest.packs = packs;
    manifest.files = files;

    let mpath = join_dos_path(&clean_store, "MANIFEST.TVM");
    let mut mout = match DosOutFile::create_wb(&mpath) {
        Some(fp) => fp,
        None => {
            let msg = format!("rgx32: tv-build: cannot create {}\n", mpath);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };
    let encoded = manifest.encode();
    if !mout.write_all(&encoded) {
        let msg = format!("rgx32: tv-build: failed writing {}\n", mpath);
        stderr_write(msg.as_bytes());
        return 2;
    }

    let summary = format!(
        "tv-build: {} files in {} pack(s) ({} bytes) -> {}\n",
        manifest.files.len(),
        manifest.packs.len(),
        total_bytes,
        clean_store
    );
    stdout_write(summary.as_bytes());
    stdout_flush();
    0
}

fn load_raw_manifest(store_dir: &str) -> Result<RawManifest, String> {
    let mpath = join_dos_path(store_dir, "MANIFEST.TVM");
    let mut mf = DosFile::open_rb(&mpath)
        .ok_or_else(|| format!("cannot open {}", mpath))?;
    let bytes = mf
        .read_all_capped(MAX_MANIFEST_BYTES)
        .ok_or_else(|| format!("cannot read {}", mpath))?;
    let raw = RawManifest::from_bytes(bytes).map_err(|e| format!("{}", e))?;
    raw.verify().map_err(|e| format!("{}", e))?;
    Ok(raw)
}

pub fn inspect_store(store_dir: &str) -> i32 {
    let clean_store = store_dir.replace('/', "\\");
    let raw = match load_raw_manifest(&clean_store) {
        Ok(r) => r,
        Err(e) => {
            let msg = format!("rgx32: tv-inspect: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };
    let (head, locs) = match raw.scan() {
        Ok(v) => v,
        Err(e) => {
            let msg = format!("rgx32: tv-inspect: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };

    let active_count = locs.iter().filter(|l| !l.is_deleted()).count();
    let payload_total: u64 = head.packs.iter().map(|p| p.content_len).sum();
    let out = format!(
        "Tesla Valve Store: {}\n  manifest_version: {}\n  generation: {}\n  packs: {}\n  files: {} active / {} total\n  payload_bytes: {}\n",
        clean_store,
        MANIFEST_VERSION,
        head.generation,
        head.packs.len(),
        active_count,
        locs.len(),
        payload_total,
    );
    stdout_write(out.as_bytes());
    for p in &head.packs {
        let line = format!(
            "  pack {}: {} ({} files, {} bytes, crc32=0x{:08x})\n",
            p.pack_id, p.filename, p.file_count, p.content_len, p.content_crc32
        );
        stdout_write(line.as_bytes());
    }
    stdout_flush();
    0
}

pub fn search_store(store_dir: &str, opts: &mut RgxOpts, searcher: &CompiledSearcher) -> i32 {
    let clean_store = store_dir.replace('/', "\\");
    let raw = match load_raw_manifest(&clean_store) {
        Ok(r) => r,
        Err(e) => {
            let msg = format!("rgx32: tv: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };
    let (head, locs) = match raw.scan() {
        Ok(v) => v,
        Err(e) => {
            let msg = format!("rgx32: tv: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };

    let query_pat: String = if opts.fixed_strings {
        let escaped = regex::escape(opts.pattern.as_bytes());
        String::from_utf8_lossy(&escaped).into_owned()
    } else {
        opts.pattern.clone()
    };
    let ngram_query = if opts.invert_match {
        None
    } else {
        query_sig512(&query_pat, opts.ignore_case)
    };

    let tv_cfg = SearchConfig {
        threads: 1,
        start_threads: Some(1),
        widen: false,
        read_mode: ReadMode::Buffered,
        packs_per_thread: 1,
        line_numbers: opts.line_number,
        count_only: opts.count_only,
        before_context: 0,
        after_context: 0,
        engine: EngineMode::Rgx,
        buffer_capacity: None,
        validate_freshness: false,
        search_binary: opts.search_binary,
        max_file_size: None,
        unmap: Unmap::Explicit,
        extract_fp: None,
        ngram_query,
    };

    let (active, _empty) = split_locs(&locs, &tv_cfg);
    let (surviving, _pruned) = prune_by_ngram(active, &locs, tv_cfg.ngram_query.as_ref(), false);
    let plan = PackPlan::build(Arc::new(raw), &head, Arc::new(locs), &surviving);

    let mut pack_files: Vec<Option<DosFile>> = Vec::with_capacity(head.packs.len());
    for _ in 0..head.packs.len() {
        pack_files.push(None);
    }
    let mut unit_buf: Vec<u8> = Vec::new();

    for unit in &plan.units {
        let pidx = unit.pack as usize;
        if pidx >= head.packs.len() {
            continue;
        }

        if pack_files[pidx].is_none() {
            let ppath = join_dos_path(&clean_store, &head.packs[pidx].filename);
            let mut pf = match DosFile::open_rb(&ppath) {
                Some(f) => f,
                None => {
                    let msg = format!("rgx32: tv: cannot open pack {}\n", ppath);
                    stderr_write(msg.as_bytes());
                    return 2;
                }
            };
            let mut hdr = [0u8; PackHeader::SIZE];
            if pf.read(&mut hdr) != PackHeader::SIZE || PackHeader::decode(&hdr).is_err() {
                let msg = format!("rgx32: tv: invalid pack header in {}\n", ppath);
                stderr_write(msg.as_bytes());
                return 2;
            }
            pack_files[pidx] = Some(pf);
        }

        let pf = pack_files[pidx].as_mut().unwrap();
        let read_off = (PackHeader::SIZE as u64 + unit.start) as i32;
        if !pf.seek_set(read_off) {
            stderr_write(b"rgx32: tv: pack seek failed\n");
            return 2;
        }
        let ulen = unit.len as usize;
        unit_buf.resize(ulen, 0);
        let mut got_total = 0usize;
        while got_total < ulen {
            let n = pf.read(&mut unit_buf[got_total..]);
            if n == 0 {
                break;
            }
            got_total += n;
        }

        for &fi in &plan.files[unit.first as usize..unit.last as usize] {
            let loc = &plan.locs[fi as usize];
            let rel_start = (loc.offset - unit.start) as usize;
            let rel_end = (rel_start + loc.length as usize).min(got_total);
            if rel_start > rel_end {
                continue;
            }
            let rel_path = match plan.raw.path_of(loc) {
                Ok(p) => p,
                Err(_) => continue,
            };
            if searcher.search_slice(opts, &rel_path, &unit_buf[rel_start..rel_end]) {
                opts.match_found = true;
            }
        }
    }

    stdout_flush();
    if opts.match_found {
        0
    } else {
        1
    }
}
