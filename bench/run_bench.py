#!/usr/bin/env python3
"""Run comparative in-DOS benchmarks for rgx16 vs rgx32 (and Tesla Valve) inside DOSBox."""

import os
import shutil
import statistics
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP_DIR = os.path.join(ROOT, "TB")

HEAD_TO_HEAD = [
    ("literal_rare", ["-F", "-c", "NEEDLE_RARE_9999", r"bench\data\BIGTEXT.TXT"]),
    ("literal_icase", ["-F", "-i", "-c", "needle_rare_9999", r"bench\data\BIGTEXT.TXT"]),
    ("regex_alt", ["-c", "(FATAL_ERR|CRITICAL_99)", r"bench\data\BIGTEXT.TXT"]),
    ("regex_digits", ["-c", "err_[0-9]+_timeout", r"bench\data\BIGTEXT.TXT"]),
    ("zip_deflate", ["-c", "ZIP_BENCH_NEEDLE", r"bench\data\BIGZIP.ZIP"]),
    ("rtf_extract", ["-c", "RTF_BENCH_NEEDLE", r"bench\data\BIGRTF.RTF"]),
    ("dbf_extract", ["-c", "DBF_BENCH_NEEDLE", r"bench\data\BIGDBF.DBF"]),
    ("dir_walk", ["-c", "TREE_NEEDLE", r"bench\data\TREE"]),
]

TV_CASE = ("tv_pack_tree", ["--tv", r"bench\data\TVTREE", "-c", "TREE_NEEDLE"])


def dos_quote(arg: str) -> str:
    if any(c in arg for c in " \t|<>&"):
        return f'"{arg}"'
    return arg


def parse_count_output(text: str) -> int:
    total = 0
    for line in text.splitlines():
        line = line.strip()
        if not line:
            continue
        val = line.rsplit(":", 1)[-1]
        total += int(val)
    return total


def build_tv_store() -> None:
    tv_dir = os.path.join(ROOT, "bench", "data", "TVTREE")
    if os.path.exists(tv_dir):
        shutil.rmtree(tv_dir)

    if os.path.exists(TMP_DIR):
        shutil.rmtree(TMP_DIR)
    os.makedirs(TMP_DIR, exist_ok=True)
    try:
        conf_path = os.path.join(TMP_DIR, "DOSBOX.CONF")
        with open(conf_path, "w") as f:
            f.write("[cpu]\ncycles=max\n[dosbox]\nmemsize=16\n")
        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "dummy"
        env["SDL_AUDIODRIVER"] = "dummy"
        proc = subprocess.run(
            [
                "dosbox",
                "-conf",
                conf_path,
                "-c",
                "mount c .",
                "-c",
                "c:",
                "-c",
                r"rgx32\RGX32.EXE --tv-build bench\data\TVTREE bench\data\TREE > TB\TVB.TXT",
                "-c",
                "exit",
            ],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            timeout=60,
        )
        if proc.returncode != 0:
            raise RuntimeError(f"tv-build dosbox failed rc={proc.returncode}")
        with open(os.path.join(TMP_DIR, "TVB.TXT"), "r", encoding="latin1") as f:
            out = f.read().strip()
        print(f"Tesla Valve store built: {out}")
    finally:
        if os.path.exists(TMP_DIR):
            shutil.rmtree(TMP_DIR)


