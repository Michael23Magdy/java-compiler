<style>
/* Readable colours on white paper (same hues as the default theme, darker) */
pre, tr, img { page-break-inside: avoid; }
body { color: #1f2328; font-family: -apple-system, "Segoe UI", "Noto Sans", Helvetica, Arial, sans-serif; font-size: 14px; line-height: 1.5; max-width: 900px; margin: 0 auto; }
h1, h2 { border-bottom: 1px solid #d0d7de; padding-bottom: .3em; }
table { border-collapse: collapse; margin: 8px 0 14px; }
th, td { border: 1px solid #d0d7de; padding: 4px 9px; }
th { background: #f6f8fa; }
pre { background: #f6f8fa; padding: 10px 12px; border-radius: 6px; font-size: 12px; line-height: 1.35; overflow-x: auto; }
:not(pre) > code { color: #8a3b00; background-color: #f6f1ea; padding: 1px 4px; border-radius: 3px; font-size: 90%; }
blockquote { border-left: 4px solid #d0d7de; margin: 0; padding: 2px 14px; color: #3b434b; }
img { max-width: 100%; border-radius: 6px; }
.team { text-align: center; margin: 24px 0 28px; }
.team p { font-size: 22px; margin-bottom: 12px; }
.team table { margin: 0 auto; font-size: 19px; line-height: 1.5; }
.team th, .team td { padding: 10px 28px !important; text-align: center; }
.team td:nth-child(2) { font-size: 24px; }
/* Compact parsing table */
.ll1 table { font-size: 9.5px; line-height: 11px; }
.ll1 th, .ll1 td { padding: 2px 3px !important; text-align: center; }
.ll1 td:first-child { text-align: left; }
.ll1 code { font-size: 9.5px; padding: 0; background: none; }
.small table, .small pre { font-size: 11.5px; }
pre code { white-space: pre !important; }
.deriv pre { font-size: 8.4px; line-height: 1.17; page-break-inside: auto; }
.small th, .small td { padding: 2px 7px; }
</style>

# LL(1) Parser Generator

## Phase 2 — Implementation and Verification Report

**Date:** 15 December 2026  
**Platform:** Ubuntu Linux 22.04  • **Language:** C++17  • **Compiler:** g++ 11.4.0

<div class="team">

**Team members**

| # | Name | ID |
|---|---|---|
| 1 | جون وليم | 22010701 |
| 2 | كارولين حنا | 22011029 |
| 3 | مايكل مجدي نجيب | 22011082 |
| 4 | مينا مبيل يوسف | 22011290 |

</div>

> **Executive summary.** We wrote the LL(1) parser generator by hand in C++. It reads a context-free grammar file, removes left recursion and left-factors the grammar (bonus), computes FIRST and FOLLOW sets, and builds the predictive parsing table. If the table has a conflict, it reports that the grammar is not LL(1) and lists the conflicts. Otherwise a table-driven predictive parser parses the program. It asks the Phase 1 lexer for one token at a time, prints the leftmost derivation one sentential form per line, and recovers from syntax errors in panic mode.
>
> The Java grammar from the assignment is left-recursive and not LL(1): the generator finds **18 conflicts** in it. After the automatic transformation it is LL(1), with **17 nonterminals, 29 productions, 58 production cells and 45 synch cells**. All 357 suite checks, 53 runner checks and the team's unit tests pass. Section 8 lists the remaining gaps.

<div style="page-break-before: always;"></div>

## 1. System overview

```text
grammar.cfg                         program.txt          lexical_rules.txt
   ▼                                     │                      │
GrammarReader     → Grammar              │                      ▼
   ▼                                     │              Phase 1 generator
GrammarTransform  → left recursion removed, left-factored (bonus)   (NFA → DFA → minimal DFA)
   ▼                                     │                      │
FirstFollow       → FIRST and FOLLOW sets │                      ▼
   ▼                                     └──────────────►     Lexer
ParsingTableBuilder → predictive table + synch cells,        getNextToken()
   │                  LL(1) check (conflicts)                   │
   ▼                                                            │
PredictiveParser  ◄──────────── one token at a time ────────────┘
   ▼
leftmost derivation  +  error messages with recovery actions
```

| Module | Files |
|---|---|
| Grammar data model and reader | `include/parser/Grammar.h`, `GrammarReader.{h,cpp}` |
| Left recursion removal and left factoring (bonus) | `GrammarTransform.{h,cpp}` |
| FIRST and FOLLOW sets | `FirstFollow.{h,cpp}` |
| Parsing table and LL(1) check | `ParsingTable.{h,cpp}` |
| Predictive parser and panic-mode recovery | `Parser.{h,cpp}` |
| Lexer (from Phase 1) | `src/lexer/Lexer.cpp` and the automata modules |
| Command-line tool | `tests/phase2/phase2.cpp`, `run_phase2.sh` |

**How to run.** Put the grammar, the program and the lexical rules in `phase2_input/`, then run `./run_phase2.sh` from the repository root. The menu offers the whole pipeline with or without the grammar transformation, the transformation on its own, and each step separately. Every result is printed and also saved in `phase2_output/`.

![Runner menu](report%20assets/phase2%20menu.png)

<div style="page-break-before: always;"></div>

## 2. Input: the grammar file

The grammar from the assignment (page 3), written in the format our reader accepts:

```text
METHOD_BODY ::= STATEMENT_LIST
STATEMENT_LIST ::= STATEMENT | STATEMENT_LIST STATEMENT
STATEMENT ::= DECLARATION
            | IF
            | WHILE
            | ASSIGNMENT
DECLARATION ::= PRIMITIVE_TYPE 'id' ';'
PRIMITIVE_TYPE ::= 'int' | 'float'
IF ::= 'if' '(' EXPRESSION ')' '{' STATEMENT '}'
       'else' '{' STATEMENT '}'
WHILE ::= 'while' '(' EXPRESSION ')' '{' STATEMENT '}'
ASSIGNMENT ::= 'id' '=' EXPRESSION ';'
EXPRESSION ::= SIMPLE_EXPRESSION | SIMPLE_EXPRESSION 'relop' SIMPLE_EXPRESSION
SIMPLE_EXPRESSION ::= TERM | SIGN TERM | SIMPLE_EXPRESSION 'addop' TERM
TERM ::= FACTOR | TERM 'mulop' FACTOR
FACTOR ::= 'id' | 'num' | '(' EXPRESSION ')'
SIGN ::= '+' | '-'
```

- Each rule starts with `LHS ::=`. `|` separates alternatives and `#` starts a comment.
- A rule can be expanded over many lines: any line that does not start with `NAME ::=` continues the rule above it (as `STATEMENT` and `IF` do here).
- Terminals are in single quotes. `\L` is ε.
- A reserved symbol is written with a backslash: `'\|'`, `'\='` or `'\#'` inside quotes, or `\|`, `\=`, `\::=`, `\#` without quotes. `\n`, `\r`, `\t`, `\\` and `\'` also work inside quotes.
- The first rule's left side is the start symbol.
- A bare word on a right side must be the left side of some rule, so a misspelled terminal is caught. The reader reports the line number of every error.
- A quoted terminal matches a token by its **class** (`'id'`, `'num'`, `'relop'`, `'addop'`, `'mulop'`) or by its **exact text** (`'int'`, `';'`, `'='`).

The full Java grammar from page 2 has class and method declarations. Its LL(1) version is in `input/java_subset.cfg` and is tested in section 7, test 6.

## 3. Data structures

| Structure | Purpose |
|---|---|
| `GrammarSymbol` = `std::string` | a terminal, a nonterminal, `\L` (ε) or `$` (end of input) |
| `Production` = `vector<GrammarSymbol>` | one right-hand side; ε is stored as `{"\L"}` |
| `Grammar` | start symbol, `set` of nonterminals, `set` of terminals, `map<nonterminal, vector<Production>>` |
| `Lexeme`, `RawRule` (reader only) | a grammar token with its source line, and a rule (possibly spread over several lines) with its alternatives |
| `GrammarTransformResult` | the new grammar plus a list of notes describing each step |
| `FirstFollowSets` | two `map<nonterminal, set<terminal>>`, one for FIRST and one for FOLLOW |
| `ParsingTableCell` | `isSync` flag and the production to apply |
| `TableBuildResult` | `map<nonterminal, map<terminal, ParsingTableCell>>`, an `isLL1` flag and the conflict messages |
| Parser stack | `vector<GrammarSymbol>` with `$` at the bottom and the start symbol on top |
| `matched` | `vector<GrammarSymbol>` of the terminals matched so far (the left part of every sentential form) |
| `ParseResult` | accepted flag, the derivation (one `vector<GrammarSymbol>` per step) and the error messages |
| `Token` (Phase 1) | token class, lexeme, line and column; class `$` marks the end of input |

Ordered `std::set` and `std::map` are used throughout, so the output is always in the same order.

<div style="page-break-before: always;"></div>

## 4. Algorithms

**Reading the grammar.** The reader makes two passes:

1. Tokenize each line into words, quoted or backslash-escaped terminals, `::=` and `|`. A line that starts with `NAME ::=` opens a new rule; any other line is appended to the open rule. Each finished rule is split at `|` into alternatives, and every left side is collected. Every token keeps its own line number, so an error inside a multi-line rule points at the right line.
2. Classify every right-side symbol as a terminal (quoted), ε (`\L`, which must be alone) or a nonterminal (which must have been declared).

Because all left sides are collected first, a rule can use a nonterminal defined later in the file.

**Left recursion removal (bonus).** We use the standard algorithm for indirect left recursion:

1. Order the nonterminals with the start symbol first.
2. For each Aᵢ and every earlier Aⱼ, substitute Aⱼ's alternatives into Aᵢ → Aⱼ γ. This is done only when Aⱼ can actually derive Aᵢ at its left edge, so unrelated rules are not expanded.
3. Remove the immediate left recursion: A → A α | β becomes A → β A′ and A′ → α A′ | ε.

New names get primes (`E'`, `E''`, …) and never clash with existing symbols.

**Left factoring (bonus).** For each nonterminal, alternatives that start with the same symbol are grouped, and their longest common prefix α is found. A → α β₁ | α β₂ becomes A → α A′ and A′ → β₁ | β₂. This repeats until no two alternatives share a first symbol. New nonterminals are processed too, so nested prefixes are factored.

**FIRST sets.** This is a fixed-point iteration. For every production A → X₁…Xₙ, add FIRST(X₁) − {ε}. If X₁ is nullable, add FIRST(X₂) − {ε}, and so on. If all of X₁…Xₙ are nullable, add ε. Repeat until no set changes.

**FOLLOW sets.** Also a fixed-point iteration. `$` goes into FOLLOW(start). For every A → α B β, add FIRST(β) − {ε} to FOLLOW(B). If β is nullable, also add FOLLOW(A). Repeat until no set changes.

**Parsing table and LL(1) check.** For every production A → α:

- M[A, a] = A → α for each terminal a in FIRST(α).
- If ε ∈ FIRST(α), also M[A, b] = A → α for each b in FOLLOW(A), including `$`.

If a cell already holds a different production, the grammar is **not LL(1)** and the conflict is recorded. Then every still-empty cell M[A, b] with b ∈ FOLLOW(A) becomes a **synch** cell. If there is any conflict, the parser prints "Grammar is not LL(1)" and every conflicting cell, and does not parse.

**Predictive parsing.** The stack starts as `$ S`. On each step, with X the stack top and a the current token:

- If X is a terminal and X = a, pop it and call `getNextToken()`.
- If X is a nonterminal and M[X, a] = X → Y₁…Yₖ, pop X and push Yₖ…Y₁. ε pushes nothing.
- If X = `$` and a = `$`, accept.

After every expansion the parser prints the current sentential form: the matched terminals, then the stack read from top to bottom. That is exactly the leftmost derivation.

**Panic-mode recovery.** Each error prints a message with the line and column, the problem and the recovery action, then parsing continues:

| Situation | Action |
|---|---|
| Terminal X on the stack ≠ token | report "Missing X", pop X (as if it had been inserted) |
| M[X, a] is **synch** | report "Missing or invalid X", pop X |
| M[X, a] is empty | report "Unexpected token a", discard a and read the next token (at end of input, pop X instead) |
| Stack is at `$` but tokens remain | report each extra token and discard it |
| Lexer reports an unknown character | the lexer skips it; the parser also reports it |

Every action either removes a token or pops the stack, so recovery always ends.

**Combining with the Phase 1 lexer.** The parser never sees the source text. It calls `Lexer::getNextToken()` each time it needs a lookahead. The lexer runs the minimal DFA built from `lexical_rules.txt` (Phase 1: 44 states) with longest-match rules.

<div style="page-break-before: always;"></div>

## 5. Grammar transformation and the predictive parsing table

The grammar as written has left recursion in `STATEMENT_LIST`, `SIMPLE_EXPRESSION` and `TERM`. `EXPRESSION` has two alternatives that start with `SIMPLE_EXPRESSION`. The generator reports 18 conflicts (section 7, test 4). The transformation makes four changes:

```text
1. Removed left recursion: SIMPLE_EXPRESSION ::= TERM SIMPLE_EXPRESSION' | SIGN TERM SIMPLE_EXPRESSION'
                           SIMPLE_EXPRESSION' ::= addop TERM SIMPLE_EXPRESSION' | \L
2. Removed left recursion: STATEMENT_LIST ::= STATEMENT STATEMENT_LIST'
                           STATEMENT_LIST' ::= STATEMENT STATEMENT_LIST' | \L
3. Removed left recursion: TERM ::= FACTOR TERM' ;  TERM' ::= mulop FACTOR TERM' | \L
4. Left factored SIMPLE_EXPRESSION: EXPRESSION ::= SIMPLE_EXPRESSION EXPRESSION'
                                    EXPRESSION' ::= \L | relop SIMPLE_EXPRESSION
```

The resulting productions, numbered as they are used in the table:

<div class="small">

| # | Production |
|---|---|
| 1 | `METHOD_BODY → STATEMENT_LIST` |
| 2 | `ASSIGNMENT → 'id' '=' EXPRESSION ';'` |
| 3 | `DECLARATION → PRIMITIVE_TYPE 'id' ';'` |
| 4 | `EXPRESSION → SIMPLE_EXPRESSION EXPRESSION'` |
| 5 | `EXPRESSION' → ε` |
| 6 | `EXPRESSION' → 'relop' SIMPLE_EXPRESSION` |
| 7 | `FACTOR → 'id'` |
| 8 | `FACTOR → 'num'` |
| 9 | `FACTOR → '(' EXPRESSION ')'` |
| 10 | `IF → 'if' '(' EXPRESSION ')' '{' STATEMENT '}' 'else' '{' STATEMENT '}'` |
| 11 | `PRIMITIVE_TYPE → 'int'` |
| 12 | `PRIMITIVE_TYPE → 'float'` |
| 13 | `SIGN → '+'` |
| 14 | `SIGN → '-'` |
| 15 | `SIMPLE_EXPRESSION → TERM SIMPLE_EXPRESSION'` |
| 16 | `SIMPLE_EXPRESSION → SIGN TERM SIMPLE_EXPRESSION'` |
| 17 | `SIMPLE_EXPRESSION' → 'addop' TERM SIMPLE_EXPRESSION'` |
| 18 | `SIMPLE_EXPRESSION' → ε` |
| 19 | `STATEMENT → DECLARATION` |
| 20 | `STATEMENT → IF` |
| 21 | `STATEMENT → WHILE` |
| 22 | `STATEMENT → ASSIGNMENT` |
| 23 | `STATEMENT_LIST → STATEMENT STATEMENT_LIST'` |
| 24 | `STATEMENT_LIST' → STATEMENT STATEMENT_LIST'` |
| 25 | `STATEMENT_LIST' → ε` |
| 26 | `TERM → FACTOR TERM'` |
| 27 | `TERM' → 'mulop' FACTOR TERM'` |
| 28 | `TERM' → ε` |
| 29 | `WHILE → 'while' '(' EXPRESSION ')' '{' STATEMENT '}'` |

</div>

<div style="page-break-before: always;"></div>

### FIRST and FOLLOW sets

<div class="small">

| Nonterminal | FIRST | FOLLOW |
|---|---|---|
| `METHOD_BODY` | `{ float, id, if, int, while }` | `{ $ }` |
| `ASSIGNMENT` | `{ id }` | `{ $, float, id, if, int, while, } }` |
| `DECLARATION` | `{ float, int }` | `{ $, float, id, if, int, while, } }` |
| `EXPRESSION` | `{ (, +, -, id, num }` | `{ ), ; }` |
| `EXPRESSION'` | `{ ε, relop }` | `{ ), ; }` |
| `FACTOR` | `{ (, id, num }` | `{ ), ;, addop, mulop, relop }` |
| `IF` | `{ if }` | `{ $, float, id, if, int, while, } }` |
| `PRIMITIVE_TYPE` | `{ float, int }` | `{ id }` |
| `SIGN` | `{ +, - }` | `{ (, id, num }` |
| `SIMPLE_EXPRESSION` | `{ (, +, -, id, num }` | `{ ), ;, relop }` |
| `SIMPLE_EXPRESSION'` | `{ ε, addop }` | `{ ), ;, relop }` |
| `STATEMENT` | `{ float, id, if, int, while }` | `{ $, float, id, if, int, while, } }` |
| `STATEMENT_LIST` | `{ float, id, if, int, while }` | `{ $ }` |
| `STATEMENT_LIST'` | `{ ε, float, id, if, int, while }` | `{ $ }` |
| `TERM` | `{ (, id, num }` | `{ ), ;, addop, relop }` |
| `TERM'` | `{ ε, mulop }` | `{ ), ;, addop, relop }` |
| `WHILE` | `{ while }` | `{ $, float, id, if, int, while, } }` |

</div>

### Predictive parsing table

A number is the production to apply, **s** is a synch cell, and an empty cell is an error. The grammar is **LL(1)**: no cell has two productions. The full table, with each production written out, is saved in `phase2_output/4_parsing_table_grid.txt`.

<div class="ll1">

| | `int` | `float` | `id` | `num` | `(` | `)` | `{` | `}` | `;` | `=` | `if` | `else` | `while` | `relop` | `addop` | `mulop` | `+` | `-` | `$` |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `METHOD_BODY` | 1 | 1 | 1 |  |  |  |  |  |  |  | 1 |  | 1 |  |  |  |  |  | s |
| `ASSIGNMENT` | s | s | 2 |  |  |  |  | s |  |  | s |  | s |  |  |  |  |  | s |
| `DECLARATION` | 3 | 3 | s |  |  |  |  | s |  |  | s |  | s |  |  |  |  |  | s |
| `EXPRESSION` |  |  | 4 | 4 | 4 | s |  |  | s |  |  |  |  |  |  |  | 4 | 4 |  |
| `EXPRESSION'` |  |  |  |  |  | 5 |  |  | 5 |  |  |  |  | 6 |  |  |  |  |  |
| `FACTOR` |  |  | 7 | 8 | 9 | s |  |  | s |  |  |  |  | s | s | s |  |  |  |
| `IF` | s | s | s |  |  |  |  | s |  |  | 10 |  | s |  |  |  |  |  | s |
| `PRIMITIVE_TYPE` | 11 | 12 | s |  |  |  |  |  |  |  |  |  |  |  |  |  |  |  |  |
| `SIGN` |  |  | s | s | s |  |  |  |  |  |  |  |  |  |  |  | 13 | 14 |  |
| `SIMPLE_EXPRESSION` |  |  | 15 | 15 | 15 | s |  |  | s |  |  |  |  | s |  |  | 16 | 16 |  |
| `SIMPLE_EXPRESSION'` |  |  |  |  |  | 18 |  |  | 18 |  |  |  |  | 18 | 17 |  |  |  |  |
| `STATEMENT` | 19 | 19 | 22 |  |  |  |  | s |  |  | 20 |  | 21 |  |  |  |  |  | s |
| `STATEMENT_LIST` | 23 | 23 | 23 |  |  |  |  |  |  |  | 23 |  | 23 |  |  |  |  |  | s |
| `STATEMENT_LIST'` | 24 | 24 | 24 |  |  |  |  |  |  |  | 24 |  | 24 |  |  |  |  |  | 25 |
| `TERM` |  |  | 26 | 26 | 26 | s |  |  | s |  |  |  |  | s | s |  |  |  |  |
| `TERM'` |  |  |  |  |  | 28 |  |  | 28 |  |  |  |  | 28 | 28 | 27 |  |  |  |
| `WHILE` | s | s | s |  |  |  |  | s |  |  | s |  | 29 |  |  |  |  |  | s |

</div>

<div style="page-break-before: always;"></div>

## 6. Leftmost derivation for the test program

The assignment's test program (page 3) has no `else`, but the given grammar requires an `else` branch. So the program as given is rejected, and panic-mode recovery reports the missing part (test 1 below). Here is the full leftmost derivation for the same program with an `else` branch added:

```java
int x;
x = 5;
if (x > 2)
{
    x = 0;
}
else
{
    x = 1;
}
```

Token stream from the Phase 1 lexer:

```text
int id ; id assign num ; if ( id relop num ) { id assign num ; } else { id assign num ; }
```

Leftmost derivation, one sentential form per line (50 lines). It starts the same way as the assignment's example: `METHOD_BODY`, `STATEMENT_LIST`, …

<div class="deriv">

```text
METHOD_BODY
STATEMENT_LIST
STATEMENT STATEMENT_LIST'
DECLARATION STATEMENT_LIST'
PRIMITIVE_TYPE id ; STATEMENT_LIST'
int id ; STATEMENT_LIST'
int id ; STATEMENT STATEMENT_LIST'
int id ; ASSIGNMENT STATEMENT_LIST'
int id ; id = EXPRESSION ; STATEMENT_LIST'
int id ; id = SIMPLE_EXPRESSION EXPRESSION' ; STATEMENT_LIST'
int id ; id = TERM SIMPLE_EXPRESSION' EXPRESSION' ; STATEMENT_LIST'
int id ; id = FACTOR TERM' SIMPLE_EXPRESSION' EXPRESSION' ; STATEMENT_LIST'
int id ; id = num TERM' SIMPLE_EXPRESSION' EXPRESSION' ; STATEMENT_LIST'
int id ; id = num SIMPLE_EXPRESSION' EXPRESSION' ; STATEMENT_LIST'
int id ; id = num EXPRESSION' ; STATEMENT_LIST'
int id ; id = num ; STATEMENT_LIST'
int id ; id = num ; STATEMENT STATEMENT_LIST'
int id ; id = num ; IF STATEMENT_LIST'
int id ; id = num ; if ( EXPRESSION ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( SIMPLE_EXPRESSION EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( TERM SIMPLE_EXPRESSION' EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( FACTOR TERM' SIMPLE_EXPRESSION' EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id TERM' SIMPLE_EXPRESSION' EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id SIMPLE_EXPRESSION' EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop SIMPLE_EXPRESSION ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop TERM SIMPLE_EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop FACTOR TERM' SIMPLE_EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num TERM' SIMPLE_EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num SIMPLE_EXPRESSION' ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { STATEMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { ASSIGNMENT } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = EXPRESSION ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = SIMPLE_EXPRESSION EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = TERM SIMPLE_EXPRESSION' EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = FACTOR TERM' SIMPLE_EXPRESSION' EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num TERM' SIMPLE_EXPRESSION' EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num SIMPLE_EXPRESSION' EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num EXPRESSION' ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { STATEMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { ASSIGNMENT } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = EXPRESSION ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = SIMPLE_EXPRESSION EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = TERM SIMPLE_EXPRESSION' EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = FACTOR TERM' SIMPLE_EXPRESSION' EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = num TERM' SIMPLE_EXPRESSION' EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = num SIMPLE_EXPRESSION' EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = num EXPRESSION' ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = num ; } STATEMENT_LIST'
int id ; id = num ; if ( id relop num ) { id = num ; } else { id = num ; }
```

</div>

<div style="page-break-before: always;"></div>

## 7. Testing

| Test group | Result |
|---|---|
| Team unit tests: FIRST/FOLLOW, parsing table, parser, transformation | PASS |
| Grammar reader fixtures (valid and invalid files, including multi-line rules and backslash escapes) | PASS |
| Phase 2 suite (`tests/phase2_suite`), see below | **357 / 357 checks passed**, 2 known gaps reported (section 8) |
| Runner tests: menu, commands, files, exit codes | **53 / 53 passed** |

The Phase 2 suite checks:

- **FIRST/FOLLOW and the table:** compared cell by cell with the textbook example (Dragon book grammar 4.28 and figure 4.17).
- **Conflict detection:** left recursion, a common prefix, dangling else, an ambiguous grammar and two nullable alternatives are all reported as not LL(1).
- **Transformation:** run on 11 grammars. For each one, the transformed grammar must generate **exactly the same strings** as the original, up to a fixed length. When the result is LL(1), the parser must accept exactly those strings out of every possible string up to that length.
- **Derivations:** every derivation of an accepted program is checked step by step. Each line must replace the leftmost nonterminal with one of its productions, and the last line must equal the token stream.
- **Error recovery cases.**
- **Binary and unary `+`/`-`:** binary operators are matched as `addop` and leading signs as `SIGN`, alone and mixed with `*`, parentheses, `relop`, `if` and `while`.
- **Random valid programs:** 300, all accepted. Many of them use binary `+`.
- **Random token sequences:** 400. The parser never crashes or hangs.

Long outputs in the screenshots are shortened where marked with `...`.

![Test results](report%20assets/phase2%20tests.png)

<div style="page-break-before: always;"></div>

### Test 1 — the assignment's test program (panic-mode recovery)

Input: the program from page 3 of the assignment, without `else`. The parser derives the whole program. At the end of input it reports the missing `else { STATEMENT }`: it inserts `else`, `{` and `}` and pops `STATEMENT` on its synch cell, then stops normally. **Result: REJECTED, with 4 recovery actions**, as expected for this grammar.

![Test 1](report%20assets/phase2%20test%201%20spec%20program.png)

### Test 2 — the same program with an else branch

**Result: ACCEPTED** with no errors. The full derivation is in section 6.

![Test 2](report%20assets/phase2%20test%202%20accepted.png)

<div style="page-break-before: always;"></div>

### Test 3 — the Phase 1 test program (lexer and parser combined)

The given grammar has no `int a, b, c;` declarations, so we added `ID_TAIL ::= ',' 'id' ID_TAIL | \L` to `DECLARATION`. The lexer produces the same 23 tokens as in Phase 1, and the parser consumes them one at a time. `pass + 1` is parsed as `id addop num`: the `+` token is used as `addop` between two terms (assumption 3). **Result: ACCEPTED**, with a 39-line leftmost derivation and no errors.

![Test 3](report%20assets/phase2%20test%203%20phase1%20program.png)

<div style="page-break-before: always;"></div>

### Test 4 — a grammar that is not LL(1)

The assignment's grammar without the transformation. The generator prints **"Grammar is NOT LL(1)"** and all 18 conflicting cells, and does not parse.

![Test 4](report%20assets/phase2%20test%204%20not%20ll1.png)

### Test 5 — bonus: a different grammar

This expression grammar has left recursion in `E` and `T`, and a common prefix `'id'` in `F`. The generator removes both left recursions and factors `F`. The result is LL(1), and `a + b * (c - d) * f ( )` is accepted.

![Test 5 transformation](report%20assets/phase2%20test%205%20transform.png)

![Test 5 parse](report%20assets/phase2%20test%205%20parse.png)

<div style="page-break-before: always;"></div>

### Test 6 — the full Java grammar (class and method declarations)

`input/java_subset.cfg` is the Java grammar from page 2, converted to LL(1) by hand. It needs no automatic transformation. A class with a field and a method, containing `count = count + 1;` and a `while` loop, is **ACCEPTED**.

```java
public class Counter {
    int count;
    public int increment() {
        count = count + 1;
        while (count < 10) { count = count * 2; }
    }
}
```

![Test 6](report%20assets/phase2%20test%206%20java%20subset.png)

<div style="page-break-before: always;"></div>

## 8. Assumptions and known gaps

**Assumptions**

1. **The derivation is printed for the transformed grammar.** The assignment's example shows `STATEMENT_LIST STATEMENT …`, which is a left-recursive derivation. An LL(1) parser cannot produce it, so our output reads `STATEMENT STATEMENT_LIST'` instead.
2. **Sentential forms show token classes** (`int id ; id = num`), the same names the grammar uses for terminals.
3. **A terminal matches a token by class or by text.** `'id'`, `'num'`, `'relop'`, `'addop'` and `'mulop'` are token classes from the Phase 1 rules. Every other quoted terminal (`'int'`, `';'`, `'='`) is the exact lexeme. This lets one grammar use both the Phase 1 token classes and literal keywords and punctuation. A token can fit both: with the assignment's grammar, `+` is the terminal `'+'` (from `SIGN`) and also a token of class `addop`. The parser tries both and uses the one the stack top accepts: the table cell that has a production (text first, then class), or the terminal on top of the stack. So `-x` goes through `SIGN` and `a - b` through `addop`.
4. **Rules are written with `::=`.** The assignment's example writes `# LHS = RHS`, but `#` and `=` also appear in Java, so we use `::=` (the notation of the grammar on page 2) and keep `#` for comments. A rule may span several lines, terminals are quoted, `\L` is ε, and reserved symbols are escaped with a backslash.
5. **Synch cells come from FOLLOW sets.** Only cells that would otherwise be empty become synch.
6. **Derivation lines stop at the first syntax error.** After that, the parser reports errors and recovery actions only, because no real derivation exists for an input with errors.
7. **The not-LL(1) check comes first.** If the table has any conflict, the parser does not run.
8. **Ties in the transformation:** nonterminals are processed with the start symbol first, then in alphabetical order. New names add a prime (`'`) until the name is unused.

**Known gaps** (found by the test suite)

1. **The `# LHS = RHS` style of the assignment's example is not read** (see assumption 4). Such a file must use `LHS ::= RHS`; rules may still span several lines, and reserved symbols may still be escaped.
2. **Left recursion hidden behind a nullable symbol** (`A → B A a`, `B → ε`) is not removed. The standard algorithm assumes a grammar without ε-productions. The language is still preserved; the result is only reported as not LL(1).

<div style="page-break-before: always;"></div>

## Conclusion

The generator implements the full Phase 2 pipeline in C++:

- reading a context-free grammar
- automatic left-recursion removal and left factoring (bonus)
- FIRST and FOLLOW sets
- the predictive parsing table, with synch cells and an LL(1) check that reports conflicts
- a table-driven predictive parser that pulls tokens from the Phase 1 lexer, prints the leftmost derivation and recovers from errors in panic mode

The assignment's grammar becomes LL(1) after the transformation, and correct programs get a full leftmost derivation. The test suite checks each part against textbook results and random inputs, and lists the remaining gaps above.
