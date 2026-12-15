#!/usr/bin/env python3
"""Tests for ./run_phase2.sh, the Phase 2 runner: commands, menu, files, exit codes.

Run from anywhere:  python3 LexicalAnalyzerGenerator/tests/phase2_suite/run_cli_tests.py
(or `make phase2_tests` in LexicalAnalyzerGenerator). Uses temporary folders only; it never edits
phase2_input/. The menu tests write to phase2_output/, which is the menu's normal results folder.
"""
import os
import pty
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SCRIPT = REPO / "run_phase2.sh"

GRAMMAR = (REPO / "phase2_input" / "grammar.cfg").read_text()
GOOD_PROGRAM = "int x;\nx = 5;\nif (x > 2)\n{\n    x = 0;\n}\nelse\n{\n    x = 1;\n}\n"
BAD_PROGRAM = "int x;\nx = 5;\nif (x > 2)\n{\n    x = 0;\n}\n"
FULL_FILES = ["1_grammar.txt", "2_transformed_grammar.txt", "3_first_follow.txt", "4_parsing_table.txt",
              "4_parsing_table_grid.txt", "5_tokens.txt", "6_derivation.txt", "7_errors.txt"]
TRANSFORM_FILES = ["1_original_grammar.txt", "2_transform_steps.txt", "3_transformed_grammar.txt"]

passed = failed = 0


def check(ok, what, detail=""):
    global passed, failed
    if ok:
        passed += 1
    else:
        failed += 1
        print(f"  FAIL: {what}" + (f"\n        {detail[-600:]}" if detail else ""))


def run(args, cwd, stdin=subprocess.DEVNULL):
    p = subprocess.run([str(SCRIPT), *args], cwd=cwd, stdin=stdin, capture_output=True, text=True, timeout=300)
    return p.returncode, p.stdout + p.stderr


def run_menu(keys):
    """Runs the script with a terminal as input (so the menu opens) and types `keys`."""
    master, slave = pty.openpty()
    try:
        os.write(master, keys.encode())
        p = subprocess.run([str(SCRIPT)], cwd=REPO, stdin=slave, capture_output=True, text=True, timeout=300)
    finally:
        os.close(slave)
        os.close(master)
    return p.returncode, p.stdout + p.stderr


def files_in(folder):
    return sorted(f.name for f in Path(folder).iterdir()) if Path(folder).exists() else []


