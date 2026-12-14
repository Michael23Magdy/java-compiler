# Grammar reader: code flow, check order, algorithm, and data structures

This note follows `GrammarReader::readFile` and its private `tokenize` helper in `LexicalAnalyzerGenerator/src/parser/GrammarReader.cpp`. It describes the checks in execution order.

## Grammar spellings to keep straight

- `\L` outside quotes is the epsilon marker. It is not a normal nonterminal name, and it must be the only symbol in its alternative.
- ` '\\n' ` (without the spaces around it) denotes two terminal characters: backslash followed by `n`. The grammar lexer first decodes `\\` to one backslash; the following `n` is ordinary text.
- `'\n'` denotes one terminal containing an actual newline character.
- Inside single quotes, the only recognized escapes are `\n`, `\r`, `\t`, `\\`, and `\'`.
- A `#` begins a comment only outside single quotes. A quoted `'#'` is a terminal.

Bare words match `[A-Za-z_][A-Za-z0-9_]*`. On the left side they declare nonterminals. On the right side they refer to a declared nonterminal. Terminals must be quoted.

## Code flow and checking order

### 1. Open the file

`readFile(path)` constructs an `std::ifstream`. If it cannot open the file, it throws `cannot open grammar file: <path>` immediately. No line parsing happens in that case.

### 2. Read one physical line at a time

The loop calls `std::getline`, increasing `lineNumber` once per line. Each line is passed to `tokenize(line, lineNumber)`. Productions do not continue onto the next line.

### 3. Tokenize left to right

`tokenize` scans each character in order. At each position, the checks occur in this order:

1. Whitespace: `std::isspace` characters are skipped.
2. Comment marker: an unquoted `#` ends tokenization of this line. Since quoted strings are consumed as one unit, `#` within a quoted terminal does not end the line.
3. Definition operator: the exact three-character string `::=` emits a `Define` lexeme.
4. Alternative separator: `|` emits a `Bar` lexeme.
5. Epsilon marker: the exact two-character string `\L` emits a word-kind lexeme whose text is `\L`.
6. Quoted terminal: `'` starts a scan up to the next unescaped `'`. Within it, backslash consumes the following character and accepts only `n`, `r`, `t`, backslash, or apostrophe. Those become newline, carriage return, tab, backslash, or apostrophe in the stored terminal text. A backslash at line end is an unfinished escape. An unsupported escaped character, missing closing quote, or empty decoded value is an error.
7. Word: an ASCII alphabetic character or `_` starts a word; subsequent ASCII alphanumeric characters and `_` are included.
8. Anything else is an unexpected-character error.

The tokenizer attaches the current line number to syntax errors. An empty token vector means the line was blank or comment-only, so `readFile` skips it.

### 4. Validate the production header

For a nonempty token list, `readFile` requires at least three tokens and checks that token 0 is a `Word` and token 1 is `Define`. Otherwise it throws `expected NONTERMINAL ::= production`.

The LHS word becomes the rule's `lhs`. Its name is inserted into the set of all LHS names. The reader creates the first empty alternative, then scans the remaining tokens from left to right:

- A `Bar` is valid only if the current alternative already has a symbol. It then starts a new alternative.
- A `Define` in this position is rejected as `unexpected ::= in production`.
- Any other lexeme is appended to the current alternative.

After scanning, the final alternative must also contain a symbol. These checks reject leading, adjacent, and trailing bars. Use `\L` for an empty production.

### 5. Check file completion

After all lines are consumed, `input.bad()` detects a low-level read error. If no non-comment productions were collected, the reader throws `grammar file contains no productions: <path>`.

### 6. Initialize the output grammar

The first rule's LHS is assigned to `Grammar::startSymbol`. The complete set of LHS names is assigned to `Grammar::nonterminals` before any RHS is resolved. This ordering is deliberate: a rule can refer to a nonterminal declared later in the file.

### 7. Resolve each RHS and validate symbols

Rules and alternatives are visited in their original file order. For each alternative:

- A quoted lexeme is a terminal. Its already-decoded text is appended to the RHS vector and inserted into `Grammar::terminals`.
- A lexeme whose text is `\L` is epsilon. It is accepted only when the alternative length is exactly one, then `GrammarEpsilon` is appended to the RHS vector.
- Any other bare word must be present in the collected LHS-name set. If not, the reader throws `undefined nonterminal '<name>' (quote terminals)`. If it is declared, the word is appended as a nonterminal reference.

Once an alternative is fully resolved, its RHS vector is appended to `Grammar::productions[lhs]`. If the same LHS occurs again, its alternatives are appended to the same vector in file order. After all alternatives pass validation, the `Grammar` is returned.

## Algorithm

The reader uses a two-pass approach over the file's logical rules:

1. **Lex and collect:** tokenize each line; validate its production structure; store each rule's raw alternatives; collect every LHS name.
2. **Resolve:** initialize start symbol and nonterminal set; walk stored RHS lexemes and classify each as quoted terminal, epsilon, or declared nonterminal; append resolved productions.

Collecting LHS names before resolving RHS references makes forward references possible and avoids having to guess whether a bare RHS word is a terminal or a nonterminal while reading the first pass. The reader is deterministic: it scans characters and tokens in order, and it does not backtrack.

If `n` is the number of source characters, lexical scanning is `O(n)`. Set insertions/lookups use ordered `std::set`, so they are `O(log V)` per symbol for `V` distinct symbol names. Ignoring output container costs, the overall work is `O(n log V)` in the usual bound. The ordered sets also make terminal and nonterminal iteration deterministic.

## Data structures

### Temporary tokenizer and raw-rule structures

- `Lexeme` stores a `Kind` (`Word`, `Quoted`, `Define`, or `Bar`) and its text. The kind distinguishes quoted terminals from bare words even if their text is identical.
- `std::vector<Lexeme>` stores one line's tokens in source order.
- `RawRule` stores one LHS, a `std::vector<std::vector<Lexeme>>` of alternatives, and the source line number. Keeping the line number lets later RHS validation report where an undefined symbol or misplaced epsilon appeared.
- `std::vector<RawRule>` preserves rule order. `std::set<std::string> lhsNames` provides unique, ordered declarations and membership checks.

### Returned grammar structures (`Grammar.h`)

- `GrammarSymbol` is an alias for `std::string`.
- `Production` is `std::vector<GrammarSymbol>`: one ordered RHS sequence.
- `Grammar::startSymbol` stores the first LHS.
- `Grammar::nonterminals` and `Grammar::terminals` are `std::set<GrammarSymbol>` collections. They provide uniqueness and ordered iteration.
- `Grammar::productions` is `std::map<GrammarSymbol, std::vector<Production>>`. The map associates each LHS with its ordered alternatives; each alternative is an ordered vector of symbols.
- `GrammarEpsilon` is the string `\\L`, stored as a one-symbol RHS for epsilon. `GrammarEndMarker` is `$` for later FIRST/FOLLOW and parsing work; this reader does not add `$` to the input grammar.

## Running the visible examples

From `LexicalAnalyzerGenerator`, run:

```sh
python3 tests/grammar_reader/run_tests.py
```

The runner compiles `print_grammar.cpp`, executes `input.txt`, every `valid_*.txt`, and every `invalid_*.txt`, checks the expected exit status, and writes labeled results to `tests/grammar_reader/output.txt`. The fixtures cover valid alternatives, repeated LHS names, forward references, comments, escape decoding, epsilon, and representative reader errors.

The grammar reader only builds this data structure. The calling program must pass the returned grammar to later FIRST/FOLLOW, parsing-table, and parser stages; those stages are not executed by `GrammarReader::readFile`.
