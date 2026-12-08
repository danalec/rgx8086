# rgx32 — 32-bit Protected-Mode DOS Tier (486+ / CauseWay DPMI)

`rgx32` is the 32-bit protected-mode DOS sibling of `rgx16`. It compiles the real
`rgx-core` engine (`#![no_std]` + `alloc`) in Rust and links it into a single
standalone CauseWay DOS executable (`RGX32.EXE`).

## How It Builds & Runs

1. **Core Engine Reuse (`rgx-core`)**:
   - Built with Rust nightly (`-Z build-std=core,alloc,compiler_builtins`)
     against the custom `i586-unknown-dos.json` ELF32 (`i486`) target.
   - All `x86_64` SIMD probes in `rgx-core/src/detect.rs` are gated on
     `#[cfg(target_arch = "x86_64")]` and fall back cleanly to scalar/SWAR on
     32-bit x86, while keeping `ByteRegex` + `Searcher::with_candidates`
     prefiltering and `rgx_core::zip::ZipReader` intact.
2. **486+ / DOSBox Compatibility (`i486` + 64-bit Atomic Shims)**:
   - `rgx-core`'s `Searcher` maintains `AtomicU64` counters (`skipped`,
     `jumped`, `jumped_lines`). Targeting `"cpu": "i486"` avoids emitting
     Pentium `cmpxchg8b` instructions (which 486 hardware and DOSBox 0.74-3 do
     not support) and lowers them to `__atomic_*_8` libcalls satisfied in
     single-threaded DOS by `src/dos.rs`.
3. **CauseWay Extender + Watcom C Shim (`c/dos_shim.c`)**:
   - Rust compiles a static library (`librgx32.a`), combined via `ld -m elf_i386 -r`,
     with ELF32 `R_386_PLT32` relocations normalized to `R_386_PC32` by
     `fix_relocs.py` so Open Watcom `wlink system causeway` links it directly
     with `c/dos_shim.c` and embeds `cwstub.exe`.
   - `RGX32.EXE` requires no external `CWSDPMI.EXE` file at runtime.
