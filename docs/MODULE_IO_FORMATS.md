# CITU Module I/O Formats

Every compiler phase writes a versioned text artifact that is loaded by the
next phase. Debug reports are not compiler inputs; they are written only to
`docs/outputs/`.

```text
source.citu
  -> src/lexer/output/tokens.citu.txt
  -> src/parser/output/ast.citu.txt
  -> src/semantic/output/typed_ast.citu.txt
```

| Location | Purpose |
|---|---|
| `docs/outputs/` | Debug lexer dump, FIRST/FOLLOW, LL(1)/SLR(1) parser artifacts, semantic report |
| `src/lexer/output/tokens.citu.txt` | Lexer-to-parser contract |
| `src/parser/output/ast.citu.txt` | Parser-to-semantic contract |
| `src/semantic/output/typed_ast.citu.txt` | Semantic-to-next-phase contract |

## Lexer output: CITU-TOKENS v1

```text
CITU-TOKENS 1
COUNT 2
TOKEN KEYWORD 1 0 3 "int"
TOKEN IDENTIFIER 1 4 5 "total"
END
```

The record form is:

```text
TOKEN <type> <line> <zero-based-source-offset> <lexeme-byte-count> <quoted-lexeme>
```

The byte count is the exact byte length of the lexeme's UTF-8 `std::string`
representation. The parser validates it after reading the quoted lexeme.
Quoted values use C++ `std::quoted`, allowing whitespace, quotes, and escape
characters to be represented unambiguously.

## Parser output: CITU-AST v1

The parser writes the AST as a directory-style tree. Each `|   ` prefix adds
one level of depth; a node belongs to the preceding nearest node one level
above it.

```text
CITU-AST 1
|-- "Program" 1 0 "" ""
|   |-- "VarDecl" 1 2 "name" "total" "type" "int" "" ""
|   |-- "IntLit" 1 1 "value" "0" "" ""
END
```

After the tree prefix, each node record is:

```text
<quoted-kind> <source-line> <attribute-count>
<quoted-key> <quoted-value> ... <quoted-semantic-type> <quoted-semantic-note>
```

The parser's raw AST has empty semantic type and note fields. Explicit
attribute counts and quoted values make the tree deterministic to parse.

## Semantic output: annotated CITU-AST v1

Semantic analysis independently loads the parser tree and writes the same
directory-style format, now with annotations:

```text
CITU-AST 1
|-- "Program" 1 0 "void" "program"
|   |-- "VarDecl" 1 2 "name" "total" "type" "int" "int" "global variable"
END
```

A later code-generation module can load this typed tree using the same reader.

## Debug artifacts

`docs/outputs/` contains `lex_dump_debug.txt`, `first_follow.txt`,
`parsing_table.txt`, `parse_trace.txt`, `slr_states.txt`, `slr_table.txt`,
`slr_parse_trace.txt`, and `semantic_report.txt`. The selected parser mode
does not change the lexer-to-parser or parser-to-semantic handoff formats.
Terminal status messages remain unchanged.
