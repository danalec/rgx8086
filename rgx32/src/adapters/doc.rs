// SPDX-License-Identifier: Apache-2.0

//! Document & help adapters: RTF, WordStar, WordPerfect, MS Word DOS, Norton Guides,
//! ANSI/NFO/DIZ (+ SAUCE), and WinHelp 3.1 (.HLP B+ tree + Zeck LZ77).

use alloc::vec::Vec;

use super::{rd16, rd32, trim_ascii_field};

fn is_rtf_skip_dest(word: &[u8]) -> bool {
    const SKIPS: &[&[u8]] = &[
        b"fonttbl",
        b"colortbl",
        b"stylesheet",
        b"info",
        b"pict",
        b"object",
        b"fldinst",
        b"header",
        b"footer",
        b"headerl",
        b"headerr",
        b"headerf",
        b"footerl",
        b"footerr",
        b"footerf",
        b"footnote",
        b"themedata",
        b"colorschememapping",
        b"datastore",
        b"latentstyles",
        b"xmlopen",
    ];
    SKIPS.iter().any(|&s| s == word)
}

fn hex_val(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(10 + (c - b'a')),
        b'A'..=b'F' => Some(10 + (c - b'A')),
        _ => None,
    }
}

pub fn extract_rtf(raw: &[u8]) -> Vec<u8> {
    #[derive(Clone, Copy)]
    enum State {
        Text,
        Esc,
        Word,
        Param,
        Hex1,
        Hex2,
    }

    let mut out = Vec::with_capacity(raw.len() / 2);
    let mut state = State::Text;
    let mut depth: i32 = 0;
    let mut skip_depth: i32 = -1;
    let mut after_brace = false;
    let mut word = [0u8; 32];
    let mut wlen = 0usize;
    let mut hex_hi = 0u8;

    for &c in raw {
        loop {
            let mut reprocess = false;
            match state {
                State::Text => match c {
                    b'{' => {
                        depth += 1;
                        after_brace = true;
                    }
                    b'}' => {
                        if skip_depth == depth {
                            skip_depth = -1;
                        }
                        if depth > 0 {
                            depth -= 1;
                        }
                        after_brace = false;
                    }
                    b'\\' => {
                        state = State::Esc;
                    }
                    _ => {
                        after_brace = false;
                        if skip_depth < 0 && c != b'\r' && c != b'\n' {
                            out.push(c);
                        }
                    }
                },
                State::Esc => {
                    if c == b'*' {
                        if after_brace && skip_depth < 0 {
                            skip_depth = depth;
                        }
                        after_brace = false;
                        state = State::Text;
                    } else if c == b'\'' {
                        after_brace = false;
                        state = State::Hex1;
                    } else if c.is_ascii_alphabetic() {
                        after_brace = false;
                        wlen = 0;
                        word[wlen] = c;
                        wlen += 1;
                        state = State::Word;
                    } else {
                        after_brace = false;
                        if skip_depth < 0 {
                            match c {
                                b'\\' | b'{' | b'}' => out.push(c),
                                b'~' => out.push(b' '),
                                b'_' | b'-' => out.push(b'-'),
                                b'\r' | b'\n' => out.push(b'\n'),
                                _ => {}
                            }
                        }
                        state = State::Text;
                    }
                }
                State::Word => {
                    if c.is_ascii_alphabetic() {
                        if wlen < word.len() {
                            word[wlen] = c;
                            wlen += 1;
                        }
                    } else {
                        let w = &word[..wlen];
                        if skip_depth < 0 {
                            if is_rtf_skip_dest(w) {
                                skip_depth = depth;
                            } else if w == b"par" || w == b"line" {
                                out.push(b'\n');
                            } else if w == b"tab" {
                                out.push(b'\t');
                            }
                        }
                        if c == b'-' || c.is_ascii_digit() {
                            state = State::Param;
                        } else if c == b' ' {
                            state = State::Text;
                        } else {
                            state = State::Text;
                            reprocess = true;
                        }
                    }
                }
                State::Param => {
                    if c.is_ascii_digit() {
                        // consume
                    } else if c == b' ' {
                        state = State::Text;
                    } else {
                        state = State::Text;
                        reprocess = true;
                    }
                }
                State::Hex1 => {
                    if let Some(hv) = hex_val(c) {
                        hex_hi = hv;
                        state = State::Hex2;
                    } else {
                        state = State::Text;
                        reprocess = true;
                    }
                }
                State::Hex2 => {
                    if let Some(lv) = hex_val(c) {
                        let val = (hex_hi << 4) | lv;
                        if skip_depth < 0 && val != 0 {
                            out.push(val);
                        }
                        state = State::Text;
                    } else {
                        state = State::Text;
                        reprocess = true;
                    }
                }
            }
            if !reprocess {
                break;
            }
        }
    }
    out
}

