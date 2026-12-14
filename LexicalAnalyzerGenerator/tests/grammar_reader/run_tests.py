#!/usr/bin/env python3
"""Build the grammar reader demo, run all input fixtures, and save their output."""

from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[1]
SOURCE = PROJECT / "src/parser/GrammarReader.cpp"
PRINTER = HERE / "print_grammar.cpp"
CASES = sorted(
    [(path.name, 0) for path in HERE.glob("valid_*.txt")]
    + [("input.txt", 0)]
    + [(path.name, 1) for path in HERE.glob("invalid_*.txt")]
)


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="grammar-reader-") as temp_dir:
        executable = Path(temp_dir) / "grammar_reader_demo"
        build = subprocess.run(
            ["g++", "-std=c++17", f"-I{PROJECT / 'include'}", str(SOURCE), str(PRINTER), "-o", str(executable)],
            text=True,
            capture_output=True,
        )
        if build.returncode:
            raise SystemExit(build.stderr)

        output = []
        for filename, expected_status in CASES:
            result = subprocess.run(
                [str(executable), str(HERE / filename)],
                text=True,
                capture_output=True,
            )
            output.append(f"=== {filename} (exit {result.returncode}) ===")
            output.append((result.stdout or result.stderr).rstrip())
            if result.returncode != expected_status:
                raise SystemExit(f"{filename}: expected exit {expected_status}, got {result.returncode}")

        output_path = HERE / "output.txt"
        output_path.write_text("\n".join(output) + "\n", encoding="utf-8")
        print(f"Wrote {output_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