def main():
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "grammar.cfg").write_text(GRAMMAR)
        (tmp / "good.txt").write_text(GOOD_PROGRAM)
        (tmp / "bad.txt").write_text(BAD_PROGRAM)
        (tmp / "rules.txt").write_text((REPO / "phase2_input" / "lexical_rules.txt").read_text())
        files = ["-g", "grammar.cfg", "-r", "rules.txt"]

        print("[help and wrong usage]")
        code, out = run(["-h"], tmp)
        check(code == 0 and "full-no-transform" in out and "transform" in out, "-h shows the commands", out)
        code, out = run(["--bogus"], tmp)
        check(code == 2 and "unknown command or option" in out, "unknown option: exit 2 with a message", out)
        code, out = run(["full", "-g"], tmp)
        check(code == 2 and "needs a file name" in out, "option without a value: exit 2", out)

        print("[missing files]")
        for flag, name in [("-g", "grammar"), ("-i", "program"), ("-r", "lexical rules")]:
            args = ["full", "-g", "grammar.cfg", "-i", "good.txt", "-r", "rules.txt", "-o", "out_missing"]
            args[args.index(flag) + 1] = "nope.txt"
            code, out = run(args, tmp)
            check(code == 2 and f"{name} file not found: nope.txt" in out, f"missing {name} file: exit 2 and named", out)
            check(not any(f.endswith(".txt") for f in files_in(tmp / "out_missing")),
                  f"missing {name} file: no result files written")
        (tmp / "broken.cfg").write_text("S ::= 'a' |\n")
        code, out = run(["grammar", "-g", "broken.cfg", "-o", "out_broken"], tmp)
        check(code == 2 and "grammar line 1" in out, "malformed grammar: exit 2 with the line number", out)

        print("[whole pipeline WITH transformation]")
        code, out = run(["full", *files, "-i", "good.txt", "-o", "out_good"], tmp)
        check(code == 0 and "RESULT: ACCEPTED" in out, "valid program: ACCEPTED, exit 0", out)
        check(files_in(tmp / "out_good") == sorted(FULL_FILES), "all 8 result files written", str(files_in(tmp / "out_good")))
        sections = ["1. Grammar as read", "2. Grammar transformation", "3. FIRST and FOLLOW", "4. Predictive parsing table",
                    "5. Phase 1 lexer", "6. Leftmost derivation", "7. Errors"]
        positions = [out.find(s) for s in sections]
        check(all(p >= 0 for p in positions) and positions == sorted(positions), "all 7 sections printed in order")
        check((tmp / "out_good" / "7_errors.txt").read_text() == "(none)\n", "no errors recorded for a valid program")
        derivation = (tmp / "out_good" / "6_derivation.txt").read_text().splitlines()
        check(derivation[0] == "METHOD_BODY" and derivation[-1].startswith("int id ;") and "else" in derivation[-1],
              "derivation file goes from the start symbol to the token sequence", "\n".join(derivation[-2:]))
        check("Grammar is LL(1)." in (tmp / "out_good" / "4_parsing_table.txt").read_text(), "table file has the LL(1) verdict")
        check("synch" in (tmp / "out_good" / "4_parsing_table_grid.txt").read_text(), "grid file has synch cells")
        check("relop" in (tmp / "out_good" / "5_tokens.txt").read_text(), "token file lists the token classes")

        code, out = run(["full", *files, "-i", "bad.txt", "-o", "out_bad"], tmp)
        check(code == 1 and "RESULT: REJECTED" in out and "Missing 'else'" in out, "invalid program: REJECTED, exit 1", out)
        check("Missing 'else'" in (tmp / "out_bad" / "7_errors.txt").read_text(), "errors saved to 7_errors.txt")

        print("[whole pipeline WITHOUT transformation]")
        code, out = run(["full-no-transform", *files, "-i", "good.txt", "-o", "out_raw"], tmp)
        check(code == 1 and "WITHOUT grammar transformation" in out, "full-no-transform: exit 1 (grammar not LL(1))", out)
        check("Skipped" in (tmp / "out_raw" / "2_transformed_grammar.txt").read_text(), "transformation reported as skipped")
        check("Grammar is NOT LL(1)" in out and "Conflict at" in out, "conflicts are listed", out)
        check("parsing did not start" in (tmp / "out_raw" / "6_derivation.txt").read_text(), "no derivation for a non-LL(1) grammar")
        code2, out2 = run(["full", "--no-transform", *files, "-i", "good.txt", "-o", "out_raw2"], tmp)
        check(code2 == 1 and "WITHOUT grammar transformation" in out2, "'full --no-transform' is the same as full-no-transform")
        (tmp / "ll1.cfg").write_text((REPO / "LexicalAnalyzerGenerator" / "input" / "java_subset.cfg").read_text())
        (tmp / "class.txt").write_text("public class A { int x; x = 5; }")
        code, out = run(["full-no-transform", "-g", "ll1.cfg", "-r", "rules.txt", "-i", "class.txt", "-o", "out_ll1"], tmp)
        check(code == 0 and "RESULT: ACCEPTED" in out, "an LL(1) grammar runs fine without transformation", out)

        print("[grammar split over several lines]")
        multi = ("METHOD_BODY ::= STATEMENT_LIST\n"
                 "STATEMENT_LIST ::= STATEMENT\n"
                 "                 | STATEMENT_LIST STATEMENT\n"
                 "STATEMENT ::= DECLARATION\n"
                 "            | ASSIGNMENT\n"
                 "DECLARATION ::= 'int' 'id' ';'\n"
                 "ASSIGNMENT ::= 'id' '='\n"
                 "               'num' ';'\n")
        (tmp / "multi.cfg").write_text(multi)
        (tmp / "multi.txt").write_text("int x; x = 5;")
        code, out = run(["full", "-g", "multi.cfg", "-r", "rules.txt", "-i", "multi.txt", "-o", "out_multi"], tmp)
        check(code == 0 and "RESULT: ACCEPTED" in out, "a grammar with rules over several lines runs end to end", out)
        check("STATEMENT ::= DECLARATION | ASSIGNMENT" in (tmp / "out_multi" / "1_grammar.txt").read_text(),
              "continuation lines are joined into one rule", (tmp / "out_multi" / "1_grammar.txt").read_text())
        (tmp / "multi_bad.cfg").write_text("S ::= 'a'\n    | Missing\n")
        code, out = run(["grammar", "-g", "multi_bad.cfg", "-o", "out_multi_bad"], tmp)
        check(code == 2 and "grammar line 2: undefined nonterminal 'Missing'" in out,
              "an error on a continuation line reports that line", out)

        print("[backslash escapes in the grammar]")
        (tmp / "esc.cfg").write_text("S ::= 'id' T\nT ::= \\| 'id' T\n   | '\\=' 'id' T\n   | \\L\n")
        code, out = run(["grammar", "-g", "esc.cfg", "-o", "out_esc"], tmp)
        check(code == 0 and "T ::= '|' 'id' T | '=' 'id' T | \\L" in out,
              "escaped | and = are read as terminals", out)

        print("[grammar transformation alone]")
        code, out = run(["transform", "-g", "grammar.cfg", "-o", "out_tr"], tmp)
        check(code == 0, "transform: exit 0 when the result is LL(1)", out)
        check(files_in(tmp / "out_tr") == sorted(TRANSFORM_FILES), "transform writes exactly its 3 files", str(files_in(tmp / "out_tr")))
        check("Grammar is NOT LL(1)" in (tmp / "out_tr" / "1_original_grammar.txt").read_text(), "original grammar shown as not LL(1)")
        check("Removed left recursion" in (tmp / "out_tr" / "2_transform_steps.txt").read_text()
              and "Left factored" in (tmp / "out_tr" / "2_transform_steps.txt").read_text(), "steps list recursion removal and factoring")
        check("Grammar is LL(1)." in (tmp / "out_tr" / "3_transformed_grammar.txt").read_text(), "transformed grammar shown as LL(1)")
        check("Program file" not in out, "transform does not need the program file")
        (tmp / "dangle.cfg").write_text("S ::= 'a' 'b' S | 'a' 'b' S 'c' S | 'd'\n")
        code, out = run(["transform", "-g", "dangle.cfg", "-o", "out_dangle"], tmp)
        check(code == 1 and "NOT LL(1)" in out, "transform: exit 1 when the result is still not LL(1)", out)

        print("[single steps]")
        expect = {"grammar": (0, "Grammar as read"), "first-follow": (0, "FOLLOW("), "table": (0, "Grammar is LL(1)."),
                  "tokens": (0, "relop"), "parse": (0, "RESULT: ACCEPTED")}
        for step, (want, text) in expect.items():
            code, out = run([step, *files, "-i", "good.txt", "-o", f"out_{step}"], tmp)
            check(code == want and text in out, f"{step}: exit {want} and shows '{text}'", out)
        code, out = run(["table", "--no-transform", *files, "-o", "out_t"], tmp)
        check(code == 1 and "NOT LL(1)" in out, "table --no-transform: exit 1 with conflicts", out)
        code, out = run(["parse", *files, "-i", "bad.txt", "-o", "out_p"], tmp)
        check(code == 1 and "RESULT: REJECTED" in out, "parse of an invalid program: exit 1", out)
        code, out = run(["tokens", "-i", "good.txt", "-r", "rules.txt", "-o", "out_tok"], tmp)
        check(files_in(tmp / "out_tok") == ["tokens.txt"], "tokens writes tokens.txt only", str(files_in(tmp / "out_tok")))

        print("[results folder]")
        out_dir = tmp / "shared"
        out_dir.mkdir()
        (out_dir / "my_notes.txt").write_text("keep me")
        run(["full", *files, "-i", "good.txt", "-o", "shared"], tmp)
        run(["transform", "-g", "grammar.cfg", "-o", "shared"], tmp)
        left = files_in(out_dir)
        check("6_derivation.txt" not in left and "1_original_grammar.txt" in left, "old results are removed by the next run", str(left))
        check((out_dir / "my_notes.txt").read_text() == "keep me", "other files in the results folder are left alone")

        print("[paths and working folder]")
        sub = tmp / "elsewhere"
        sub.mkdir()
        code, out = run(["full", "-g", "../grammar.cfg", "-i", "../good.txt", "-r", "../rules.txt", "-o", "res"], sub)
        check(code == 0 and (sub / "res" / "6_derivation.txt").exists(), "relative paths are read from the current folder", out)
        code, out = run(["grammar"], tmp)
        check(code == 0 and str(REPO / "phase2_input" / "grammar.cfg") in out, "defaults come from phase2_input/ from any folder", out)

        print("[menu]")
        code, out = run_menu("3\n\nq\n")
        check(code == 0 and "Choose an option" in out and "Grammar transformation" in out, "menu option 3 runs the transformation", out)
        code, out = run_menu("9\nq\n")
        check(code == 0 and "Unknown option '9'" in out, "menu rejects an unknown choice and asks again", out)
        code, out = run_menu("2\n\n1\nq\n")
        check(code == 0 and "WITHOUT grammar transformation" in out and "WITH grammar transformation" in out,
              "menu runs options 2 and then 1 in one session", out)
        code, out = run([], REPO)
        check("Whole pipeline WITH grammar transformation" in out and "Choose an option" not in out,
              "without a terminal, no arguments runs the whole pipeline", out)

    print(f"\n================ run_phase2.sh tests ================\n  passed: {passed}\n  failed: {failed}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