pub fn extract_wordstar(raw: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(raw.len());
    let mut at_sol = true;
    let mut skip_line = false;
    let mut last_was_cr = false;

    for &b in raw {
        let c = b & 0x7F;
        if c == 0x1A {
            break;
        }
        if c == b'\n' && last_was_cr {
            last_was_cr = false;
            continue;
        }
        last_was_cr = c == b'\r';

        if c == b'\r' || c == b'\n' {
            if !skip_line {
                out.push(b'\n');
            }
            at_sol = true;
            skip_line = false;
            continue;
        }

        if at_sol {
            at_sol = false;
            if c == b'.' {
                skip_line = true;
                continue;
            }
        }

        if !skip_line && (c == b'\t' || c >= 0x20) {
            out.push(c);
        }
    }
    out
}

pub fn extract_wordperfect(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 16 || &raw[..4] != b"\xFFWPC" {
        return None;
    }
    let doc_offset = rd32(&raw[4..8]) as usize;
    let major = raw[10];
    let encrypted = rd16(&raw[12..14]);
    if doc_offset < 16 || doc_offset > raw.len() || encrypted != 0 {
        return None;
    }

    let body = &raw[doc_offset..];
    let mut out = Vec::with_capacity(body.len());
    let mut i = 0usize;

    if major < 2 {
        while i < body.len() {
            let b = body[i];
            i += 1;
            match b {
                0x20..=0x7E => out.push(b),
                0x80 | 0x0D => out.push(b' '),
                0x0A | 0x0C | 0x8C => out.push(b'\n'),
                0x09 => out.push(b'\t'),
                0xA9 | 0xAA => out.push(b'-'),
                0xC0 => {
                    if i + 3 <= body.len() {
                        let ch = body[i];
                        let set = body[i + 1];
                        i += 3;
                        if set == 0 && (0x20..=0x7E).contains(&ch) {
                            out.push(ch);
                        }
                    } else {
                        break;
                    }
                }
                0xC1 => {
                    i = i.saturating_add(8).min(body.len());
                    out.push(b'\t');
                }
                0xC2 => {
                    i = i.saturating_add(10).min(body.len());
                    out.push(b' ');
                }
                0xC3 | 0xC4 => {
                    i = i.saturating_add(2).min(body.len());
                }
                0xC5..=0xCF => {
                    let mut tries = 0usize;
                    while tries < 16 && i < body.len() {
                        let nx = body[i];
                        i += 1;
                        if nx == b {
                            break;
                        }
                        tries += 1;
                    }
                }
                0xD0..=0xFF => {
                    if i + 3 <= body.len() {
                        let flen = rd16(&body[i + 1..i + 3]) as usize;
                        i += 3;
                        i = i.saturating_add(flen).min(body.len());
                    } else {
                        break;
                    }
                }
                _ => {}
            }
        }
    } else {
        while i < body.len() {
            let b = body[i];
            i += 1;
            match b {
                0x20..=0x7E => out.push(b),
                0x80 | 0xCD => out.push(b' '),
                0xCC => out.push(b'\n'),
                0x09 => out.push(b'\t'),
                0xD0..=0xEF => {
                    if i + 3 <= body.len() {
                        let total = rd16(&body[i + 1..i + 3]) as usize;
                        i += 3;
                        if total > 4 {
                            i = i.saturating_add(total - 4).min(body.len());
                        }
                    } else {
                        break;
                    }
                }
                0xF0 => {
                    if i + 3 <= body.len() {
                        let ch = body[i];
                        let set = body[i + 1];
                        i += 3;
                        if set == 0 && (0x20..=0x7E).contains(&ch) {
                            out.push(ch);
                        }
                    } else {
                        break;
                    }
                }
                _ => {}
            }
        }
    }

    Some(out)
}