def run_profile(cycles_cfg: str, rounds: int) -> dict[str, dict]:
    if os.path.exists(TMP_DIR):
        shutil.rmtree(TMP_DIR)
    os.makedirs(TMP_DIR, exist_ok=True)

    try:
        log_dos = r"TB\T.LOG"
        bat = ["@echo off"]
        seq = 0
        warmup_files: dict[str, str] = {}

        def add_runs(key: str, exe: str, args: list[str]) -> None:
            nonlocal seq
            cmd_args = " ".join(dos_quote(a) for a in args)
            cnt_w = rf"TB\W{seq:02d}"
            line = rf"bench\TIMER.EXE {key}_w {log_dos} {cnt_w} {exe} {cmd_args}"
            assert len(line) <= 125, f"DOS command too long ({len(line)}): {line}"
            bat.append(line)
            warmup_files[key] = os.path.join(TMP_DIR, f"W{seq:02d}")
            seq += 1
            for r in range(rounds):
                cnt_r = rf"TB\R{seq:02d}"
                line = rf"bench\TIMER.EXE {key}_r{r} {log_dos} {cnt_r} {exe} {cmd_args}"
                assert len(line) <= 125, f"DOS command too long ({len(line)}): {line}"
                bat.append(line)
                seq += 1

        for cidx, (_label, args) in enumerate(HEAD_TO_HEAD):
            add_runs(f"16_{cidx}", r"rgx16\RGX16.EXE", args)
            add_runs(f"32_{cidx}", r"rgx32\RGX32.EXE", args)

        add_runs("16_tv", r"rgx16\RGX16.EXE", TV_CASE[1])
        add_runs("32_tv", r"rgx32\RGX32.EXE", TV_CASE[1])

        bat_path = os.path.join(TMP_DIR, "RUN.BAT")
        with open(bat_path, "w", newline="\r\n") as f:
            f.write("\n".join(bat) + "\n")

        conf_path = os.path.join(TMP_DIR, "DOSBOX.CONF")
        with open(conf_path, "w") as f:
            f.write(f"[cpu]\ncycles={cycles_cfg}\n[dosbox]\nmemsize=16\n")

        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "dummy"
        env["SDL_AUDIODRIVER"] = "dummy"

        proc = subprocess.run(
            [
                "dosbox",
                "-conf",
                conf_path,
                "-c",
                "mount c .",
                "-c",
                "c:",
                "-c",
                r"call TB\RUN.BAT",
                "-c",
                "exit",
            ],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            timeout=300,
        )
        if proc.returncode != 0:
            raise RuntimeError(f"dosbox failed rc={proc.returncode}: {proc.stderr}")

        timings: dict[str, list[float]] = {}
        with open(os.path.join(TMP_DIR, "T.LOG"), "r", encoding="latin1") as f:
            for line in f:
                parts = line.strip().split()
                if len(parts) != 3:
                    continue
                tag, rc_s, ms_s = parts
                rc_v = int(rc_s)
                if rc_v not in (0, 1):
                    raise AssertionError(f"Benchmark run {tag} failed with exit code {rc_v}")
                ms_v = float(ms_s)
                if tag.endswith("_w"):
                    continue
                base = tag.rsplit("_r", 1)[0]
                timings.setdefault(base, []).append(ms_v)

        counts: dict[str, int] = {}
        for key, path in warmup_files.items():
            with open(path, "r", encoding="latin1") as f:
                counts[key] = parse_count_output(f.read())

        out: dict[str, dict] = {}
        for cidx, (label, _args) in enumerate(HEAD_TO_HEAD):
            c16 = counts[f"16_{cidx}"]
            c32 = counts[f"32_{cidx}"]
            if c16 != c32:
                raise AssertionError(f"Count mismatch on {label}: rgx16={c16} vs rgx32={c32}")
            out[label] = {
                "count": c16,
                "rgx16_med": statistics.median(timings[f"16_{cidx}"]),
                "rgx32_med": statistics.median(timings[f"32_{cidx}"]),
            }

        tv16_count = counts["16_tv"]
        tv32_count = counts["32_tv"]
        walk_count = out["dir_walk"]["count"]
        if tv16_count != walk_count or tv32_count != walk_count:
            raise AssertionError(
                f"Count mismatch on tv_pack_tree: tv16={tv16_count}, tv32={tv32_count}, dir_walk={walk_count}"
            )
        out["tv_pack_tree"] = {
            "count": tv32_count,
            "rgx16_med": statistics.median(timings["16_tv"]),
            "rgx32_med": statistics.median(timings["32_tv"]),
        }
        return out
    finally:
        if os.path.exists(TMP_DIR):
            shutil.rmtree(TMP_DIR)


def print_table(title: str, data: dict[str, dict]) -> None:
    print(f"\n### {title}")
    print("| Case | Matches | rgx16 (ms) | rgx32 (ms) | Ratio (rgx16 / rgx32) |")
    print("|---|---:|---:|---:|---:|")
    for label, _ in HEAD_TO_HEAD:
        row = data[label]
        m16 = row["rgx16_med"]
        m32 = row["rgx32_med"]
        ratio = (m16 / m32) if m32 > 0 else 0.0
        print(f"| `{label}` | {row['count']} | {m16:.2f} | {m32:.2f} | {ratio:.2f}x |")
    tv = data["tv_pack_tree"]
    w16 = data["dir_walk"]["rgx16_med"]
    w32 = data["dir_walk"]["rgx32_med"]
    tv16 = tv["rgx16_med"]
    tv32 = tv["rgx32_med"]
    ratio_16_32 = (tv16 / tv32) if tv32 > 0 else 0.0
    sp16 = (w16 / tv16) if tv16 > 0 else 0.0
    sp32 = (w32 / tv32) if tv32 > 0 else 0.0
    print(
        f"| `tv_pack_tree` (`--tv`) | {tv['count']} | {tv16:.2f} ({sp16:.2f}x vs walk) | "
        f"{tv32:.2f} ({sp32:.2f}x vs walk) | {ratio_16_32:.2f}x |"
    )


def main() -> int:
    sz16 = os.path.getsize(os.path.join(ROOT, "rgx16", "RGX16.EXE"))
    sz32 = os.path.getsize(os.path.join(ROOT, "rgx32", "RGX32.EXE"))
    print(f"Binary sizes: RGX16.EXE = {sz16:,} bytes, RGX32.EXE = {sz32:,} bytes")

    build_tv_store()

    fixed = run_profile("fixed 20000", rounds=3)
    print_table("DOSBox cycles=fixed 20000 (486/early-Pentium class, median of 3)", fixed)

    maxed = run_profile("max", rounds=5)
    print_table("DOSBox cycles=max (median of 5)", maxed)
    return 0


if __name__ == "__main__":
    sys.exit(main())
