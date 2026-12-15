#!/usr/bin/env bash
# Phase 2 (LL(1) parser generator) runner.
#
# 1. Put your files in phase2_input/:
#      grammar.cfg        the context-free grammar
#      program.txt        the program to parse
#      lexical_rules.txt  the Phase 1 lexer rules
# 2. Run ./run_phase2.sh and pick an option from the menu, or name it directly:
#
#      ./run_phase2.sh full                 whole pipeline WITH grammar transformation
#      ./run_phase2.sh full-no-transform    whole pipeline WITHOUT grammar transformation
#      ./run_phase2.sh transform            grammar transformation alone, with its result
#
#    Single steps: grammar, first-follow, table, tokens, parse (add --no-transform to skip the transformation).
#    Other files:  -g grammar.cfg  -i program.txt  -r lexical_rules.txt  -o results_folder
#
# Results are printed and saved in phase2_output/.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT="$ROOT/LexicalAnalyzerGenerator"
TOOL="$PROJECT/bin/phase2"

build() {
    # Rebuilds only when a source file changed; compiler output is shown only on failure.
    if [[ ! -x "$TOOL" ]]; then echo "Building the Phase 2 tool (first run takes about 20 seconds)..."; fi
    local log
    if ! log=$(make -s -C "$PROJECT" phase2_tool 2>&1); then
        echo "$log" >&2
        echo "Build failed." >&2
        exit 2
    fi
}

menu() {
    while true; do
        cat <<EOF

=============================================================
  Phase 2: LL(1) Parser Generator
=============================================================
  Input files (edit them, save, then choose an option):
    grammar  : phase2_input/grammar.cfg
    program  : phase2_input/program.txt
    lexer    : phase2_input/lexical_rules.txt
  Results are saved in phase2_output/

  1) Whole pipeline WITH grammar transformation
  2) Whole pipeline WITHOUT grammar transformation
  3) Grammar transformation only

  Single steps (with grammar transformation):
  4) Grammar as read        5) FIRST and FOLLOW sets
  6) Parsing table          7) Tokens (Phase 1 lexer)
  8) Parse (derivation and errors)

  q) Quit
=============================================================
EOF
        read -r -p "Choose an option: " choice || exit 0
        local args
        case "$choice" in
            1) args=(full) ;;
            2) args=(full-no-transform) ;;
            3) args=(transform) ;;
            4) args=(grammar) ;;
            5) args=(first-follow) ;;
            6) args=(table) ;;
            7) args=(tokens) ;;
            8) args=(parse) ;;
            q|Q|quit|exit) exit 0 ;;
            *) echo "Unknown option '$choice'."; continue ;;
        esac
        echo
        "$TOOL" "${args[@]}"
        echo
        read -r -p "Press Enter to return to the menu (q to quit): " again || exit 0
        [[ "$again" == q || "$again" == Q ]] && exit 0
    done
}

build
if [[ $# -eq 0 ]]; then
    if [[ -t 0 ]]; then menu; else exec "$TOOL" full; fi
else
    exec "$TOOL" "$@"
fi