pub fn extract_msword_dos(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 128 || &raw[..4] != b"\x31\xBE\x00\x00" {
        return None;
    }
    let fc_mac = (rd32(&raw[14..18]) as usize).min(raw.len());
    if fc_mac <= 0x80 {
        return None;
    }

    let body = &raw[0x80..fc_mac];
    let mut out = Vec::with_capacity(body.len());
    let mut last_cr = false;

    for &b in body {
        if b == b'\n' && last_cr {
            last_cr = false;
            continue;
        }
        last_cr = b == b'\r';

        if b == b'\r' || b == b'\n' || b == 0x0B || b == 0x0C {
            out.push(b'\n');
        } else if b == b'\t' {
            out.push(b'\t');
        } else if b == 0xA0 {
            out.push(b' ');
        } else if (0x20..=0x7E).contains(&b) {
            out.push(b);
        }
    }
    Some(out)
}

pub fn extract_norton_guide(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 378 || &raw[..2] != b"NG" {
        return None;
    }

    let mut out = Vec::with_capacity(raw.len());
    let title = trim_ascii_field(&raw[8..48]);
    if !title.is_empty() {
        out.extend_from_slice(b"Title: ");
        out.extend_from_slice(&title);
        out.push(b'\n');
    }
    for k in 0..5 {
        let off = 48 + k * 66;
        let line = trim_ascii_field(&raw[off..off + 66]);
        if !line.is_empty() {
            out.extend_from_slice(&line);
            out.push(b'\n');
        }
    }

    let mut pos = 378usize;
    while pos + 4 <= raw.len() {
        let rec_type = rd16(&raw[pos..pos + 2]);
        let rec_size = rd16(&raw[pos + 2..pos + 4]) as usize;
        pos += 4;
        if rec_type == 5 {
            break;
        }
        if rec_type == 0 || rec_type == 1 {
            if pos + 22 > raw.len() {
                break;
            }
            let nlines = rd16(&raw[pos..pos + 2]) as usize;
            pos += 22;
            if rec_type == 0 {
                pos = pos.saturating_add(nlines * 6);
            }
            let end = pos.saturating_add(rec_size).min(raw.len());
            while pos < end {
                let b = raw[pos] ^ 0x1A;
                pos += 1;
                if b == 0x00 {
                    out.push(b'\n');
                } else if b == 0xFF {
                    if pos < end {
                        let cnt = raw[pos] ^ 0x1A;
                        pos += 1;
                        for _ in 0..cnt {
                            out.push(b' ');
                        }
                    }
                } else if b == b'^' {
                    if pos < end {
                        let c2 = raw[pos] ^ 0x1A;
                        pos += 1;
                        if c2 == b'A' || c2 == b'a' {
                            pos = pos.saturating_add(2).min(end);
                        } else if matches!(c2, b'B' | b'b' | b'N' | b'n' | b'R' | b'r' | b'U' | b'u') {
                            // consumed attribute flag
                        } else if c2 == b'^' {
                            out.push(b'^');
                        } else if (0x20..=0x7E).contains(&c2) {
                            out.push(b'^');
                            out.push(c2);
                        }
                    }
                } else if b == b'\t' || (0x20..=0x7E).contains(&b) {
                    out.push(b);
                }
            }
        } else if rec_type == 2 {
            pos = pos.saturating_add(rec_size);
        } else {
            break;
        }
    }

    Some(out)
}

