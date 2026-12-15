./run_phase2.sh











# Phase 2 input files

Edit these files, save them, then run `./run_phase2.sh` from the repository root.

| File | What it is |
|---|---|
| `grammar.cfg` | The context-free grammar. Start each rule with `LHS ::= ...`. A rule can continue on the following lines, for example with each alternative on its own line starting with `\|`. Write a reserved symbol with a backslash, e.g. `'\|'` or `\=`. Use `\|` between alternatives, put terminals in single quotes (`'id'`, `';'`) and write `\L` for epsilon. The first rule's left side is the start symbol. |
| `program.txt` | The program to parse. |
| `lexical_rules.txt` | The Phase 1 lexer rules that turn the program into tokens. |

A quoted terminal matches a token either by its class (`'id'`, `'num'`, `'relop'`, `'addop'`, `'mulop'`) or by its exact text (`'int'`, `';'`, `'='`).

## Running

`./run_phase2.sh` opens a menu:

```
1) Whole pipeline WITH grammar transformation
2) Whole pipeline WITHOUT grammar transformation
3) Grammar transformation only
4-8) Single steps: grammar, FIRST/FOLLOW, parsing table, tokens, parse
```

You can also run each option directly, without the menu:

```sh
./run_phase2.sh full                 # 1) whole pipeline WITH grammar transformation
./run_phase2.sh full-no-transform    # 2) whole pipeline WITHOUT grammar transformation
./run_phase2.sh transform            # 3) grammar transformation only
./run_phase2.sh grammar              # grammar as read
./run_phase2.sh first-follow         # FIRST and FOLLOW sets
./run_phase2.sh table                # predictive parsing table and LL(1) check
./run_phase2.sh tokens               # Phase 1 token stream
./run_phase2.sh parse                # leftmost derivation and error recovery
```

Add `--no-transform` to `first-follow`, `table` or `parse` to skip the transformation. To use files somewhere else without replacing these ones, give their paths: `-g grammar.cfg`, `-i program.txt`, `-r lexical_rules.txt` and `-o results_folder`.

## Results

Each run prints its results and also saves them in `phase2_output/`, replacing the previous run's files:

| Run | Files |
|---|---|
| Whole pipeline | `1_grammar.txt`, `2_transformed_grammar.txt`, `3_first_follow.txt`, `4_parsing_table.txt` (one line per cell), `4_parsing_table_grid.txt` (full grid), `5_tokens.txt`, `6_derivation.txt`, `7_errors.txt` |
| Grammar transformation | `1_original_grammar.txt`, `2_transform_steps.txt`, `3_transformed_grammar.txt` (each grammar ends with its LL(1) check) |

The script exits with 0 when the program is accepted, 1 when it is rejected or the grammar is not LL(1), and 2 when a file is missing or an option is wrong.
