# Run the Phase 2 parser

## Quick start: `run_phase2.sh`

The easiest way to run Phase 2 is `./run_phase2.sh` in the repository root, which reads its input from `phase2_input/`. See [phase2_input/README.md](../../../phase2_input/README.md).

## Original runner

From the repository root, run the following with GNU Make and a C++17 compiler (`g++`).

```sh
make -C LexicalAnalyzerGenerator run_phase2
```

To try another test, edit [grammar.cfg](grammar.cfg) and [input.txt](input.txt), save both files and run the same command. Make builds the runner on the first run. Changing the grammar or input requires no recompilation.

The first rule sets the start symbol. Start each rule with `NAME ::=`; a rule can continue on the following lines (for example lines starting with `|`), quote terminals with single quotes, and use `\L` for epsilon. Terminals can refer to token classes like `'id'` or literal values like `';'`. The default lexer uses [lexical_rules.txt](../../input/lexical_rules.txt).

The included sample should print **REJECTED**. Its grammar requires an `else` branch and the input ends after the `if` block. To try a valid input with the same grammar, replace the input with `int x; x = 5;`.

## Results

Each completed run replaces these files in `LexicalAnalyzerGenerator/bin/phase2_results/`.

- `table.txt` contains the predictive parsing table after grammar transformation.
- `derivation.txt` contains the leftmost derivation up to the first syntax error.
- `diagnostics.txt` contains errors and recovery actions. It is empty for accepted input.

Git ignores the executable and results. If the runner reports a setup error, results from the previous run may still be present.

## Use other files

After the first build, you can pass paths from your current directory. The third argument is optional and lets you use different lexer rules.

```sh
./LexicalAnalyzerGenerator/bin/run_parser my_grammar.cfg my_input.txt
./LexicalAnalyzerGenerator/bin/run_parser my_grammar.cfg my_input.txt my_rules.txt
```

The executable returns 0 for acceptance, 1 for rejection and 2 for a setup or file error. The Make command treats both acceptance and rejection as completed runs.
