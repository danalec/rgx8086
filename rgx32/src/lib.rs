// SPDX-License-Identifier: Apache-2.0

//! rgx32: 32-bit protected-mode DOS frontend over `rgx-core`.

#![no_std]

extern crate alloc;

mod adapters;
mod dos;
mod search;
mod tv;
mod walk;

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use core::ffi::CStr;

use dos::{stderr_write, stdout_flush, stdout_write};
use search::{CompiledSearcher, RgxOpts, RGX32_VERSION};

fn print_version() {
    let msg = format!(
        "rgx32 {} (32-bit DOS i486 / rgx-core + Tesla Valve)\n",
        RGX32_VERSION
    );
    stdout_write(msg.as_bytes());
    stdout_flush();
}

fn print_help() {
    let msg = b"Usage: RGX32 [OPTIONS] PATTERN [PATH...]\n\
       RGX32 --tv STORE [OPTIONS] PATTERN\n\
       RGX32 --tv-build STORE SRC_DIR\n\
       RGX32 --tv-inspect STORE\n\n\
Options:\n\
  -i, --ignore-case           Case-insensitive search\n\
  -F, --fixed-strings         Treat pattern as a literal string\n\
  -n, --line-number           Show 1-based line numbers\n\
  -c, --count                 Print count of matching lines per file\n\
  -l, --files-with-matches    Print only paths with matches\n\
  -v, --invert-match          Select non-matching lines\n\
  -w, --word-regexp           Match whole words only\n\
  -H, --with-filename         Always print file path\n\
  -h, --no-filename           Never print file path\n\
  -a, --text                  Search binary files\n\
      --no-adapters           Disable format adapters (DOC/TAB/ARC/BBS/SYS)\n\
      --tv STORE              Search a Tesla Valve pack store\n\
      --pack STORE            Alias for --tv STORE\n\
      --tv-build STORE SRC    Build a Tesla Valve pack store from SRC\n\
      --tv-inspect STORE      Inspect a Tesla Valve pack store manifest\n\
  -V, --version               Show version\n\
      --help                  Show this help\n";
    stdout_write(msg);
    stdout_flush();
}

fn apply_short_flag(opts: &mut RgxOpts, ch: u8) -> bool {
    match ch {
        b'i' => opts.ignore_case = true,
        b'F' => opts.fixed_strings = true,
        b'n' => opts.line_number = true,
        b'c' => opts.count_only = true,
        b'l' => opts.files_with_matches = true,
        b'v' => opts.invert_match = true,
        b'w' => opts.word_regexp = true,
        b'H' => opts.show_filename = 1,
        b'h' => opts.show_filename = 0,
        b'a' => opts.search_binary = true,
        _ => return false,
    }
    true
}

fn next_arg(argc: i32, argv: *const *const u8, idx: &mut i32) -> Option<String> {
    let next = *idx + 1;
    if next >= argc {
        return None;
    }
    let ptr = unsafe { *argv.offset(next as isize) };
    if ptr.is_null() {
        return None;
    }
    *idx = next;
    let arg_bytes = unsafe { CStr::from_ptr(ptr.cast()).to_bytes() };
    Some(String::from_utf8_lossy(arg_bytes).into_owned())
}

