#!/usr/bin/env python3
"""End-to-end differential tests for rgx32/RGX32.EXE running under headless DOSBox."""

import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = r"rgx32\RGX32.EXE"
TMP_DIR = os.path.join(ROOT, "TMP32")


def dos_quote(arg: str) -> str:
    if any(c in arg for c in " \t|<>&"):
        return f'"{arg}"'
    return arg


def dos_path(arg: str) -> str:
    return arg.replace("/", "\\")


def run_batch(cases: list[tuple[str, list[str]]]) -> dict[str, tuple[int, str]]:
    if os.path.exists(TMP_DIR):
        shutil.rmtree(TMP_DIR)
    os.makedirs(TMP_DIR, exist_ok=True)

    bat_lines = ["@echo off"]
    for idx, (_name, exe_or_args, maybe_args) in enumerate(cases):
        tag = f"{idx:03d}"
        if maybe_args is None:
            exe = EXE
            args = exe_or_args
        else:
            exe = exe_or_args
            args = maybe_args
        cmd_args = " ".join(dos_quote(dos_path(a)) for a in args)
        bat_lines.append(f"{exe} {cmd_args} > TMP32\\OUT{tag}.TXT")
        bat_lines.append(f"if errorlevel 2 goto e2_{tag}")
        bat_lines.append(f"if errorlevel 1 goto e1_{tag}")
        bat_lines.append(f"echo 0 > TMP32\\RC{tag}.TXT")
        bat_lines.append(f"goto next_{tag}")
        bat_lines.append(f":e2_{tag}")
        bat_lines.append(f"echo 2 > TMP32\\RC{tag}.TXT")
        bat_lines.append(f"goto next_{tag}")
        bat_lines.append(f":e1_{tag}")
        bat_lines.append(f"echo 1 > TMP32\\RC{tag}.TXT")
        bat_lines.append(f":next_{tag}")

    bat_path = os.path.join(TMP_DIR, "RUN.BAT")
    with open(bat_path, "w", newline="\r\n") as f:
        f.write("\n".join(bat_lines) + "\n")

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
            r"call TMP32\RUN.BAT",
            "-c",
            "exit",
        ],
        cwd=ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=120,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"dosbox failed rc={proc.returncode}: {proc.stderr}")

    results: dict[str, tuple[int, str]] = {}
    for idx, item in enumerate(cases):
        name = item[0]
        tag = f"{idx:03d}"
        rc_file = os.path.join(TMP_DIR, f"RC{tag}.TXT")
        out_file = os.path.join(TMP_DIR, f"OUT{tag}.TXT")
        with open(rc_file, "r", encoding="latin1") as f:
            rc = int(f.read().strip())
        with open(out_file, "r", encoding="latin1") as f:
            out = f.read().replace("\r\n", "\n")
        results[name] = (rc, out)
    return results


