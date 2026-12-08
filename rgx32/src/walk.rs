// SPDX-License-Identifier: Apache-2.0

//! Explicit-stack DOS directory walker matching `rgx16` path rules.

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;

use crate::adapters;
use crate::dos::{
    stderr_write, FindIter, ATTR_ARCH, ATTR_HIDDEN, ATTR_NORMAL, ATTR_RDONLY, ATTR_SUBDIR,
    ATTR_SYSTEM,
};
use crate::search::{CompiledSearcher, RgxOpts};

const WALK_MAX_DEPTH: usize = 32;

fn normalize_path(src: &str) -> String {
    let mut s: String = src
        .chars()
        .map(|c| if c == '/' { '\\' } else { c })
        .collect();
    while s.len() > 1 && s.ends_with('\\') {
        let bytes = s.as_bytes();
        if bytes.len() == 3 && bytes[1] == b':' {
            break;
        }
        s.pop();
    }
    s
}

fn is_root_or_dot(p: &str) -> bool {
    if p == "." || p == ".." || p == "\\" {
        return true;
    }
    let b = p.as_bytes();
    if b.len() == 2 && b[1] == b':' {
        return true;
    }
    if b.len() == 3 && b[1] == b':' && b[2] == b'\\' {
        return true;
    }
    false
}

fn join_path(dir: &str, name: &str) -> String {
    if dir == "." {
        return String::from(name);
    }
    let mut out = String::with_capacity(dir.len() + name.len() + 1);
    out.push_str(dir);
    if !dir.ends_with('\\') && !dir.ends_with(':') {
        out.push('\\');
    }
    out.push_str(name);
    out
}

pub fn walk_target_is_dir(target: &str) -> Option<bool> {
    let norm = normalize_path(target);
    if is_root_or_dot(&norm) {
        return Some(true);
    }
    let mut it = FindIter::new();
    let (attrib, _) = it.first(
        &norm,
        ATTR_NORMAL | ATTR_RDONLY | ATTR_HIDDEN | ATTR_SYSTEM | ATTR_ARCH | ATTR_SUBDIR,
    )?;
    Some((attrib & ATTR_SUBDIR) != 0)
}

fn run_file(opts: &mut RgxOpts, searcher: &CompiledSearcher, path: &str) {
    match adapters::search_file(opts, searcher, path) {
        Ok(true) => opts.match_found = true,
        Ok(false) => {}
        Err(()) => {
            let msg = format!("rgx32: cannot open {}\n", path);
            stderr_write(msg.as_bytes());
            opts.had_error = true;
        }
    }
}

struct WalkFrame {
    dir: String,
    iter: FindIter,
    started: bool,
}

pub fn walk_path(opts: &mut RgxOpts, searcher: &CompiledSearcher, target: &str) {
    let norm = normalize_path(target);
    match walk_target_is_dir(&norm) {
        None => {
            let msg = format!("rgx32: {}: no such file or directory\n", target);
            stderr_write(msg.as_bytes());
            opts.had_error = true;
            return;
        }
        Some(false) => {
            run_file(opts, searcher, &norm);
            return;
        }
        Some(true) => {}
    }

    let mut stack: Vec<WalkFrame> = Vec::new();
    stack.push(WalkFrame {
        dir: norm,
        iter: FindIter::new(),
        started: false,
    });

    while !stack.is_empty() {
        let top = stack.len() - 1;
        let next = if !stack[top].started {
            let pat = join_path(&stack[top].dir, "*.*");
            stack[top].started = true;
            stack[top]
                .iter
                .first(&pat, ATTR_NORMAL | ATTR_RDONLY | ATTR_ARCH | ATTR_SUBDIR)
        } else {
            stack[top].iter.next()
        };

        let (attrib, raw_name) = match next {
            Some(entry) => entry,
            None => {
                stack.pop();
                continue;
            }
        };

        let name = match core::str::from_utf8(&raw_name) {
            Ok(s) => s,
            Err(_) => continue,
        };
        if name == "." || name == ".." {
            continue;
        }

        let child = join_path(&stack[top].dir, name);
        if (attrib & ATTR_SUBDIR) != 0 {
            if stack.len() < WALK_MAX_DEPTH {
                stack.push(WalkFrame {
                    dir: child,
                    iter: FindIter::new(),
                    started: false,
                });
            }
        } else {
            run_file(opts, searcher, &child);
        }
    }
}

pub fn collect_files(target: &str) -> Result<Vec<String>, String> {
    let norm = normalize_path(target);
    let mut out = Vec::new();
    match walk_target_is_dir(&norm) {
        None => return Err(format!("{}: no such file or directory", target)),
        Some(false) => {
            out.push(norm);
            return Ok(out);
        }
        Some(true) => {}
    }

    let mut stack: Vec<WalkFrame> = Vec::new();
    stack.push(WalkFrame {
        dir: norm,
        iter: FindIter::new(),
        started: false,
    });

    while !stack.is_empty() {
        let top = stack.len() - 1;
        let next = if !stack[top].started {
            let pat = join_path(&stack[top].dir, "*.*");
            stack[top].started = true;
            stack[top]
                .iter
                .first(&pat, ATTR_NORMAL | ATTR_RDONLY | ATTR_ARCH | ATTR_SUBDIR)
        } else {
            stack[top].iter.next()
        };

        let (attrib, raw_name) = match next {
            Some(entry) => entry,
            None => {
                stack.pop();
                continue;
            }
        };

        let name = match core::str::from_utf8(&raw_name) {
            Ok(s) => s,
            Err(_) => continue,
        };
        if name == "." || name == ".." {
            continue;
        }

        let child = join_path(&stack[top].dir, name);
        if (attrib & ATTR_SUBDIR) != 0 {
            if stack.len() < WALK_MAX_DEPTH {
                stack.push(WalkFrame {
                    dir: child,
                    iter: FindIter::new(),
                    started: false,
                });
            }
        } else {
            out.push(child);
        }
    }

    out.sort();
    Ok(out)
}