#[no_mangle]
pub extern "C" fn rgx32_main(argc: i32, argv: *const *const u8) -> i32 {
    let mut opts = RgxOpts::new();
    let mut paths: Vec<String> = Vec::new();
    let mut has_pattern = false;
    let mut end_of_flags = false;
    let mut tv_search_store: Option<String> = None;
    let mut tv_build_args: Option<(String, String)> = None;
    let mut tv_inspect_store: Option<String> = None;

    let mut i = 1;
    while i < argc {
        let ptr = unsafe { *argv.offset(i as isize) };
        if ptr.is_null() {
            i += 1;
            continue;
        }
        let arg_bytes = unsafe { CStr::from_ptr(ptr.cast()).to_bytes() };
        let arg = String::from_utf8_lossy(arg_bytes).into_owned();

        if !end_of_flags && arg == "--" {
            end_of_flags = true;
            i += 1;
            continue;
        }

        if !end_of_flags && arg.starts_with('-') && arg.len() > 1 {
            match arg.as_str() {
                "--help" => {
                    print_help();
                    return 0;
                }
                "--version" | "-V" => {
                    print_version();
                    return 0;
                }
                "--ignore-case" => {
                    opts.ignore_case = true;
                    i += 1;
                    continue;
                }
                "--fixed-strings" => {
                    opts.fixed_strings = true;
                    i += 1;
                    continue;
                }
                "--line-number" => {
                    opts.line_number = true;
                    i += 1;
                    continue;
                }
                "--count" => {
                    opts.count_only = true;
                    i += 1;
                    continue;
                }
                "--files-with-matches" => {
                    opts.files_with_matches = true;
                    i += 1;
                    continue;
                }
                "--invert-match" => {
                    opts.invert_match = true;
                    i += 1;
                    continue;
                }
                "--word-regexp" => {
                    opts.word_regexp = true;
                    i += 1;
                    continue;
                }
                "--with-filename" => {
                    opts.show_filename = 1;
                    i += 1;
                    continue;
                }
                "--no-filename" => {
                    opts.show_filename = 0;
                    i += 1;
                    continue;
                }
                "--text" => {
                    opts.search_binary = true;
                    i += 1;
                    continue;
                }
                "--no-adapters" => {
                    opts.no_adapters = true;
                    i += 1;
                    continue;
                }
                "--tv" | "--pack" => {
                    match next_arg(argc, argv, &mut i) {
                        Some(s) => tv_search_store = Some(s),
                        None => {
                            stderr_write(b"rgx32: missing store path after --tv\n");
                            return 2;
                        }
                    }
                    i += 1;
                    continue;
                }
                "--tv-inspect" => {
                    match next_arg(argc, argv, &mut i) {
                        Some(s) => tv_inspect_store = Some(s),
                        None => {
                            stderr_write(b"rgx32: missing store path after --tv-inspect\n");
                            return 2;
                        }
                    }
                    i += 1;
                    continue;
                }
                "--tv-build" => {
                    let s = match next_arg(argc, argv, &mut i) {
                        Some(v) => v,
                        None => {
                            stderr_write(b"rgx32: missing store path after --tv-build\n");
                            return 2;
                        }
                    };
                    let src = match next_arg(argc, argv, &mut i) {
                        Some(v) => v,
                        None => {
                            stderr_write(b"rgx32: missing source directory after --tv-build\n");
                            return 2;
                        }
                    };
                    tv_build_args = Some((s, src));
                    i += 1;
                    continue;
                }
                _ => {}
            }

            if arg.starts_with("--") {
                let msg = format!("rgx32: unknown option: {}\n", arg);
                stderr_write(msg.as_bytes());
                return 2;
            }

            for &ch in &arg.as_bytes()[1..] {
                if !apply_short_flag(&mut opts, ch) {
                    let msg = format!("rgx32: unknown option: -{}\n", ch as char);
                    stderr_write(msg.as_bytes());
                    return 2;
                }
            }
            i += 1;
            continue;
        }

        if !has_pattern {
            opts.pattern = arg;
            has_pattern = true;
        } else {
            paths.push(arg);
        }
        i += 1;
    }

    if let Some((store_dir, src_dir)) = tv_build_args {
        return tv::build_store(&store_dir, &src_dir);
    }

    if let Some(store_dir) = tv_inspect_store {
        return tv::inspect_store(&store_dir);
    }

    if !has_pattern {
        stderr_write(b"rgx32: missing pattern (try --help)\n");
        return 2;
    }

    if let Some(store_dir) = tv_search_store {
        if opts.show_filename == -1 {
            opts.show_filename = 1;
        }
        let searcher = match CompiledSearcher::compile(&opts) {
            Ok(s) => s,
            Err(e) => {
                let msg = format!("rgx32: regex error: {}\n", e);
                stderr_write(msg.as_bytes());
                return 2;
            }
        };
        return tv::search_store(&store_dir, &mut opts, &searcher);
    }

    if paths.is_empty() {
        paths.push(String::from("."));
    }

    if opts.show_filename == -1 {
        if paths.len() > 1 {
            opts.show_filename = 1;
        } else {
            opts.show_filename = match walk::walk_target_is_dir(&paths[0]) {
                Some(true) => 1,
                _ => 0,
            };
        }
    }

    let searcher = match CompiledSearcher::compile(&opts) {
        Ok(s) => s,
        Err(e) => {
            let msg = format!("rgx32: regex error: {}\n", e);
            stderr_write(msg.as_bytes());
            return 2;
        }
    };

    for p in &paths {
        walk::walk_path(&mut opts, &searcher, p);
    }

    stdout_flush();
    if opts.had_error {
        2
    } else if opts.match_found {
        0
    } else {
        1
    }
}
