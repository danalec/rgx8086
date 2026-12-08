# Benchmarks: `rgx16` vs `rgx32` (and Tesla Valve)

All timings below were measured **inside headless DOSBox 0.74-3** (`memsize=16`) using [`bench/TIMER.EXE`](../bench/timer.c), which samples the MS-DOS BIOS tick counter (`0040:006Ch`) latched with PIT channel 0 (`1.193182 MHz`) around `spawnvp(P_WAIT, ...)` in count mode (`-c`). Match-count parity between `RGX16.EXE` and `RGX32.EXE` is asserted on every case.

Reproduce with:

```bash
nix develop -c make bench
```

## Binary Sizes

| Binary | Format & Target | Size |
|---|---|---:|
| `rgx16/RGX16.EXE` | 16-bit DOS MZ (`8086`, Large model, Open Watcom C 1.9) | **78,986 bytes** (~77 KiB) |
| `rgx32/RGX32.EXE` | 32-bit CauseWay LE (`i486` + embedded `cwstub.exe`, Rust `rgx-core`) | **843,976 bytes** (~824 KiB) |

## Corpus (`bench/gen_corpus.py`)

- `BIGTEXT.TXT`: 2,000 lines (~130 KiB)
- `BIGZIP.ZIP`: Deflate-compressed `LOGS.TXT` (4,000 lines) + Stored `INDEX.TXT`
- `BIGRTF.RTF`: 2,000 RTF paragraphs with `\fonttbl`
- `BIGDBF.DBF`: 2,000 dBase III+ records (10% marked deleted `*`)
- `TREE/`: 64 files across 4 subdirectories (`D1`–`D4`, 16 files each, ~198 KiB total)
- `TVTREE/`: Tesla Valve pack store built from `TREE/` (1 `PACK0000.TVP`, 197,746 bytes)

---

## Profile 1: DOSBox `cycles=fixed 20000` (486 / early-Pentium CPU budget, median of 3)

| Case | Matches | `rgx16` (ms) | `rgx32` (ms) | Ratio (`rgx16 / rgx32`) |
|---|---:|---:|---:|---:|
| `literal_rare` (`-F -c`) | 3 | 361.08 | 305.65 | **1.18x** |
| `literal_icase` (`-F -i -c`) | 3 | 661.17 | 5,857.26 | **0.11x** |
| `regex_alt` (`(FATAL_ERR\|CRITICAL_99)`) | 6 | 9,341.82 | 5,912.14 | **1.58x** |
| `regex_digits` (`err_[0-9]+_timeout`) | 10 | 5,781.64 | 1,019.61 | **5.67x** |
| `zip_deflate` | 4 | 10,449.38 | 628.51 | **16.63x** |
| `rtf_extract` | 4 | 5,879.23 | 567.97 | **10.35x** |
| `dbf_extract` | 4 | 3,713.07 | 350.11 | **10.61x** |
| `dir_walk` (64 files) | 2 | 8,127.21 | 653.11 | **12.44x** |
| `tv_pack_tree` (`--tv`, 64 files) | 2 | **267.22** *(30.41x vs walk)* | **193.52** *(3.37x vs walk)* | **1.38x** |

---

## Profile 2: DOSBox `cycles=max` (I/O & extender overhead visible, median of 5)

| Case | Matches | `rgx16` (ms) | `rgx32` (ms) | Ratio (`rgx16 / rgx32`) |
|---|---:|---:|---:|---:|
| `literal_rare` (`-F -c`) | 3 | 172.74 | 193.38 | **0.89x** |
| `literal_icase` (`-F -i -c`) | 3 | 230.52 | 605.91 | **0.38x** |
| `regex_alt` (`(FATAL_ERR\|CRITICAL_99)`) | 6 | 1,526.96 | 636.05 | **2.40x** |
| `regex_digits` (`err_[0-9]+_timeout`) | 10 | 895.78 | 375.06 | **2.39x** |
| `zip_deflate` | 4 | 1,588.34 | 272.74 | **5.82x** |
| `rtf_extract` | 4 | 949.46 | 270.96 | **3.50x** |
| `dbf_extract` | 4 | 716.29 | 187.49 | **3.82x** |
| `dir_walk` (64 files) | 2 | 2,512.55 | 1,381.31 | **1.82x** |
| `tv_pack_tree` (`--tv`, 64 files) | 2 | **106.76** *(23.53x vs walk)* | **199.80** *(6.91x vs walk)* | **0.53x** |

---

## Key Observations

1. **Tesla Valve (`--tv`) transforms multi-file DOS search**:
   - On 16-bit `RGX16.EXE`, `--tv` cuts the 64-file tree search from **8,127 ms to 267 ms** (**30.41x faster**) at `fixed 20000`, and from **2,513 ms to 107 ms** (**23.53x faster**) at `cycles=max` — actually beating `RGX32.EXE --tv` at `cycles=max` because the 79 KB MZ binary starts up faster than the 844 KB CauseWay DOS extender binary.
   - On 32-bit `RGX32.EXE`, `--tv` delivers **3.37x** (`fixed 20000`) to **6.91x** (`cycles=max`) speedups over raw directory walking.
2. **32-bit `rgx-core` dominates CPU-heavy adapters and regex prefilters**:
   - Flat 32-bit addressing + `rgx_core::zip` Deflate and `BitMap`/`CandidateSource` prefiltering give `RGX32.EXE` a **16.63x** lead on `zip_deflate`, **10.35x–10.61x** on `rtf_extract`/`dbf_extract`, and **5.67x** on `regex_digits` under CPU-bound `fixed 20000`.
3. **Where 16-bit C wins**:
   - `literal_icase` (`-F -i`): `RGX16.EXE` (`661 ms`) is **8.86x faster** than `RGX32.EXE` (`5,857 ms`) at `fixed 20000` because `rgx16` runs a dedicated ASCII-folding substring loop for `-F -i`, whereas `rgx-core` disables its case-sensitive `memchr` fast-path and evaluates the full PikeVM per line.
   - Binary footprint: `RGX16.EXE` is **10.7x smaller** (79 KB vs 844 KB) and runs on real-mode 8086/286 machines with 640 KB RAM.
