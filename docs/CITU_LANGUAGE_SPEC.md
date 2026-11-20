# CITU Language Specification

## Overview

CITU is a procedural, C-like teaching language using Urdu reserved words. The
authoritative LL(1) syntax grammar is `docs/grammar/grammar.txt`.

The compiler supports two parser modes over this same grammar: `--parser=ll1`
for predictive LL(1) parsing and `--parser=slr` for SLR(1) shift-reduce
parsing. Both modes produce the same AST and use the same semantic analyzer.

## Reserved keywords

| Keyword | Purpose |
|---|---|
| `shuru`, `khatam` | block delimiters |
| `agar`, `warna` | conditional statement and alternative |
| `jabtak`, `liye` | while and for loops |
| `nikalo`, `jari`, `wapas` | break, continue, and return |
| `likho`, `padho` | output and input |
| `kaam` | function definition |
| `aur`, `ya`, `nahi` | logical AND, OR, and NOT |
| `sach`, `jhoot` | boolean literals |
| `int`, `float`, `char`, `bool`, `void` | primitive types |
| `dhacha` | struct declaration and struct variable declaration |

## Lexical rules

| Category | Rule |
|---|---|
| Identifier | `[A-Za-z_][A-Za-z0-9_]*`, excluding keywords |
| Decimal integer | `[0-9]+` |
| Hexadecimal integer | `0[xX][0-9A-Fa-f]+` |
| Octal integer | `0[0-7]+` |
| Float | `[0-9]+.[0-9]+` or `.[0-9]+` |
| String / character | quoted literal; escapes are retained |
| Comments | `//` line comment and `/* ... */` block comment |

Operators are arithmetic (`+ - * / %`), relational (`< > <= >= == !=`),
logical (`aur ya nahi`), assignment (`= += -=`), and increment/decrement
(`++ --`). Punctuators are `( ) { } [ ] ; , . :`.

## Supported constructs and semantics

CITU supports functions, variables, assignment, expressions, calls,
conditionals, loops, fixed-size primitive arrays, struct declarations, struct
variables, and direct field access such as `point.x`.

Semantic analysis uses a stack of hash-map scopes. Declarations cannot repeat
within one scope; lookup begins at the innermost scope. `int` may widen to
`float`, but narrowing is rejected. Arrays must be indexed by `int` before
use; `nikalo` and `jari` require a loop; non-void functions must return a
compatible value on every path.

## Unsupported constructs

- Classes and object-oriented declarations.
- Do-while loops (`karo ... jabtak`).

The implemented struct subset uses primitive non-array fields. Nested member
chains, struct initializers, and arrays of structs are not part of Phase 1.
