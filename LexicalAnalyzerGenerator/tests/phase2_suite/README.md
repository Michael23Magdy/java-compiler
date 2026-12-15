# Phase 2 tests

To run every Phase 2 test, run this from the repository root:

```sh
make -C LexicalAnalyzerGenerator phase2_tests
```

The first build takes about 20 seconds. The tests run in a few seconds and the command stops at the first failing group.

| Group | File | What it checks |
|---|---|---|
| Unit tests (team) | `tests/first_follow_tests.cpp`, `parsing_table_tests.cpp`, `parser_tests.cpp`, `grammar_transform_tests.cpp` | Each component on its own |
| Grammar reader fixtures | `tests/grammar_reader/run_tests.py` | Valid and invalid grammar files |
| Phase 2 suite | `tests/phase2_suite/phase2_suite_tests.cpp` | All parts together (see below) |
| Runner tests | `tests/phase2_suite/run_cli_tests.py` | `run_phase2.sh`: commands, menu, files, exit codes |

## What the Phase 2 suite covers

1. **Grammar reader:** rules, comments, escapes, forward references, repeated left sides, and every error message, including its line number.
2. **FIRST and FOLLOW:** the Dragon book grammar 4.28, nullable prefixes and chains, a left-recursive grammar, and the spec grammar.
3. **Parsing table:** every cell of the Dragon book table (figure 4.17), synch cells, and LL(1) conflict detection. The conflict cases are left recursion, a common prefix, dangling else, an ambiguous grammar and two nullable alternatives.
4. **Grammar transformation (bonus):** 11 grammars covering direct, indirect and three-way left recursion and left factoring. For each one the suite checks three things:
   - no left recursion or common prefix remains
   - the transformed grammar generates **exactly the same strings** as the original, up to a fixed length
   - when the result is LL(1), the parser accepts exactly those strings out of every possible string up to that length
5. **Parser with the Phase 1 lexer:** valid programs for the spec grammar and `input/java_subset.cfg`. Every accepted program's derivation is checked to be a correct leftmost derivation of its tokens. A grammar that is not LL(1) must be reported and not parsed.
6. **Panic-mode recovery:**
   - a missing terminal is inserted
   - a nonterminal on a synch cell is popped
   - an unexpected token is discarded
   - extra tokens and an early end of input are reported
   - a lexical error is reported
   - parsing resumes after an error and finds later ones
7. **Random tests:**
   - 300 random valid programs generated from the grammar must all be accepted with correct derivations.
   - 400 random token sequences must never crash or hang, and are accepted exactly when no error is reported.

## Known gaps

A requirement from `Phase 2.pdf` that the code does not meet yet is reported as **KNOWN GAP** and does not fail the run. When one starts passing, it is reported as **GAP NOW PASSES**. Move that check into the normal checks.
