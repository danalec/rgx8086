// SPDX-License-Identifier: Apache-2.0

//! Search configuration, pattern compilation, and buffered DOS Sink.

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use core::fmt;
use rgx_core::regex::{self, ByteRegex};
use rgx_core::searcher::{
    BinaryDetection, Config, LineBuffer, LineTerminator, Searcher, Sink, SinkContext, SinkFinish,
    SinkMatch,
};

use crate::dos::{self, DosFile};

pub const RGX32_VERSION: &str = "0.1.0";

pub struct RgxOpts {
    pub ignore_case: bool,
    pub fixed_strings: bool,
    pub line_number: bool,
    pub count_only: bool,
    pub files_with_matches: bool,
    pub invert_match: bool,
    pub word_regexp: bool,
    pub show_filename: i8, // -1 auto, 0 never (-h), 1 always (-H)
    pub search_binary: bool,
    pub no_adapters: bool,
    pub pattern: String,
    pub match_found: bool,
    pub had_error: bool,
}

impl RgxOpts {
    pub fn new() -> Self {
        Self {
            ignore_case: false,
            fixed_strings: false,
            line_number: false,
            count_only: false,
            files_with_matches: false,
            invert_match: false,
            word_regexp: false,
            show_filename: -1,
            search_binary: false,
            no_adapters: false,
            pattern: String::new(),
            match_found: false,
            had_error: false,
        }
    }
}

pub struct CompiledSearcher {
    regex: ByteRegex,
    cfg: Config,
}

impl CompiledSearcher {
    pub fn compile(opts: &RgxOpts) -> Result<Self, String> {
        let mut expr: Vec<u8> = if opts.fixed_strings {
            regex::escape(opts.pattern.as_bytes())
        } else {
            opts.pattern.as_bytes().to_vec()
        };

        if opts.word_regexp {
            let mut wrapped = Vec::with_capacity(expr.len() + 7);
            wrapped.extend_from_slice(b"\\b(?:");
            wrapped.extend_from_slice(&expr);
            wrapped.extend_from_slice(b")\\b");
            expr = wrapped;
        }

        let regex = ByteRegex::new_flags(&expr, opts.ignore_case)
            .map_err(|e| format!("{:?}", e))?;

        let mut cfg = Config::default();
        cfg.line_term = LineTerminator::default();
        cfg.binary = if opts.search_binary {
            BinaryDetection::None
        } else {
            BinaryDetection::Quit(0)
        };
        cfg.line_numbers = opts.line_number && !opts.count_only && !opts.files_with_matches;
        cfg.count = false;
        cfg.quiet = false;
        cfg.invert = opts.invert_match;
        cfg.bom_sniffing = false;

        Ok(Self { regex, cfg })
    }

    pub fn search_slice(&self, opts: &RgxOpts, display_path: &str, data: &[u8]) -> bool {
        let searcher = Searcher::with_candidates(&self.regex, &self.regex, self.cfg.clone());
        let mut sink = DosSink::new(opts, display_path);
        let _ = searcher.search_slice(data, &mut sink);
        sink.matched_any
    }

    pub fn search_file(&self, opts: &RgxOpts, display_path: &str, file: &mut DosFile) -> bool {
        let searcher = Searcher::with_candidates(&self.regex, &self.regex, self.cfg.clone());
        let mut line_buf = LineBuffer::new(&self.cfg);
        let mut sink = DosSink::new(opts, display_path);
        let mut reader = |buf: &mut [u8]| -> Result<usize, fmt::Error> {
            Ok(file.read(buf))
        };
        let _ = searcher.search_reader(&mut reader, &mut sink, &mut line_buf);
        sink.matched_any
    }
}

struct DosSink<'a> {
    opts: &'a RgxOpts,
    display_path: &'a str,
    match_count: u64,
    matched_any: bool,
    out_buf: Vec<u8>,
}

impl<'a> DosSink<'a> {
    fn new(opts: &'a RgxOpts, display_path: &'a str) -> Self {
        Self {
            opts,
            display_path,
            match_count: 0,
            matched_any: false,
            out_buf: Vec::with_capacity(8192),
        }
    }

    fn flush_buf(&mut self) {
        if !self.out_buf.is_empty() {
            dos::stdout_write(&self.out_buf);
            self.out_buf.clear();
        }
    }

    fn push_bytes(&mut self, b: &[u8]) {
        if self.out_buf.len() + b.len() > 8192 {
            self.flush_buf();
        }
        if b.len() > 8192 {
            dos::stdout_write(b);
        } else {
            self.out_buf.extend_from_slice(b);
        }
    }
}

fn push_u64(buf: &mut Vec<u8>, mut v: u64) {
    let mut tmp = [0u8; 24];
    let mut i = 0usize;
    if v == 0 {
        buf.push(b'0');
        return;
    }
    while v > 0 {
        tmp[i] = b'0' + (v % 10) as u8;
        v /= 10;
        i += 1;
    }
    while i > 0 {
        i -= 1;
        buf.push(tmp[i]);
    }
}

impl<'a> Sink for DosSink<'a> {
    type Error = fmt::Error;

    fn matched(&mut self, mat: &SinkMatch<'_>) -> Result<bool, Self::Error> {
        self.matched_any = true;
        self.match_count += 1;

        if self.opts.files_with_matches {
            return Ok(false);
        }
        if self.opts.count_only {
            return Ok(true);
        }

        let mut line = mat.bytes;
        if line.ends_with(b"\n") {
            line = &line[..line.len() - 1];
        }
        if line.ends_with(b"\r") {
            line = &line[..line.len() - 1];
        }

        let show_path = self.opts.show_filename == 1;
        let mut hdr = Vec::with_capacity(self.display_path.len() + 24);
        if show_path {
            hdr.extend_from_slice(self.display_path.as_bytes());
            hdr.push(b':');
        }
        if self.opts.line_number {
            push_u64(&mut hdr, mat.line_number.unwrap_or(0));
            hdr.push(b':');
        }
        self.push_bytes(&hdr);
        self.push_bytes(line);
        self.push_bytes(b"\n");
        Ok(true)
    }

    fn context(&mut self, _ctx: &SinkContext<'_>) -> Result<bool, Self::Error> {
        Ok(true)
    }

    fn finish(&mut self, _fin: &SinkFinish<'_>) -> Result<(), Self::Error> {
        if self.matched_any {
            if self.opts.files_with_matches {
                self.push_bytes(self.display_path.as_bytes());
                self.push_bytes(b"\n");
            } else if self.opts.count_only {
                let mut line = Vec::with_capacity(self.display_path.len() + 24);
                if self.opts.show_filename == 1 {
                    line.extend_from_slice(self.display_path.as_bytes());
                    line.push(b':');
                }
                push_u64(&mut line, self.match_count);
                line.push(b'\n');
                self.push_bytes(&line);
            }
        }
        self.flush_buf();
        Ok(())
    }
}