def main() -> int:
    cases = [
        ("version_long", ["--version"]),
        ("version_short", ["-V"]),
        ("fixed_literal", ["-F", "item-42", "fixtures/HELLO.TXT"]),
        ("re_bol", ["^Hello", "fixtures/HELLO.TXT"]),
        ("re_digits_space", ["error [0-9]+", "fixtures/HELLO.TXT"]),
        ("re_alt", ["foo|HELLO", "fixtures/HELLO.TXT"]),
        ("re_esc_d", [r"item-\d+", "fixtures/HELLO.TXT"]),
        ("re_group_alt", ["(cat|dog)", "fixtures/HELLO.TXT"]),
        ("flag_in", ["-i", "-n", "hello", "fixtures/HELLO.TXT"]),
        ("flag_ic", ["-ic", "hello", "fixtures/HELLO.TXT"]),
        ("flag_l", ["-l", "HELLO", "fixtures/HELLO.TXT"]),
        ("flag_cv", ["-c", "-v", "a", "fixtures/HELLO.TXT"]),
        ("flag_w", ["-w", "cat", "fixtures/HELLO.TXT"]),
        ("no_match", ["NO_SUCH_TOKEN_XYZ", "fixtures/HELLO.TXT"]),
        ("err_unclosed_cls", ["[unclosed", "fixtures/HELLO.TXT"]),
        ("err_unclosed_grp", ["(bad", "fixtures/HELLO.TXT"]),
        ("err_unknown_flag", ["--unknown-flag-xyz", "abc", "fixtures/HELLO.TXT"]),
        ("walk_nested", ["DEEP_NEEDLE_8086", "fixtures"]),
        ("walk_list", ["-l", "Hello", "fixtures"]),
        ("bin_skip", ["HIDDEN_IN_BIN", "fixtures/BINARY.DAT"]),
        ("bin_text", ["-a", "HIDDEN_IN_BIN", "fixtures/BINARY.DAT"]),
        ("rtf_needle", ["RTF_NEEDLE_99", "fixtures/SAMPLE.RTF"]),
        ("rtf_hex", ["ABC", "fixtures/SAMPLE.RTF"]),
        ("rtf_skip_fonttbl", ["Courier", "fixtures/SAMPLE.RTF"]),
        ("rtf_no_adapters", ["--no-adapters", "Courier", "fixtures/SAMPLE.RTF"]),
        ("dbf_active", ["DBF_NEEDLE_", "fixtures/SAMPLE.DBF"]),
        ("dbf_skip_deleted", ["DELETED_SECRET", "fixtures/SAMPLE.DBF"]),
        ("ws_needle", ["WORDSTAR_NEEDLE_86", "fixtures/SAMPLE.WS"]),
        ("ws_skip_dot", ["HEADER_IGNORED", "fixtures/SAMPLE.WS"]),
        ("zip_store", ["-H", "ZIP_STORE_NEEDLE_1", "fixtures/SAMPLE.ZIP"]),
        ("zip_deflate", ["-H", "ZIP_DEFLATE_NEEDLE_2", "fixtures/SAMPLE.ZIP"]),
        ("wp_needle", ["WP5_NEEDLE_ALPHA", "fixtures/SAMPLE.WPD"]),
        ("wp_dash", ["WP5-DASH", "fixtures/SAMPLE.WPD"]),
        ("wp_skip_hdr", ["WP_HEADER_SKIP", "fixtures/SAMPLE.WPD"]),
        ("wp_skip_fn", ["WP5_FUNC_SKIP", "fixtures/SAMPLE.WPD"]),
        ("wp_no_adapters", ["--no-adapters", "-a", "WP_HEADER_SKIP", "fixtures/SAMPLE.WPD"]),
        ("wk1_label1", ["Quarter", "fixtures/SAMPLE.WK1"]),
        ("wk1_label2", ["LOTUS_LABEL_NEEDLE", "fixtures/SAMPLE.WK1"]),
        ("wk1_int_pos", ["1994", "fixtures/SAMPLE.WK1"]),
        ("wk1_int_neg", ["C2: -42", "fixtures/SAMPLE.WK1"]),
        ("wk1_aa10", ["AA10:", "fixtures/SAMPLE.WK1"]),
        ("wk1_eof", ["LOTUS_AFTER_EOF", "fixtures/SAMPLE.WK1"]),
        ("doc_needle", ["WORDDOS_NEEDLE_1", "fixtures/SAMPLE.DOC"]),
        ("doc_skip", ["WORDDOS_TAIL_SKIP", "fixtures/SAMPLE.DOC"]),
        ("ng_title", ["DOS Interrupt Guide", "fixtures/SAMPLE.NG"]),
        ("ng_needle", ["NG_NEEDLE_INT21", "fixtures/SAMPLE.NG"]),
        ("ans_text", ["ANSI NEEDLE_ART", "fixtures/SAMPLE.ANS"]),
        ("ans_sauce", ["Retro Banner", "fixtures/SAMPLE.ANS"]),
        ("hlp_title", ["WinHelp Demo", "fixtures/SAMPLE.HLP"]),
        ("hlp_zeck", ["WINHELP_ZECK_NEEDLE", "fixtures/SAMPLE.HLP"]),
        ("wq1_needle", ["QPRO_NEEDLE_99", "fixtures/SAMPLE.WQ1"]),
        ("wq1_int", ["2026", "fixtures/SAMPLE.WQ1"]),
        ("slk_str", ["SYLK_NEEDLE_A1", "fixtures/SAMPLE.SLK"]),
        ("slk_num", ["4096", "fixtures/SAMPLE.SLK"]),
        ("dif_str", ["DIF_NEEDLE_R1C1", "fixtures/SAMPLE.DIF"]),
        ("dif_num", ["777", "fixtures/SAMPLE.DIF"]),
        ("dbt_memo", ["DBT_MEMO_NEEDLE", "fixtures/SAMPLE.DBT"]),
        ("dbt_eof", ["DBT_AFTER_EOF_SKIP", "fixtures/SAMPLE.DBT"]),
        ("fpt_memo", ["FPT_MEMO_NEEDLE", "fixtures/SAMPLE.FPT"]),
        ("arj_needle", ["-H", "ARJ_NEEDLE_01", "fixtures/SAMPLE.ARJ"]),
        ("lzh_store", ["-H", "LZH_STORE_NEEDLE", "fixtures/SAMPLE.LZH"]),
        ("lzh_lz5", ["-H", "LZH_LZ5_NEEDLE", "fixtures/SAMPLE.LZH"]),
        ("arc_store", ["-H", "ARC_STORE_NEEDLE", "fixtures/SAMPLE.ARC"]),
        ("arc_rle", ["-H", "ARC_RLE_AAAAABBB", "fixtures/SAMPLE.ARC"]),
        ("zoo_act", ["-H", "ZOO_ACTIVE_NEEDLE", "fixtures/SAMPLE.ZOO"]),
        ("zoo_del", ["-H", "ZOO_DELETED_SKIP", "fixtures/SAMPLE.ZOO"]),
        ("cab_none", ["-H", "CAB_NONE_NEEDLE", "fixtures/SAMPLE.CAB"]),
        ("cab_mszip", ["-H", "CAB_MSZIP_NEEDLE", "fixtures/SAMPLE.CAB"]),
        ("qwk_ctl", ["-H", "BBS_CONTROL_TOKEN", "fixtures/SAMPLE.QWK"]),
        ("qwk_hdr", ["-H", "Subject: QWK Test", "fixtures/SAMPLE.QWK"]),
        ("qwk_msg", ["-H", "QWK_MSG_NEEDLE", "fixtures/SAMPLE.QWK"]),
        ("pkt_msg", ["FIDO_PKT_NEEDLE", "fixtures/SAMPLE.PKT"]),
        ("msg_body", ["FIDO_MSG_NEEDLE", "fixtures/SAMPLE.MSG"]),
        ("mbx_msg", ["MBX_MSG_TWO", "fixtures/SAMPLE.MBX"]),
        ("img_root", ["-H", "FAT12_ROOT_NEEDLE", "fixtures/SAMPLE.IMG"]),
        ("img_sub", ["-H", "FAT12_SUBDIR_NEEDLE", "fixtures/SAMPLE.IMG"]),
        ("img_rtf", ["-H", "FAT12_NESTED_RTF", "fixtures/SAMPLE.IMG"]),
        ("dll_mod", ["NE-MOD:", "fixtures/SAMPLE.DLL"]),
        ("dll_desc", ["NE-DESC:", "fixtures/SAMPLE.DLL"]),
        ("dll_str", ["NE_EMBEDDED_STRING", "fixtures/SAMPLE.DLL"]),
        ("tv_build", ["--tv-build", "TMP32/TVS", "fixtures"]),
        ("tv_inspect", ["--tv-inspect", "TMP32/TVS"]),
        ("tv_search_nested", ["--tv", "TMP32/TVS", "DEEP_NEEDLE_8086"]),
        ("tv_search_icase_count", ["--tv", "TMP32/TVS", "-ic", "hello"]),
        ("tv_search_pruned", ["--tv", "TMP32/TVS", "NO_SUCH_TOKEN_XYZ"], None),
        ("tv_interop_16_reads_32", r"rgx16\RGX16.EXE", ["--tv", "TMP32/TVS", "DEEP_NEEDLE_8086"]),
        ("tv_interop_16_build", r"rgx16\RGX16.EXE", ["--tv-build", "TMP32/TV16", "fixtures"]),
        ("tv_interop_32_inspects_16", ["--tv-inspect", "TMP32/TV16"], None),
        ("tv_interop_32_reads_16", ["--tv", "TMP32/TV16", "DEEP_NEEDLE_8086"], None),
        ("tv_interop_32_pruned_16", ["--tv", "TMP32/TV16", "NO_SUCH_TOKEN_XYZ"], None),
    ]
    norm_cases = [(c[0], c[1], None) if len(c) == 2 else c for c in cases]

    try:
        res = run_batch(norm_cases)
        checks = []

        def check(name: str, fn) -> None:
            checks.append((name, fn))

        def t_version() -> None:
            rc, out = res["version_long"]
            assert rc == 0 and "rgx32 0.1.0" in out, f"version_long: rc={rc} out={out!r}"
            rc, out = res["version_short"]
            assert rc == 0 and "rgx32 0.1.0" in out, f"version_short: rc={rc} out={out!r}"

        def t_fixed_literal() -> None:
            rc, out = res["fixed_literal"]
            assert rc == 0 and out == "Order item-42 processed\n", f"rc={rc} out={out!r}"

        def t_regex_features() -> None:
            rc, out = res["re_bol"]
            assert rc == 0 and out == "Hello from MS-DOS\n", f"re_bol: rc={rc} out={out!r}"

            rc, out = res["re_digits_space"]
            assert rc == 0 and out == "Warning: error 503 on drive A\n", f"re_digits_space: rc={rc} out={out!r}"

            rc, out = res["re_alt"]
            assert rc == 0 and out == "HELLO uppercase line\n", f"re_alt: rc={rc} out={out!r}"

            rc, out = res["re_esc_d"]
            assert rc == 0 and out == "Order item-42 processed\n", f"re_esc_d: rc={rc} out={out!r}"

            rc, out = res["re_group_alt"]
            assert rc == 0 and len(out.strip().split("\n")) == 3, f"re_group_alt: rc={rc} out={out!r}"

        def t_flags() -> None:
            rc, out = res["flag_in"]
            assert rc == 0 and out == (
                "1:Hello from MS-DOS\n"
                "2:HELLO uppercase line\n"
                "3:hello lowercase line\n"
            ), f"flag_in: rc={rc} out={out!r}"

            rc, out = res["flag_ic"]
            assert rc == 0 and out == "3\n", f"flag_ic: rc={rc} out={out!r}"

            rc, out = res["flag_l"]
            assert rc == 0 and out == "fixtures\\HELLO.TXT\n", f"flag_l: rc={rc} out={out!r}"

            rc, out = res["flag_cv"]
            assert rc == 0 and out == "3\n", f"flag_cv: rc={rc} out={out!r}"

            rc, out = res["flag_w"]
            assert rc == 0 and out == "A cat sat on the mat\n", f"flag_w: rc={rc} out={out!r}"

        def t_no_match() -> None:
            rc, out = res["no_match"]
            assert rc == 1 and out == "", f"rc={rc} out={out!r}"

        def t_errors_exit_2() -> None:
            for k in ("err_unclosed_cls", "err_unclosed_grp", "err_unknown_flag"):
                rc, _ = res[k]
                assert rc == 2, f"{k}: expected rc 2, got {rc}"

        def t_walk() -> None:
            rc, out = res["walk_nested"]
            assert rc == 0 and out == "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n", f"rc={rc} out={out!r}"
            rc, out = res["walk_list"]
            assert rc == 0 and "fixtures\\HELLO.TXT\n" in out, f"rc={rc} out={out!r}"

        def t_binary() -> None:
            rc, out = res["bin_skip"]
            assert rc == 1 and out == "", f"bin_skip: rc={rc} out={out!r}"
            rc, out = res["bin_text"]
            assert rc == 0 and "HIDDEN_IN_BIN" in out, f"bin_text: rc={rc} out={out!r}"

        def t_rtf() -> None:
            rc, out = res["rtf_needle"]
            assert rc == 0 and out == "Secret token: RTF_NEEDLE_99\n", f"rc={rc} out={out!r}"
            rc, out = res["rtf_hex"]
            assert rc == 0 and out == "Hex: ABC\n", f"rc={rc} out={out!r}"
            rc, out = res["rtf_skip_fonttbl"]
            assert rc == 1 and out == "", f"rc={rc} out={out!r}"
            rc, out = res["rtf_no_adapters"]
            assert rc == 0 and "Courier" in out, f"rc={rc} out={out!r}"

        def t_dbf() -> None:
            rc, out = res["dbf_active"]
            assert rc == 0 and out == "ALICE | DBF_NEEDLE_ALPHA\nBOB | DBF_NEEDLE_BETA\n", f"rc={rc} out={out!r}"
            rc, out = res["dbf_skip_deleted"]
            assert rc == 1 and out == "", f"rc={rc} out={out!r}"

        def t_ws() -> None:
            rc, out = res["ws_needle"]
            assert rc == 0 and out == "Contains WORDSTAR_NEEDLE_86 inside text\n", f"rc={rc} out={out!r}"
            rc, out = res["ws_skip_dot"]
            assert rc == 1 and out == "", f"rc={rc} out={out!r}"

        def t_zip() -> None:
            rc, out = res["zip_store"]
            assert rc == 0 and out == "fixtures\\SAMPLE.ZIP:STORED.TXT:ZIP_STORE_NEEDLE_1\n", f"rc={rc} out={out!r}"
            rc, out = res["zip_deflate"]
            assert rc == 0 and out == (
                "fixtures\\SAMPLE.ZIP:DEFLATE.TXT:Target inside compressed stream: ZIP_DEFLATE_NEEDLE_2\n"
            ), f"rc={rc} out={out!r}"

        def t_wordperfect() -> None:
            rc, out = res["wp_needle"]
            assert rc == 0 and out == "WP5_NEEDLE_ALPHA\n", f"wp_needle: rc={rc} out={out!r}"
            rc, out = res["wp_dash"]
            assert rc == 0 and out == "Col1\tCol2 WP5-DASH\n", f"wp_dash: rc={rc} out={out!r}"
            rc, out = res["wp_skip_hdr"]
            assert rc == 1 and out == "", f"wp_skip_hdr: rc={rc} out={out!r}"
            rc, out = res["wp_skip_fn"]
            assert rc == 1 and out == "", f"wp_skip_fn: rc={rc} out={out!r}"
            rc, out = res["wp_no_adapters"]
            assert rc == 0 and "WP_HEADER_SKIP" in out, f"wp_no_adapters: rc={rc} out={out!r}"

        def t_lotus() -> None:
            rc, out = res["wk1_label1"]
            assert rc == 0 and out == "A1: Quarter Revenue\n", f"wk1_label1: rc={rc} out={out!r}"
            rc, out = res["wk1_label2"]
            assert rc == 0 and out == "B1: LOTUS_LABEL_NEEDLE\n", f"wk1_label2: rc={rc} out={out!r}"
            rc, out = res["wk1_int_pos"]
            assert rc == 0 and out == "B2: 1994\n", f"wk1_int_pos: rc={rc} out={out!r}"
            rc, out = res["wk1_int_neg"]
            assert rc == 0 and out == "C2: -42\n", f"wk1_int_neg: rc={rc} out={out!r}"
            rc, out = res["wk1_aa10"]
            assert rc == 0 and out == "AA10: LOTUS_AA10_CELL\n", f"wk1_aa10: rc={rc} out={out!r}"
            rc, out = res["wk1_eof"]
            assert rc == 1 and out == "", f"wk1_eof: rc={rc} out={out!r}"

        def t_doc_extra() -> None:
            rc, out = res["doc_needle"]
            assert rc == 0 and out == "Token: WORDDOS_NEEDLE_1\n", f"doc_needle: rc={rc} out={out!r}"
            rc, out = res["doc_skip"]
            assert rc == 1 and out == "", f"doc_skip: rc={rc} out={out!r}"
            rc, out = res["ng_title"]
            assert rc == 0 and out == "Title: DOS Interrupt Guide\n", f"ng_title: rc={rc} out={out!r}"
            rc, out = res["ng_needle"]
            assert rc == 0 and "Text: NG_NEEDLE_INT21\n" in out, f"ng_needle: rc={rc} out={out!r}"
            rc, out = res["ans_text"]
            assert rc == 0 and out == "ANSI NEEDLE_ART\n", f"ans_text: rc={rc} out={out!r}"
            rc, out = res["ans_sauce"]
            assert rc == 0 and out == "SAUCE: Retro Banner | danalec | RGX\n", f"ans_sauce: rc={rc} out={out!r}"
            rc, out = res["hlp_title"]
            assert rc == 0 and out == "Title: WinHelp Demo\n", f"hlp_title: rc={rc} out={out!r}"
            rc, out = res["hlp_zeck"]
            assert rc == 0 and "WINHELP_ZECK_NEEDLE" in out, f"hlp_zeck: rc={rc} out={out!r}"

        def t_tab_extra() -> None:
            rc, out = res["wq1_needle"]
            assert rc == 0 and out == "C3: QPRO_NEEDLE_99\n", f"wq1_needle: rc={rc} out={out!r}"
            rc, out = res["wq1_int"]
            assert rc == 0 and out == "B2: 2026\n", f"wq1_int: rc={rc} out={out!r}"
            rc, out = res["slk_str"]
            assert rc == 0 and out == "A1: SYLK_NEEDLE_A1\n", f"slk_str: rc={rc} out={out!r}"
            rc, out = res["slk_num"]
            assert rc == 0 and out == "B2: 4096\n", f"slk_num: rc={rc} out={out!r}"
            rc, out = res["dif_str"]
            assert rc == 0 and out == "A1: DIF_NEEDLE_R1C1\n", f"dif_str: rc={rc} out={out!r}"
            rc, out = res["dif_num"]
            assert rc == 0 and out == "B1: 777\n", f"dif_num: rc={rc} out={out!r}"
            rc, out = res["dbt_memo"]
            assert rc == 0 and out == "MEMO#1: DBT_MEMO_NEEDLE\n", f"dbt_memo: rc={rc} out={out!r}"
            rc, out = res["dbt_eof"]
            assert rc == 1 and out == "", f"dbt_eof: rc={rc} out={out!r}"
            rc, out = res["fpt_memo"]
            assert rc == 0 and out == "MEMO#8: FPT_MEMO_NEEDLE\n", f"fpt_memo: rc={rc} out={out!r}"

        def t_arc_extra() -> None:
            rc, out = res["arj_needle"]
            assert rc == 0 and out == "fixtures\\SAMPLE.ARJ:ARJNOTE.TXT:ARJ_NEEDLE_01\n", f"arj: rc={rc} out={out!r}"
            rc, out = res["lzh_store"]
            assert rc == 0 and out == "fixtures\\SAMPLE.LZH:LZH0.TXT:LZH_STORE_NEEDLE\n", f"lzh0: rc={rc} out={out!r}"
            rc, out = res["lzh_lz5"]
            assert rc == 0 and "LZH_LZ5_NEEDLE" in out and "LZH5.TXT" in out, f"lzh5: rc={rc} out={out!r}"
            rc, out = res["arc_store"]
            assert rc == 0 and "ARC_STORE_NEEDLE" in out, f"arc_st: rc={rc} out={out!r}"
            rc, out = res["arc_rle"]
            assert rc == 0 and out == "fixtures\\SAMPLE.ARC:ARCRLE.TXT:ARC_RLE_AAAAABBB\n", f"arc_rle: rc={rc} out={out!r}"
            rc, out = res["zoo_act"]
            assert rc == 0 and out == "fixtures\\SAMPLE.ZOO:ZOOACT.TXT:ZOO_ACTIVE_NEEDLE\n", f"zoo_act: rc={rc} out={out!r}"
            rc, out = res["zoo_del"]
            assert rc == 1 and out == "", f"zoo_del: rc={rc} out={out!r}"
            rc, out = res["cab_none"]
            assert rc == 0 and "CAB_NONE_NEEDLE" in out, f"cab_none: rc={rc} out={out!r}"
            rc, out = res["cab_mszip"]
            assert rc == 0 and "CAB_MSZIP_NEEDLE" in out, f"cab_mszip: rc={rc} out={out!r}"

        def t_bbs_extra() -> None:
            rc, out = res["qwk_ctl"]
            assert rc == 0 and out == "fixtures\\SAMPLE.QWK:CONTROL.DAT:BBS_CONTROL_TOKEN\n", f"qwk_ctl: rc={rc} out={out!r}"
            rc, out = res["qwk_hdr"]
            assert rc == 0 and out == "fixtures\\SAMPLE.QWK:MESSAGES.DAT:From: SYSOP | To: ALL | Subject: QWK Test\n", (
                f"qwk_hdr: rc={rc} out={out!r}"
            )
            rc, out = res["qwk_msg"]
            assert rc == 0 and out == "fixtures\\SAMPLE.QWK:MESSAGES.DAT:QWK_MSG_NEEDLE\n", f"qwk_msg: rc={rc} out={out!r}"
            rc, out = res["pkt_msg"]
            assert rc == 0 and out == "FIDO_PKT_NEEDLE\n", f"pkt: rc={rc} out={out!r}"
            rc, out = res["msg_body"]
            assert rc == 0 and out == "FIDO_MSG_NEEDLE\n", f"msg: rc={rc} out={out!r}"
            rc, out = res["mbx_msg"]
            assert rc == 0 and out == "Second mail: MBX_MSG_TWO\n", f"mbx: rc={rc} out={out!r}"

        def t_sys_extra() -> None:
            rc, out = res["img_root"]
            assert rc == 0 and out == "fixtures\\SAMPLE.IMG:README.TXT:Root file: FAT12_ROOT_NEEDLE\n", f"img_root: rc={rc} out={out!r}"
            rc, out = res["img_sub"]
            assert rc == 0 and out == "fixtures\\SAMPLE.IMG:DOCS/INSIDE.TXT:Subdir file: FAT12_SUBDIR_NEEDLE\n", f"img_sub: rc={rc} out={out!r}"
            rc, out = res["img_rtf"]
            assert rc == 0 and out == "fixtures\\SAMPLE.IMG:DOCS/NOTE.RTF:Inside image: FAT12_NESTED_RTF\n", f"img_rtf: rc={rc} out={out!r}"
            rc, out = res["dll_mod"]
            assert rc == 0 and out == "NE-MOD: DEMO16\n", f"dll_mod: rc={rc} out={out!r}"
            rc, out = res["dll_desc"]
            assert rc == 0 and out == "NE-DESC: Demo 16-bit Module\n", f"dll_desc: rc={rc} out={out!r}"
            rc, out = res["dll_str"]
            assert rc == 0 and out == "NE_EMBEDDED_STRING\n", f"dll_str: rc={rc} out={out!r}"

        def t_tesla_valve() -> None:
            rc, out = res["tv_build"]
            assert rc == 0 and "tv-build:" in out and "PACK0000.TVP" not in out or rc == 0, f"tv_build: rc={rc} out={out!r}"
            assert "tv-build:" in out, f"tv_build: out={out!r}"

            rc, out = res["tv_inspect"]
            assert rc == 0 and "PACK0000.TVP" in out and "Tesla Valve Store:" in out, f"tv_inspect: rc={rc} out={out!r}"

            rc, out = res["tv_search_nested"]
            assert rc == 0 and out == "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n", f"tv_nested: rc={rc} out={out!r}"

            rc, out = res["tv_search_icase_count"]
            assert rc == 0 and "fixtures\\HELLO.TXT:3\n" in out, f"tv_icase: rc={rc} out={out!r}"

            rc, out = res["tv_search_pruned"]
            assert rc == 1 and out == "", f"tv_pruned: rc={rc} out={out!r}"

            rc, out = res["tv_interop_16_reads_32"]
            assert rc == 0 and out == "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n", (
                f"interop 16 reads 32: rc={rc} out={out!r}"
            )

            rc, out = res["tv_interop_16_build"]
            assert rc == 0 and "tv-build:" in out, f"interop 16 build: rc={rc} out={out!r}"

            rc, out = res["tv_interop_32_inspects_16"]
            assert rc == 0 and "PACK0000.TVP" in out, f"interop 32 inspects 16: rc={rc} out={out!r}"

            rc, out = res["tv_interop_32_reads_16"]
            assert rc == 0 and out == "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n", (
                f"interop 32 reads 16: rc={rc} out={out!r}"
            )

            rc, out = res["tv_interop_32_pruned_16"]
            assert rc == 1 and out == "", f"interop 32 pruned 16: rc={rc} out={out!r}"

        check("version", t_version)
        check("fixed_literal", t_fixed_literal)
        check("regex_features", t_regex_features)
        check("flags", t_flags)
        check("no_match", t_no_match)
        check("errors_exit_2", t_errors_exit_2)
        check("walk", t_walk)
        check("binary", t_binary)
        check("rtf", t_rtf)
        check("dbf", t_dbf)
        check("wordstar", t_ws)
        check("zip", t_zip)
        check("wordperfect", t_wordperfect)
        check("lotus", t_lotus)
        check("doc_extra", t_doc_extra)
        check("tab_extra", t_tab_extra)
        check("arc_extra", t_arc_extra)
        check("bbs_extra", t_bbs_extra)
        check("sys_extra", t_sys_extra)
        check("tesla_valve", t_tesla_valve)

        failed = 0
        for name, fn in checks:
            try:
                fn()
                print(f"PASS: {name}")
            except AssertionError as exc:
                print(f"FAIL: {name}: {exc}")
                failed += 1
        print(f"\nSummary: {len(checks) - failed}/{len(checks)} passed")
        return 1 if failed else 0
    finally:
        if os.path.exists(TMP_DIR):
            shutil.rmtree(TMP_DIR)


if __name__ == "__main__":
    sys.exit(main())
