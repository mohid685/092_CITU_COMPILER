# Module I/O Formats — "Module by Module Dumping to File System"

Every compiler stage's real contract is a file on disk, not a shared
in-memory object. A stage never receives another stage's live pointer —
it independently loads the file the previous stage wrote. This is
enforced in `src/main.cpp`: `stageSemantic()` calls `loadASTBinary()` on
the path `stageParse()` wrote to, rather than reusing stageParse's
in-memory tree.

## CTOK — lexer → parser (src/lexer/output/tokens.ctok)

Binary, little-endian.

| Field          | Size    | Notes                                   |
|----------------|---------|------------------------------------------|
| magic          | 4 bytes | ASCII `"CTOK"`                           |
| version        | 2 bytes | uint16, currently `1`                    |
| token count    | 4 bytes | uint32                                   |
| per token:     |         |                                           |
| &nbsp;&nbsp;type code | 1 byte  | matches `TokenType` enum order in lexer.hpp |
| &nbsp;&nbsp;line     | 4 bytes | uint32                                   |
| &nbsp;&nbsp;lexeme length | 2 bytes | uint16                              |
| &nbsp;&nbsp;lexeme bytes | N bytes | raw bytes, no terminator            |

Type codes (0-indexed, matches `TokenType`): 0 KEYWORD, 1 IDENTIFIER,
2 OPERATOR, 3 CONSTANT, 4 STRING_LITERAL, 5 CHAR_LITERAL, 6 PUNCTUATOR,
7 PREPROCESSOR, 8 ERROR.

A parallel human-readable debug dump (`lex_dump_debug.txt`, 3-column
`TYPE LEXEME LINE`) is also written but is **not** read by any later
stage — CTOK is the real contract.

## CAST — parser → semantic → (future) codegen

Used for two files: `src/parser/output/ast.cast` (raw AST, `type`/`note`
empty) and `src/semantic/output/typed_ast.cast` (same tree, `type`/`note`
filled in by the semantic analyzer). Same binary layout both times.

| Field              | Size    | Notes                                  |
|--------------------|---------|-----------------------------------------|
| magic              | 4 bytes | ASCII `"CAST"`                          |
| version            | 2 bytes | uint16, currently `1`                   |
| root NODE record   | —       | recursive, see below                    |

**NODE record** (recursive):

| Field          | Size    | Notes                                    |
|----------------|---------|--------------------------------------------|
| kind length + kind       | 2 + N bytes | e.g. `"VarDecl"`, `"BinaryOp"` |
| attr count               | 2 bytes     | uint16                          |
| per attr: key, value     | (2+N)×2     | length-prefixed strings         |
| line                     | 4 bytes     | int32                           |
| type length + type       | 2 + N bytes | empty before semantic analysis  |
| note length + note       | 2 + N bytes | empty before semantic analysis  |
| child count              | 4 bytes     | uint32                          |
| children                 | —           | each a NODE record, recursively |

Implementation: `src/semantic/ast.hpp`, `ast_bin` namespace,
`dumpASTBinary()` / `loadASTBinary()`.

## Human-readable debug artifacts (not inter-module contracts)
- `src/lexer/output/lex_dump_debug.txt`
- `src/parser/output/first_follow.txt`, `parsing_table.txt`, `parse_trace.txt`
- `src/semantic/output/semantic_report.txt`

These exist purely for grading/debugging visibility and are never read
back in by any pipeline stage.