#!/usr/bin/env python3
"""End-to-end tests for rgx16/RGX16.EXE running under emu2."""

import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join("rgx16", "RGX16.EXE")
TMP16 = os.path.join(ROOT, "TMP16")


def run_flavor(exe_name: str, *args: str) -> tuple[int, str, str]:
    exe_path = os.path.join("rgx16", exe_name)
    dos_args = [f'"{a}"' if (" " in a or "\t" in a) else a for a in args]
    proc = subprocess.run(
        ["emu2", exe_path, *dos_args],
        cwd=ROOT,
        capture_output=True,
        text=True,
        encoding="latin1",
        timeout=15,
    )
    stdout = proc.stdout.replace("\r\n", "\n")
    stderr = proc.stderr.replace("\r\n", "\n")
    return proc.returncode, stdout, stderr


def run_rgx(*args: str) -> tuple[int, str, str]:
    return run_flavor("RGX16.EXE", *args)


def main() -> int:
    tests = []

    def check(name: str, fn) -> None:
        tests.append((name, fn))

    def t_version() -> None:
        rc, out, _ = run_rgx("--version")
        assert rc == 0, f"expected rc 0, got {rc}"
        assert "rgx16 0.1.0" in out, f"unexpected version output: {out!r}"

    def t_version_short() -> None:
        rc, out, _ = run_rgx("-V")
        assert rc == 0, f"expected rc 0, got {rc}"
        assert "rgx16 0.1.0" in out, f"unexpected -V output: {out!r}"

    def t_fixed_literal() -> None:
        rc, out, _ = run_rgx("-F", "item-42", "fixtures/HELLO.TXT")
        assert rc == 0, f"rc={rc}"
        assert out == "Order item-42 processed\n", f"out={out!r}"

    def t_regex_features() -> None:
        rc, out, _ = run_rgx("^Hello", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "Hello from MS-DOS\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("error [0-9]+", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "Warning: error 503 on drive A\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("foo|HELLO", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "HELLO uppercase line\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx(r"item-\d+", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "Order item-42 processed\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("(cat|dog)", "fixtures/HELLO.TXT")
        assert rc == 0, f"rc={rc}"
        lines = out.strip().split("\n")
        assert len(lines) == 3, f"expected 3 lines, got {lines}"

    def t_flags_icase_linenum_count_files_invert_word() -> None:
        rc, out, _ = run_rgx("-i", "-n", "hello", "fixtures/HELLO.TXT")
        assert rc == 0, f"rc={rc}"
        assert out == (
            "1:Hello from MS-DOS\n"
            "2:HELLO uppercase line\n"
            "3:hello lowercase line\n"
        ), f"out={out!r}"

        rc, out, _ = run_rgx("-ic", "hello", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "3\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("-l", "HELLO", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "fixtures\\HELLO.TXT\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("-c", "-v", "a", "fixtures/HELLO.TXT")
        assert rc == 0, f"rc={rc}"
        # Lines without lowercase 'a': lines 1, 4 (empty), 5 -> 3 lines
        assert out == "3\n", f"out={out!r}"

        rc, out, _ = run_rgx("-w", "cat", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "A cat sat on the mat\n", f"rc={rc} out={out!r}"

    def t_no_match() -> None:
        rc, out, err = run_rgx("NO_SUCH_TOKEN_XYZ", "fixtures/HELLO.TXT")
        assert rc == 1, f"expected rc 1, got {rc} stderr={err!r}"
        assert out == "", f"expected empty stdout, got {out!r}"

    def t_errors_exit_2() -> None:
        rc, _, _ = run_rgx("[unclosed", "fixtures/HELLO.TXT")
        assert rc == 2, f"expected rc 2 for [unclosed, got {rc}"

        rc, _, _ = run_rgx("(bad", "fixtures/HELLO.TXT")
        assert rc == 2, f"expected rc 2 for (bad, got {rc}"

        rc, _, _ = run_rgx("--unknown-flag-xyz", "abc", "fixtures/HELLO.TXT")
        assert rc == 2, f"expected rc 2 for unknown flag, got {rc}"

    def t_recursive_walk() -> None:
        rc, out, err = run_rgx("DEEP_NEEDLE_8086", "fixtures")
        assert rc == 0, f"rc={rc} err={err!r}"
        assert "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n" == out, f"out={out!r}"

        rc, out, _ = run_rgx("-l", "Hello", "fixtures")
        assert rc == 0, f"rc={rc}"
        assert "fixtures\\HELLO.TXT\n" in out, f"out={out!r}"

    def t_binary_sniff() -> None:
        rc, out, _ = run_rgx("HIDDEN_IN_BIN", "fixtures/BINARY.DAT")
        assert rc == 1 and out == "", f"expected binary skip, rc={rc} out={out!r}"

        rc, out, _ = run_rgx("-a", "HIDDEN_IN_BIN", "fixtures/BINARY.DAT")
        assert rc == 0 and "HIDDEN_IN_BIN" in out, f"expected -a match, rc={rc} out={out!r}"

    def t_rtf_adapter() -> None:
        rc, out, _ = run_rgx("RTF_NEEDLE_99", "fixtures/SAMPLE.RTF")
        assert rc == 0 and out == "Secret token: RTF_NEEDLE_99\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("ABC", "fixtures/SAMPLE.RTF")
        assert rc == 0 and out == "Hex: ABC\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("Courier", "fixtures/SAMPLE.RTF")
        assert rc == 1 and out == "", f"fonttbl should be skipped, rc={rc} out={out!r}"

        rc, out, _ = run_rgx("--no-adapters", "Courier", "fixtures/SAMPLE.RTF")
        assert rc == 0 and "Courier" in out, f"--no-adapters should see raw RTF, rc={rc} out={out!r}"

    def t_dbf_adapter() -> None:
        rc, out, _ = run_rgx("DBF_NEEDLE_", "fixtures/SAMPLE.DBF")
        assert rc == 0, f"rc={rc}"
        assert out == (
            "ALICE | DBF_NEEDLE_ALPHA\n"
            "BOB | DBF_NEEDLE_BETA\n"
        ), f"out={out!r}"

        rc, out, _ = run_rgx("DELETED_SECRET", "fixtures/SAMPLE.DBF")
        assert rc == 1 and out == "", f"deleted DBF record should be skipped, rc={rc} out={out!r}"

    def t_wordstar_adapter() -> None:
        rc, out, _ = run_rgx("WORDSTAR_NEEDLE_86", "fixtures/SAMPLE.WS")
        assert rc == 0 and out == "Contains WORDSTAR_NEEDLE_86 inside text\n", f"rc={rc} out={out!r}"

        rc, out, _ = run_rgx("HEADER_IGNORED", "fixtures/SAMPLE.WS")
        assert rc == 1 and out == "", f"dot command should be skipped, rc={rc} out={out!r}"

    def t_zip_adapter() -> None:
        rc, out, _ = run_rgx("-H", "ZIP_STORE_NEEDLE_1", "fixtures/SAMPLE.ZIP")
        assert rc == 0, f"rc={rc}"
        assert out == "fixtures\\SAMPLE.ZIP:STORED.TXT:ZIP_STORE_NEEDLE_1\n", f"out={out!r}"

        rc, out, _ = run_rgx("-H", "ZIP_DEFLATE_NEEDLE_2", "fixtures/SAMPLE.ZIP")
        assert rc == 0, f"rc={rc}"
        assert (
            out == "fixtures\\SAMPLE.ZIP:DEFLATE.TXT:Target inside compressed stream: ZIP_DEFLATE_NEEDLE_2\n"
        ), f"out={out!r}"

    def t_wordperfect_adapter() -> None:
        rc, out, _ = run_rgx("WP5_NEEDLE_ALPHA", "fixtures/SAMPLE.WPD")
        assert rc == 0 and out == "WP5_NEEDLE_ALPHA\n", f"wp5 needle rc={rc} out={out!r}"

        rc, out, _ = run_rgx("WP5-DASH", "fixtures/SAMPLE.WPD")
        assert rc == 0 and out == "Col1\tCol2 WP5-DASH\n", f"wp5 dash rc={rc} out={out!r}"

        rc, out, _ = run_rgx("WP_HEADER_SKIP", "fixtures/SAMPLE.WPD")
        assert rc == 1 and out == "", f"wp5 header skip rc={rc} out={out!r}"

        rc, out, _ = run_rgx("WP5_FUNC_SKIP", "fixtures/SAMPLE.WPD")
        assert rc == 1 and out == "", f"wp5 func skip rc={rc} out={out!r}"

        rc, out, _ = run_rgx("--no-adapters", "-a", "WP_HEADER_SKIP", "fixtures/SAMPLE.WPD")
        assert rc == 0 and "WP_HEADER_SKIP" in out, f"wp5 no-adapters rc={rc} out={out!r}"

    def t_lotus_adapter() -> None:
        rc, out, _ = run_rgx("Quarter", "fixtures/SAMPLE.WK1")
        assert rc == 0 and out == "A1: Quarter Revenue\n", f"wk1 label1 rc={rc} out={out!r}"

        rc, out, _ = run_rgx("LOTUS_LABEL_NEEDLE", "fixtures/SAMPLE.WK1")
        assert rc == 0 and out == "B1: LOTUS_LABEL_NEEDLE\n", f"wk1 label2 rc={rc} out={out!r}"

        rc, out, _ = run_rgx("1994", "fixtures/SAMPLE.WK1")
        assert rc == 0 and out == "B2: 1994\n", f"wk1 int+ rc={rc} out={out!r}"

        rc, out, _ = run_rgx("C2: -42", "fixtures/SAMPLE.WK1")
        assert rc == 0 and out == "C2: -42\n", f"wk1 int- rc={rc} out={out!r}"

        rc, out, _ = run_rgx("AA10:", "fixtures/SAMPLE.WK1")
        assert rc == 0 and out == "AA10: LOTUS_AA10_CELL\n", f"wk1 aa10 rc={rc} out={out!r}"

        rc, out, _ = run_rgx("LOTUS_AFTER_EOF", "fixtures/SAMPLE.WK1")
        assert rc == 1 and out == "", f"wk1 eof rc={rc} out={out!r}"

    def t_tesla_valve_16() -> None:
        if os.path.exists(TMP16):
            shutil.rmtree(TMP16)
        os.makedirs(TMP16, exist_ok=True)
        try:
            rc, out, err = run_rgx("--tv-build", r"TMP16\TVS", "fixtures")
            assert rc == 0 and "tv-build:" in out, f"tv-build rc={rc} out={out!r} err={err!r}"

            rc, out, err = run_rgx("--tv-inspect", r"TMP16\TVS")
            assert rc == 0 and "PACK0000.TVP" in out and "Tesla Valve Store:" in out, (
                f"tv-inspect rc={rc} out={out!r} err={err!r}"
            )

            rc, out, _ = run_rgx("--tv", r"TMP16\TVS", "DEEP_NEEDLE_8086")
            assert rc == 0 and out == "fixtures\\SUBDIR\\NESTED.TXT:Found DEEP_NEEDLE_8086 here\n", (
                f"tv-search rc={rc} out={out!r}"
            )

            rc, out, _ = run_rgx("--tv", r"TMP16\TVS", "-ic", "hello")
            assert rc == 0 and "fixtures\\HELLO.TXT:3\n" in out, f"tv-icase rc={rc} out={out!r}"

            rc, out, _ = run_rgx("--tv", r"TMP16\TVS", "NO_SUCH_TOKEN_XYZ")
            assert rc == 1 and out == "", f"tv-pruned rc={rc} out={out!r}"
        finally:
            if os.path.exists(TMP16):
                shutil.rmtree(TMP16)

    def t_flavor_min() -> None:
        sz = os.path.getsize(os.path.join(ROOT, "rgx16", "RGX16MIN.EXE"))
        assert sz < 62000, f"RGX16MIN.EXE too large: {sz}"
        rc, out, _ = run_flavor("RGX16MIN.EXE", "--version")
        assert rc == 0 and "Minimal" in out, f"min ver rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16MIN.EXE", "item-42", "fixtures/HELLO.TXT")
        assert rc == 0 and out == "Order item-42 processed\n", f"min search rc={rc} out={out!r}"
        rc, _, _ = run_flavor("RGX16MIN.EXE", "--tv", "STORE", "foo")
        assert rc == 2, f"min --tv expected rc=2 got {rc}"

    def t_flavor_doc() -> None:
        rc, out, _ = run_flavor("RGX16DOC.EXE", "WORDDOS_NEEDLE_1", "fixtures/SAMPLE.DOC")
        assert rc == 0 and out == "Token: WORDDOS_NEEDLE_1\n", f"doc needle rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16DOC.EXE", "WORDDOS_TAIL_SKIP", "fixtures/SAMPLE.DOC")
        assert rc == 1 and out == "", f"doc tail skip rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16DOC.EXE", "DOS Interrupt Guide", "fixtures/SAMPLE.NG")
        assert rc == 0 and out == "Title: DOS Interrupt Guide\n", f"ng title rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16DOC.EXE", "NG_NEEDLE_INT21", "fixtures/SAMPLE.NG")
        assert rc == 0 and "Text: NG_NEEDLE_INT21\n" in out, f"ng needle rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16DOC.EXE", "ANSI NEEDLE_ART", "fixtures/SAMPLE.ANS")
        assert rc == 0 and out == "ANSI NEEDLE_ART\n", f"ans text rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16DOC.EXE", "Retro Banner", "fixtures/SAMPLE.ANS")
        assert rc == 0 and out == "SAUCE: Retro Banner | danalec | RGX\n", f"ans sauce rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16DOC.EXE", "WP5_NEEDLE_ALPHA", "fixtures/SAMPLE.WPD")
        assert rc == 0 and out == "WP5_NEEDLE_ALPHA\n", f"doc wpd rc={rc} out={out!r}"

    def t_flavor_tab() -> None:
        rc, out, _ = run_flavor("RGX16TAB.EXE", "QPRO_NEEDLE_99", "fixtures/SAMPLE.WQ1")
        assert rc == 0 and out == "C3: QPRO_NEEDLE_99\n", f"wq1 rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16TAB.EXE", "2026", "fixtures/SAMPLE.WQ1")
        assert rc == 0 and out == "B2: 2026\n", f"wq1 int rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16TAB.EXE", "SYLK_NEEDLE_A1", "fixtures/SAMPLE.SLK")
        assert rc == 0 and out == "A1: SYLK_NEEDLE_A1\n", f"slk str rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16TAB.EXE", "4096", "fixtures/SAMPLE.SLK")
        assert rc == 0 and out == "B2: 4096\n", f"slk num rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16TAB.EXE", "DIF_NEEDLE_R1C1", "fixtures/SAMPLE.DIF")
        assert rc == 0 and out == "A1: DIF_NEEDLE_R1C1\n", f"dif str rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16TAB.EXE", "777", "fixtures/SAMPLE.DIF")
        assert rc == 0 and out == "B1: 777\n", f"dif num rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16TAB.EXE", "DBT_MEMO_NEEDLE", "fixtures/SAMPLE.DBT")
        assert rc == 0 and out == "MEMO#1: DBT_MEMO_NEEDLE\n", f"dbt rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16TAB.EXE", "DBT_AFTER_EOF_SKIP", "fixtures/SAMPLE.DBT")
        assert rc == 1 and out == "", f"dbt eof rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16TAB.EXE", "FPT_MEMO_NEEDLE", "fixtures/SAMPLE.FPT")
        assert rc == 0 and out == "MEMO#8: FPT_MEMO_NEEDLE\n", f"fpt rc={rc} out={out!r}"

    def t_flavor_arc() -> None:
        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "ARJ_NEEDLE_01", "fixtures/SAMPLE.ARJ")
        assert rc == 0 and out == "fixtures\\SAMPLE.ARJ:ARJNOTE.TXT:ARJ_NEEDLE_01\n", f"arj rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "LZH_STORE_NEEDLE", "fixtures/SAMPLE.LZH")
        assert rc == 0 and out == "fixtures\\SAMPLE.LZH:LZH0.TXT:LZH_STORE_NEEDLE\n", f"lzh0 rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "ARC_STORE_NEEDLE", "fixtures/SAMPLE.ARC")
        assert rc == 0 and "ARC_STORE_NEEDLE\n" in out, f"arc st rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "ARC_RLE_AAAAABBB", "fixtures/SAMPLE.ARC")
        assert rc == 0 and out == "fixtures\\SAMPLE.ARC:ARCRLE.TXT:ARC_RLE_AAAAABBB\n", f"arc rle rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "ZOO_ACTIVE_NEEDLE", "fixtures/SAMPLE.ZOO")
        assert rc == 0 and out == "fixtures\\SAMPLE.ZOO:ZOOACT.TXT:ZOO_ACTIVE_NEEDLE\n", f"zoo act rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "ZOO_DELETED_SKIP", "fixtures/SAMPLE.ZOO")
        assert rc == 1 and out == "", f"zoo del rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "CAB_NONE_NEEDLE", "fixtures/SAMPLE.CAB")
        assert rc == 0 and "CAB_NONE_NEEDLE\n" in out, f"cab none rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16ARC.EXE", "-H", "CAB_MSZIP_NEEDLE", "fixtures/SAMPLE.CAB")
        assert rc == 0 and "CAB_MSZIP_NEEDLE\n" in out, f"cab mszip rc={rc} out={out!r}"

    def t_flavor_bbs() -> None:
        rc, out, _ = run_flavor("RGX16BBS.EXE", "-H", "BBS_CONTROL_TOKEN", "fixtures/SAMPLE.QWK")
        assert rc == 0 and out == "fixtures\\SAMPLE.QWK:CONTROL.DAT:BBS_CONTROL_TOKEN\n", f"qwk ctl rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16BBS.EXE", "-H", "Subject: QWK Test", "fixtures/SAMPLE.QWK")
        assert rc == 0 and out == "fixtures\\SAMPLE.QWK:MESSAGES.DAT:From: SYSOP | To: ALL | Subject: QWK Test\n", (
            f"qwk hdr rc={rc} out={out!r}"
        )
        rc, out, _ = run_flavor("RGX16BBS.EXE", "-H", "QWK_MSG_NEEDLE", "fixtures/SAMPLE.QWK")
        assert rc == 0 and out == "fixtures\\SAMPLE.QWK:MESSAGES.DAT:QWK_MSG_NEEDLE\n", f"qwk msg rc={rc} out={out!r}"

        rc, out, _ = run_flavor("RGX16BBS.EXE", "FIDO_PKT_NEEDLE", "fixtures/SAMPLE.PKT")
        assert rc == 0 and out == "FIDO_PKT_NEEDLE\n", f"pkt rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16BBS.EXE", "FIDO_MSG_NEEDLE", "fixtures/SAMPLE.MSG")
        assert rc == 0 and out == "FIDO_MSG_NEEDLE\n", f"msg rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16BBS.EXE", "MBX_MSG_TWO", "fixtures/SAMPLE.MBX")
        assert rc == 0 and out == "Second mail: MBX_MSG_TWO\n", f"mbx rc={rc} out={out!r}"

    def t_flavor_sys() -> None:
        rc, out, _ = run_flavor("RGX16SYS.EXE", "-H", "FAT12_ROOT_NEEDLE", "fixtures/SAMPLE.IMG")
        assert rc == 0 and out == "fixtures\\SAMPLE.IMG:README.TXT:Root file: FAT12_ROOT_NEEDLE\n", (
            f"img root rc={rc} out={out!r}"
        )
        rc, out, _ = run_flavor("RGX16SYS.EXE", "-H", "FAT12_SUBDIR_NEEDLE", "fixtures/SAMPLE.IMG")
        assert rc == 0 and out == "fixtures\\SAMPLE.IMG:DOCS/INSIDE.TXT:Subdir file: FAT12_SUBDIR_NEEDLE\n", (
            f"img sub rc={rc} out={out!r}"
        )

        rc, out, _ = run_flavor("RGX16SYS.EXE", "NE-MOD:", "fixtures/SAMPLE.DLL")
        assert rc == 0 and out == "NE-MOD: DEMO16\n", f"dll mod rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16SYS.EXE", "NE-DESC:", "fixtures/SAMPLE.DLL")
        assert rc == 0 and out == "NE-DESC: Demo 16-bit Module\n", f"dll desc rc={rc} out={out!r}"
        rc, out, _ = run_flavor("RGX16SYS.EXE", "NE_EMBEDDED_STRING", "fixtures/SAMPLE.DLL")
        assert rc == 0 and out == "NE_EMBEDDED_STRING\n", f"dll str rc={rc} out={out!r}"

    check("version", t_version)
    check("version_short", t_version_short)
    check("fixed_literal", t_fixed_literal)
    check("regex_features", t_regex_features)
    check("flags_icase_linenum_count_files_invert_word", t_flags_icase_linenum_count_files_invert_word)
    check("no_match", t_no_match)
    check("errors_exit_2", t_errors_exit_2)
    check("recursive_walk", t_recursive_walk)
    check("binary_sniff", t_binary_sniff)
    check("rtf_adapter", t_rtf_adapter)
    check("dbf_adapter", t_dbf_adapter)
    check("wordstar_adapter", t_wordstar_adapter)
    check("zip_adapter", t_zip_adapter)
    check("wordperfect_adapter", t_wordperfect_adapter)
    check("lotus_adapter", t_lotus_adapter)
    check("tesla_valve_16", t_tesla_valve_16)
    check("flavor_min", t_flavor_min)
    check("flavor_doc", t_flavor_doc)
    check("flavor_tab", t_flavor_tab)
    check("flavor_arc", t_flavor_arc)
    check("flavor_bbs", t_flavor_bbs)
    check("flavor_sys", t_flavor_sys)

    failed = 0
    for name, fn in tests:
        try:
            fn()
            print(f"PASS: {name}")
        except AssertionError as exc:
            print(f"FAIL: {name}: {exc}")
            failed += 1
        except Exception as exc:
            print(f"ERROR: {name}: {exc}")
            failed += 1

    print(f"\nSummary: {len(tests) - failed}/{len(tests)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
