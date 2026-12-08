# rgx8086 Architecture

`rgx8086` splits the DOS world into two complementary architectural tiers sharing one CLI vocabulary, exit-code contract (`0`/`1`/`2`), format-adapter semantics, and interoperable Tesla Valve pack-store format (`RGXTVM01` / `RGXTVP01`).

## 1. `rgx16`: 16-bit Real Mode (`8086` / `286`, 640 KB)

Real-mode DOS provides segmented 16-bit addressing (64 KB segment limit), no `rustc`/LLVM backend, and under 640 KB of conventional RAM.

- **Compiler & Memory Model**: Open Watcom 16-bit C (`-bt=dos -ml -0 -os -wx`), targeting the baseline 8086 instruction set in the Large memory model (`far` code and data pointers, keeping each allocation and static buffer <= 32 KB).
- **16-bit Integer Discipline**: `int` and `size_t` are 16-bit. All file sizes, byte offsets, and line counts use explicit `u32` (`unsigned long`); 512-bit Tesla Valve hashes and manifest offsets use `unsigned __int64` (`u64`).
- **Zero Whole-File Buffering**: Every file, adapter, and Tesla Valve pack streams incrementally in 2 KB chunks into `stream_feed()`, which splits lines into a bounded 1024-byte line buffer.
- **Regex Engine**: Single-pass linear-time Thompson NFA (`O(n * m)` worst case, no backtracking, zero heap allocation, fixed 256-state bitsets) alongside a dedicated `-F` literal scanner (case-sensitive and `-i`).
- **Modular "Many Flavors" Architecture (`rgx16/Makefile`)**:
  - Instead of exceeding 64 KB segments or 640 KB DOS RAM with one monolithic binary, shared buffers (`g_stream`, `g_iobuf[2048]`, `g_recbuf[4096]`, `g_disp[256]`) live in `adp_com.c` and link cleanly with only the needed family modules:
    - `RGX16MIN.EXE` (~30.6 KB): core engine only (no adapters, no `tinf`, no `tv`).
    - `RGX16DOC.EXE` (~36.1 KB): `adp_doc.c` — `RTF`, `WordStar`, `WordPerfect`, `MS Word DOS (.DOC)`, `Norton Guides (.NG)`, `ANSI/NFO/DIZ (+SAUCE)`.
    - `RGX16TAB.EXE` (~35.7 KB): `adp_tab.c` — `DBF`, `DBT`, `FPT`, `Lotus 1-2-3`, `Quattro Pro (.WQ1/.WB1)`, `SYLK`, `DIF`.
    - `RGX16ARC.EXE` (~73.0 KB): `adp_zip.c` + `tinf.c` + `adp_arc.c` — `ZIP`, `ARJ`, `LZH`, `ARC`, `ZOO`, `CAB` (`None`/`MSZIP`).
    - `RGX16BBS.EXE` (~71.9 KB): `adp_zip.c` + `tinf.c` + `adp_ansi` + `adp_bbs.c` — `QWK`, `FidoNet (.PKT/.MSG)`, `MBX`, `ANSI/NFO/DIZ`.
    - `RGX16SYS.EXE` (~34.2 KB): `adp_sys.c` — `FAT12/16 (.IMG/.IMA/.VFD)` and `MZ/NE/LE (.EXE/.DLL/.COM)`.
    - `RGX16.EXE` (~82.2 KB): Classic default (`ZIP`, `RTF`, `DBF`, `WS`, `WPD`, `WK1`) + `tv.c`.
- **Tesla Valve (`tv.c`)**: Streaming `MANIFEST.TVM` parser/builder with `NgramSig512` pruning and IEEE CRC-32 verification in `< 5 KB` static RAM.
- **Directory Walker (`walk.c`)**: Explicit static stack (`WalkFrame[16]`) over DOS `_dos_findfirst` / `_dos_findnext`.

## 2. `rgx32`: 32-bit Protected Mode (`486+` / CauseWay DPMI + `rgx-core`)

Protected-mode DOS provides a flat 32-bit address space and extended memory (via DPMI), allowing the real `rgx-core` crate from [`rgx`](https://github.com/danalec/rgx) (`#![no_std]` + `alloc`) to run natively in Rust:

- **Feature-Gated Modular Adapters (`rgx32/src/adapters/`)**:
  - `mod.rs` provides recursive `search_slice_auto()` dispatch (capped at depth 4) across 5 Cargo features enabled by default in `rgx32/Cargo.toml`: `adapters-doc` (includes **WinHelp 3.1 `.HLP`** B+ tree + Zeck LZ77), `adapters-tab`, `adapters-arc` (includes **LZH `-lz5-`**, **ARC Squeezed**, **CAB MSZIP** via `rgx_core::compress::DeflateDecoder`), `adapters-bbs`, and `adapters-sys` (with recursive adapter dispatch inside FAT12/16 disk images).
- **Core Engine Reuse (`rgx-core`)**:
  - Compiled with Rust nightly (`-Z build-std=core,alloc,compiler_builtins`) using `i586-unknown-dos.json` (`elf32-i386`).
  - `x86_64` SIMD probes in `rgx-core/src/detect.rs` are gated behind `#[cfg(target_arch = "x86_64")]`, falling back cleanly to 32-bit scalar/SWAR while keeping `ByteRegex`, `Searcher::with_candidates` (`BitMap`/`CandidateSource` prefiltering), `rgx_core::zip::ZipReader`, and `rgx_core::tv` active.
- **486+ / DOSBox 0.74-3 Compatibility**:
  - `rgx-core`'s `Searcher` uses `AtomicU64` counters (`skipped`, `jumped`, `jumped_lines`). Targeting `"cpu": "i486"` avoids Pentium `cmpxchg8b` instructions (unsupported by 486 hardware and DOSBox 0.74-3) and lowers them to `__atomic_*_8` libcalls implemented in `rgx32/src/dos.rs`.
- **CauseWay Extender + Watcom C Shim**:
  - `librgx32.a` is combined with `ld -m elf_i386 -r -u rgx32_main`, `fix_relocs.py` converts `R_386_PLT32` relocations to `R_386_PC32`, and Open Watcom `wlink system causeway` links it with `c/dos_shim.c` (`wcc386`) and embeds `cwstub.exe` — producing a single standalone `RGX32.EXE` with no external DPMI server required.