pub fn extract_ansi(raw: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(raw.len());
    let mut i = 0usize;
    let mut last_cr = false;
    let mut last_was_space = true;
    let mut last_was_nl = true;

    while i < raw.len() {
        let b = raw[i];
        i += 1;
        if b == 0x1A {
            if i + 128 <= raw.len() && &raw[i..i + 7] == b"SAUCE00" {
                let sauce = &raw[i..i + 128];
                let f1 = trim_ascii_field(&sauce[7..42]);
                let f2 = trim_ascii_field(&sauce[42..62]);
                let f3 = trim_ascii_field(&sauce[62..82]);
                if !last_was_nl {
                    out.push(b'\n');
                }
                if !f1.is_empty() || !f2.is_empty() || !f3.is_empty() {
                    out.extend_from_slice(b"SAUCE: ");
                    out.extend_from_slice(&f1);
                    out.extend_from_slice(b" | ");
                    out.extend_from_slice(&f2);
                    out.extend_from_slice(b" | ");
                    out.extend_from_slice(&f3);
                    out.push(b'\n');
                }
            }
            break;
        }

        if b == 0x1B {
            if i < raw.len() {
                if raw[i] == b'[' {
                    i += 1;
                    while i < raw.len() {
                        let cb = raw[i];
                        i += 1;
                        if (0x40..=0x7E).contains(&cb) {
                            if cb == b'C' && !last_was_space {
                                out.push(b' ');
                                last_was_space = true;
                                last_was_nl = false;
                            }
                            break;
                        }
                    }
                } else {
                    i += 1;
                }
            }
            last_cr = false;
            continue;
        }

        if b == b'\n' && last_cr {
            last_cr = false;
            continue;
        }
        last_cr = b == b'\r';

        if b == b'\r' || b == b'\n' {
            out.push(b'\n');
            last_was_nl = true;
            last_was_space = true;
        } else if b == b'\t' {
            out.push(b'\t');
            last_was_nl = false;
            last_was_space = true;
        } else if (0x20..=0x7E).contains(&b) {
            out.push(b);
            last_was_nl = false;
            last_was_space = b == b' ';
        } else if b >= 0x80 && !last_was_space {
            out.push(b' ');
            last_was_nl = false;
            last_was_space = true;
        }
    }
    out
}

/* --- WinHelp 3.1 (.HLP) B+ tree + Zeck LZ77 --- */

fn decompress_zeck(src: &[u8], out: &mut Vec<u8>) {
    let mut i = 0usize;
    while i < src.len() {
        let flags = src[i];
        i += 1;
        for bit in 0..8 {
            if i >= src.len() {
                break;
            }
            if (flags & (1 << bit)) == 0 {
                out.push(src[i]);
                i += 1;
            } else {
                if i + 2 > src.len() {
                    break;
                }
                let w = rd16(&src[i..i + 2]);
                i += 2;
                let dist = ((w >> 4) as usize) + 1;
                let len = ((w & 0x0F) as usize) + 3;
                if dist <= out.len() {
                    for _ in 0..len {
                        let b = out[out.len() - dist];
                        out.push(b);
                    }
                }
            }
        }
    }
}

fn hlp_find_btree_entries(
    raw: &[u8],
    dir_start: usize,
) -> Option<(Option<usize>, Option<usize>)> {
    if dir_start + 9 + 38 > raw.len() {
        return None;
    }
    let bh = dir_start + 9;
    if rd16(&raw[bh..bh + 2]) != 0x293B {
        return None;
    }
    let page_size = rd16(&raw[bh + 4..bh + 6]) as usize;
    let root_page = rd16(&raw[bh + 26..bh + 28]) as usize;
    let total_pages = rd16(&raw[bh + 30..bh + 32]) as usize;
    let nlevels = rd16(&raw[bh + 32..bh + 34]) as usize;
    if page_size < 64 || total_pages == 0 || root_page >= total_pages {
        return None;
    }
    let pages_base = bh + 38;
    if pages_base + total_pages * page_size > raw.len() {
        return None;
    }

    let mut page = root_page;
    for _lvl in 1..nlevels {
        let po = pages_base + page * page_size;
        if po + 8 > raw.len() {
            return None;
        }
        page = rd16(&raw[po + 6..po + 8]) as usize;
        if page >= total_pages {
            return None;
        }
    }

    let mut sys_off = None;
    let mut topic_off = None;
    let mut visited = 0usize;
    while visited < total_pages {
        visited += 1;
        let po = pages_base + page * page_size;
        if po + 8 > raw.len() {
            break;
        }
        let nentries = rd16(&raw[po + 2..po + 4]) as usize;
        let next_page = i16::from_le_bytes([raw[po + 6], raw[po + 7]]);
        let mut p = po + 8;
        let page_end = po + page_size;
        for _ in 0..nentries {
            let kstart = p;
            while p < page_end && raw[p] != 0 {
                p += 1;
            }
            if p + 5 > page_end {
                break;
            }
            let key = &raw[kstart..p];
            p += 1;
            let off = rd32(&raw[p..p + 4]) as usize;
            p += 4;
            if key == b"|SYSTEM" {
                sys_off = Some(off);
            } else if key == b"|TOPIC" {
                topic_off = Some(off);
            }
        }
        if next_page < 0 {
            break;
        }
        page = next_page as usize;
    }

    Some((sys_off, topic_off))
}

