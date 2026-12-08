# rgx8086

**`rgx8086`** brings the in-process content search, ripgrep-compatible CLI, and **Tesla Valve** pack-store architecture of the original **[`rgx`](https://github.com/danalec/rgx)** project to **MS-DOS and FreeDOS** — across both **16-bit real mode (`8086`/`286`, 640 KB)** and **32-bit protected mode (`486+` / DPMI)**.

Like the original [`rgx`](https://github.com/danalec/rgx), every adapter runs in-process (no subprocesses, no external pipes) and preserves ripgrep's exit codes (`0` = match, `1` = no match, `2` = error).

---

## Two DOS Tiers, Many Flavors

| Tier | Binary | Size | Target CPU / Mode | Scope & Adapters |
|---|---|---:|---|---|
| **`rgx16/`** | `RGX16.EXE` | 82,238 B (~80.3 KiB) | `8086`/`286`, 16-bit real mode | Classic default: `ZIP`, `RTF`, `DBF`, `WS`, `WPD`, `WK1` + **Tesla Valve** (`--tv`) |
| **`rgx16/`** | `RGX16MIN.EXE` | 30,604 B (~29.9 KiB) | `8086`/`286`, 16-bit real mode | Minimal core engine only (regex + fixed-string + walk, smallest DOS footprint) |
| **`rgx16/`** | `RGX16DOC.EXE` | 36,120 B (~35.3 KiB) | `8086`/`286`, 16-bit real mode | Documents & Help: `RTF`, `WS`, `WPD`, `MS Word DOS (.DOC)`, `Norton Guides (.NG)`, `ANSI/NFO/DIZ` (`+SAUCE`) |
| **`rgx16/`** | `RGX16TAB.EXE` | 35,716 B (~34.9 KiB) | `8086`/`286`, 16-bit real mode | Spreadsheets & DBs: `DBF`, `dBase Memo (.DBT)`, `FoxPro Memo (.FPT)`, `Lotus 1-2-3`, `Quattro Pro (.WQ1/.WB1)`, `SYLK`, `DIF` |
| **`rgx16/`** | `RGX16ARC.EXE` | 72,954 B (~71.2 KiB) | `8086`/`286`, 16-bit real mode | Archives: `ZIP`, `ARJ` (Store), `LZH/LHA` (`-lh0-`/`-lz4-`), `ARC` (Store+RLE90), `ZOO` (Store), `CAB` (None+MSZIP) |
| **`rgx16/`** | `RGX16BBS.EXE` | 71,928 B (~70.2 KiB) | `8086`/`286`, 16-bit real mode | BBS & Mail: `QWK` (`.QWK`/`.DAT`), `FidoNet` (`.PKT`/`.MSG`), `Mailbox` (`.MBX`), `ANSI/NFO/DIZ` |
| **`rgx16/`** | `RGX16SYS.EXE` | 34,168 B (~33.4 KiB) | `8086`/`286`, 16-bit real mode | Disk & Binaries: `FAT12/16` (`.IMG`/`.IMA`/`.VFD`), `MZ/NE/LE` (`.EXE`/`.DLL`/`.COM`) |
| **`rgx32/`** | `RGX32.EXE` | 885,332 B (~864.6 KiB) | `486+`, 32-bit CauseWay DPMI | **All 21 adapters** (`rgx-core` Rust `#![no_std]`): includes **WinHelp 3.1 `.HLP`**, **LZH `-lz5-`**, **ARC Squeezed**, **CAB MSZIP**, **Tesla Valve**, and recursive dispatch inside archives & disk images |

---

## Features

- **Search & CLI Flags** (shared across `rgx16` flavors and `rgx32`):
  - `-i` / `--ignore-case`, `-F` / `--fixed-strings`, `-n` / `--line-number`, `-c` / `--count`
  - `-l` / `--files-with-matches`, `-v` / `--invert-match`, `-w` / `--word-regexp`
  - `-H` / `--with-filename`, `-h` / `--no-filename`, `-a` / `--text`, `--no-adapters`
  - `-V` / `--version`, `--help`, and `--` end-of-options
- **In-Process Content Adapters** (21 formats total):
  - **Archives (`RGX16ARC` / `RGX32`)**: **ZIP** (`Store`/`Deflate`), **ARJ** (`Store`), **LZH/LHA** (`-lh0-`/`-lz4-`; `rgx32` adds `-lz5-`), **ARC** (`Store`/`RLE90`; `rgx32` adds `Squeezed`), **ZOO** (`Store`, skipping deleted), **CAB** (`None`/`MSZIP`)
  - **Documents & Help (`RGX16DOC` / `RGX32`)**: **RTF**, **WordStar**, **WordPerfect** (WP 5.x/6.x), **MS Word for DOS** (`0x31 0xBE`), **Norton Guides** (`.NG` XOR-`0x1A`), **ANSI/NFO/DIZ** (`ESC[...` stripping + `SAUCE00`), and **WinHelp 3.1** (`.HLP` B+ tree + Zeck LZ77 in `rgx32`)
  - **Spreadsheets & DBs (`RGX16TAB` / `RGX32`)**: **dBase `.DBF`**, **dBase Memo `.DBT`**, **FoxPro Memo `.FPT`**, **Lotus 1-2-3** (`.WK1`/`.WKS`/`.WK3`), **Quattro Pro** (`.WQ1`/`.WB1`), **SYLK** (`.SLK`), **DIF** (`.DIF`)
  - **Mail & BBS (`RGX16BBS` / `RGX32`)**: **QWK** (`.QWK` ZIP + `MESSAGES.DAT` 128B blocks), **FidoNet `.PKT` / `.MSG`**, **Mailbox `.MBX`**
  - **Disk Images & Executables (`RGX16SYS` / `RGX32`)**: **FAT12/16** raw disk images (`.IMG`/`.IMA`/`.VFD`; recursive adapter dispatch in `rgx32`) and **MZ/NE/LE** binaries (`.EXE`/`.DLL`/`.COM`)
- **Tesla Valve Pack Store (`--tv`, `--pack`, `--tv-build`, `--tv-inspect`)** (`RGX16.EXE` & `RGX32.EXE`):
  - Binary-compatible with [`rgx`](https://github.com/danalec/rgx) (`MANIFEST.TVM` `RGXTVM01` v5 + `PACKxxxx.TVP` `RGXTVP01` v1 + 512-bit valvular conduit n-gram signatures `NgramSig512`).
  - Stores built by `RGX16.EXE`, `RGX32.EXE`, or `rgx-tv` are interoperable. See [docs/TESLA_VALVE.md](docs/TESLA_VALVE.md).

---

## Benchmark Highlights (DOSBox 0.74-3)

Measured in-DOS with `TIMER.EXE` (BIOS tick + PIT channel 0, median timings, exact match-count parity verified). Full tables and methodology are in [docs/BENCHMARKS.md](docs/BENCHMARKS.md).

| Case (`cycles=fixed 20000`) | `rgx16` (ms) | `rgx32` (ms) | Winner / Speedup |
|---|---:|---:|---|
| `zip_deflate` | 10,449.38 | **628.51** | `rgx32` **16.63x** |
| `rtf_extract` | 5,879.23 | **567.97** | `rgx32` **10.35x** |
| `dbf_extract` | 3,713.07 | **350.11** | `rgx32` **10.61x** |
| `dir_walk` (64 files) | 8,127.21 | **653.11** | `rgx32` **12.44x** |
| `tv_pack_tree` (`--tv`, 64 files) | **267.22** *(30.41x vs 16-bit walk)* | **193.52** *(3.37x vs 32-bit walk)* | Tesla Valve wins on both tiers |
| `literal_icase` (`-F -i`) | **661.17** | 5,857.26 | `rgx16` **8.86x** |

---

## Building, Testing & Benchmarking

`rgx8086` provides a reproducible Nix devShell (`flake.nix`) containing Open Watcom 1.9, `emu2`, `dosbox`, `binutils`, `gnumake`, `python3`, `file`, and `zip`. Building `rgx32` fetches [`rgx-core`](https://github.com/danalec/rgx) directly from GitHub and requires Rust nightly with `rust-src` (`rustup +nightly component add rust-src`).

```bash
# Build 16-bit (RGX16.EXE) and 32-bit (RGX32.EXE) binaries
nix develop -c make build-16 build-32

# Run 16-bit (emu2) and 32-bit + cross-tier Tesla Valve (DOSBox) test suites
nix develop -c make test-16 test-32

# Run comparative in-DOS benchmarks (cycles=fixed 20000 and cycles=max)
nix develop -c make bench

# Clean build artifacts
nix develop -c make clean
```

---

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — 16-bit real-mode and 32-bit CauseWay DPMI + `rgx-core` design
- [docs/TESLA_VALVE.md](docs/TESLA_VALVE.md) — Tesla Valve pack store format, 512-bit n-gram conduit, and interoperability
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md) — Full DOSBox benchmark methodology, binary sizes, and tables

## Upstream & License

- **Original project**: [`rgx`](https://github.com/danalec/rgx) by @danalec — `rgx8086` directly reuses `rgx-core` in `rgx32` and implements its CLI contract, content-adapter semantics, and Tesla Valve pack-store format for DOS.
- **License**: Licensed under the **Apache License, Version 2.0** — see [LICENSE](LICENSE), matching the original `rgx` repository.
