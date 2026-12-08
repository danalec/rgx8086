# Tesla Valve Pack Store in `rgx8086`

The **Tesla Valve** pack store originates in the [`rgx`](https://github.com/danalec/rgx) project (`rgx-core::tv`, `rgx-core::ngram`, and `rgx-tv`). It eliminates per-file directory traversal and open/read/close syscall overhead by packing a corpus one-way into contiguous pack files (`.TVP`) indexed by a CRC-32 verified manifest (`.TVM`) carrying per-file 512-bit n-gram signatures.

Both tiers in `rgx8086` — **32-bit `RGX32.EXE`** and **16-bit `RGX16.EXE`** — implement the exact on-disk format and hashing rules of `rgx`, making stores **bit-for-bit interoperable** between `rgx16`, `rgx32`, and upstream `rgx`.

---

## Why Tesla Valve Matters on MS-DOS

On MS-DOS / FAT16 (and inside DOSBox), walking a directory tree pays `INT 21h` `_dos_findfirst` / `_dos_findnext` and `fopen` / `fread` / `fclose` for every single file. On real vintage hardware or cycle-limited DOSBox, opening 64 small files takes several seconds even when only 2 files contain a match.

With a Tesla Valve store:
1. All files are packed sequentially into contiguous `PACK0000.TVP`..`PACKxxxx.TVP` files (all valid DOS 8.3 uppercase names).
2. Each non-binary, non-empty file gets a **512-bit valvular conduit signature (`NgramSig512`)**:
   - Every contiguous 4-gram (stride 1) whose heuristic background-frequency cost (`RANK[b0] * RANK[b1] * RANK[b2] * RANK[b3]` from `rgx-core/src/frequency.rs`) is at or below `3,800,000,000` is hashed twice:
     - **Forward conduit** (`FNV-1a` + rank mix, `0xcbf29ce484222325`) into words `0..3`
     - **Reverse collision** (reverse byte order + `rotate_left(11)` + rank mix, `0x9e3779b97f4a7c15`) into words `4..7`
   - High-frequency noise runs (like four spaces) are skipped so they do not saturate the filter.
3. At query time, the pattern's guaranteed literal 4-grams are hashed the same way. If **any** query bit is absent from a file's 512-bit signature, that file is **proven** not to contain the pattern (`FNR = 0` — zero false negatives) and is skipped without seeking or reading pack bytes.
4. When a pattern cannot guarantee a case-sensitive 4-byte literal (short patterns `< 4` bytes, `-i`, `-v`, or non-literal regexes like `a|b`), or when a stored signature is all-zero (`0`), the filter conservatively stands down so no match can ever be missed.

---

## On-Disk Binary Format (DOS 8.3 Compatible)

Every store directory (e.g. `TVTREE\`) contains:
- `MANIFEST.TVM` (`RGXTVM01`, `MANIFEST_VERSION = 5`):
  - Generation, root path, pack table (`pack_id`, filename, file count, payload length, payload CRC-32),
  - `FileRecord` entries (`file_id`, `rel_path`, `pack_id`, `offset`, `length`, timestamps, file CRC-32, `ngram: [u64; 8]`, `flags`),
  - Trailing 4-byte IEEE CRC-32 covering the entire manifest payload.
- `PACK0000.TVP`, `PACK0001.TVP`, ... (`RGXTVP01`, `FORMAT_VERSION = 1`):
  - 32-byte `PackHeader` (`magic`, `version`, `pack_id`, `file_count`, `content_len`, `content_crc32`),
  - Followed by concatenated raw file payloads (2 MiB pack split ceiling in DOS builds).

---

## Tier Implementations

- **`rgx32/src/tv.rs` (32-bit CauseWay DPMI + `rgx-core`)**:
  - Links `rgx-core` with `features = ["tv"]` directly.
  - Uses `rgx_core::tv::format::RawManifest`, `rgx_core::ngram::query_sig512` (deriving required literals even from complex regexes via `rgx_core::required::anywhere`), `split_locs`, `prune_by_ngram`, and `PackPlan::build` (which merges nearby surviving files into contiguous read units up to `UNIT_BYTES = 1 MiB` across gaps `< 64 KiB`).
- **`rgx16/src/tv.c` (16-bit 8086 Real Mode)**:
  - Streams `MANIFEST.TVM` record-by-record using `< 5 KiB` of static RAM (never loading the manifest or any file whole into memory).
  - Implements the exact `RANK[256]` table, forward/reverse 64-bit hashes, and IEEE CRC-32 in Open Watcom 16-bit C (`unsigned __int64`).
  - Streams `--tv-build` through a temporary `RECS.TMP` file and backpatches `PackHeader`, keeping memory usage compatible with 640 KB real-mode DOS.

---

## CLI Usage

Both `RGX16.EXE` and `RGX32.EXE` expose the same Tesla Valve interface:

```bat
REM Build a pack store from a directory tree
RGX32.EXE --tv-build C:\DATA\TVSTORE C:\DATA\CORPUS
RGX16.EXE --tv-build C:\DATA\TVSTORE C:\DATA\CORPUS

REM Verify manifest CRC-32 and inspect packs
RGX32.EXE --tv-inspect C:\DATA\TVSTORE
RGX16.EXE --tv-inspect C:\DATA\TVSTORE

REM Search a store (supports -i, -F, -n, -c, -l, -v, -w, -H, -h, -a)
RGX32.EXE --tv C:\DATA\TVSTORE NEEDLE
RGX16.EXE --pack C:\DATA\TVSTORE -n -i needle
```

Cross-tier interoperability (`RGX16` reading stores built by `RGX32` and vice versa) is verified automatically in `tests/test_rgx32.py`. For measured speedups vs raw directory walking, see [BENCHMARKS.md](BENCHMARKS.md).