pub fn extract_winhelp(raw: &[u8]) -> Option<Vec<u8>> {
    if raw.len() < 16 || &raw[..4] != b"\x3F\x5F\x03\x00" {
        return None;
    }
    let dir_start = rd32(&raw[4..8]) as usize;
    let (sys_off_opt, topic_off_opt) = hlp_find_btree_entries(raw, dir_start)?;
    let mut out = Vec::with_capacity(raw.len() / 2);
    let mut topic_blk_sz = 4096usize;
    let mut zeck_compressed = false;

    if let Some(sys_off) = sys_off_opt {
        if sys_off + 9 + 12 <= raw.len() {
            let used = rd32(&raw[sys_off + 4..sys_off + 8]) as usize;
            let sbase = sys_off + 9;
            let send = sbase.saturating_add(used).min(raw.len());
            if sbase + 12 <= send && rd16(&raw[sbase..sbase + 2]) == 0x036C {
                let minor = rd16(&raw[sbase + 2..sbase + 4]);
                let flags = rd16(&raw[sbase + 10..sbase + 12]);
                zeck_compressed = (flags & 4) != 0 || (flags & 8) != 0;
                topic_blk_sz = if (flags & 8) != 0 || flags == 0 {
                    2048
                } else {
                    4096
                };

                let mut p = sbase + 12;
                if minor <= 16 {
                    let t = trim_ascii_field(&raw[p..send]);
                    if !t.is_empty() {
                        out.extend_from_slice(b"Title: ");
                        out.extend_from_slice(&t);
                        out.push(b'\n');
                    }
                } else {
                    while p + 4 <= send {
                        let rtype = rd16(&raw[p..p + 2]);
                        let rlen = rd16(&raw[p + 2..p + 4]) as usize;
                        p += 4;
                        if p + rlen > send {
                            break;
                        }
                        if rtype == 1 {
                            let t = trim_ascii_field(&raw[p..p + rlen]);
                            if !t.is_empty() {
                                out.extend_from_slice(b"Title: ");
                                out.extend_from_slice(&t);
                                out.push(b'\n');
                            }
                        } else if rtype == 2 {
                            let c = trim_ascii_field(&raw[p..p + rlen]);
                            if !c.is_empty() {
                                out.extend_from_slice(b"Copyright: ");
                                out.extend_from_slice(&c);
                                out.push(b'\n');
                            }
                        }
                        p += rlen;
                    }
                }
            }
        }
    }

    if let Some(topic_off) = topic_off_opt {
        if topic_off + 9 <= raw.len() {
            let used = rd32(&raw[topic_off + 4..topic_off + 8]) as usize;
            let tbase = topic_off + 9;
            let tend = tbase.saturating_add(used).min(raw.len());
            let mut topic_stream = Vec::new();
            let mut blk_off = tbase;
            while blk_off + 12 <= tend {
                let blk_end = (blk_off + topic_blk_sz).min(tend);
                let payload = &raw[blk_off + 12..blk_end];
                if zeck_compressed {
                    decompress_zeck(payload, &mut topic_stream);
                } else {
                    topic_stream.extend_from_slice(payload);
                }
                blk_off += topic_blk_sz;
            }

            let mut lpos = 0usize;
            while lpos + 21 <= topic_stream.len() {
                let bsize = rd32(&topic_stream[lpos..lpos + 4]) as usize;
                let data_len1 = rd32(&topic_stream[lpos + 16..lpos + 20]) as usize;
                let rec_type = topic_stream[lpos + 20];
                if bsize < 21 || lpos + bsize > topic_stream.len() {
                    break;
                }
                if (rec_type == 0x20 || rec_type == 0x02) && data_len1 <= bsize {
                    let text_start = lpos + data_len1.max(21);
                    let text_end = lpos + bsize;
                    if text_start < text_end {
                        let mut wrote = false;
                        for &b in &topic_stream[text_start..text_end] {
                            if b == 0 {
                                if wrote {
                                    out.push(b'\n');
                                    wrote = false;
                                }
                            } else if (0x20..=0x7E).contains(&b) || b == b'\t' {
                                out.push(b);
                                wrote = true;
                            }
                        }
                        if wrote {
                            out.push(b'\n');
                        }
                    }
                }
                lpos += bsize;
            }
        }
    }

    Some(out)
}
