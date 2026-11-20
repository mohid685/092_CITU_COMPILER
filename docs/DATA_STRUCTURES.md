# CITU Compiler Data Structures

This document covers the data structures used by the CITU compiler frontend.

## Lexer data structures

`LexToken` stores `TokenType type`, `string lexeme`, `int line`, and
`int charIndex`. The lexer preserves source order in `vector<LexToken>`.

## Grammar and parser modes

`Symbol` stores a grammar name and non-terminal flag. `Production` stores an
integer left-hand-side symbol id and `vector<int>` right-hand-side ids.
`vector<Symbol> symbols`, `map<string,int> symbolIndex`, and
`vector<Production> prods` represent the loaded grammar.

`vector<set<int>> first` and `follow` store FIRST/FOLLOW terminal ids;
`vector<bool> nullable` marks epsilon-producing symbols. The LL(1) parsing
table is `vector<vector<int>> table`, containing a production id or `-1`.

`Token` is the parser form of a token: type, lexeme, line, and grammar
terminal id. Parser input is stored in `vector<Token>` and `vector<int>`;
the predictive parser uses `stack<int>` for grammar symbols.

The SLR(1) parser constructs canonical LR(0) item sets, transition maps, and
an ACTION/GOTO table. Its state stack is `vector<int>` and its grammar-symbol
stack is another `vector<int>`. Both parser modes consume the same classified
token vector and, after acceptance, pass it to the same AST builder.

## Abstract syntax tree

`Node` represents an AST node:

| Field | Purpose |
|---|---|
| `string kind` | AST kind, for example `VarDecl` or `BinaryOp` |
| `map<string,string> attrs` | named properties such as `name`, `type`, or `op` |
| `vector<unique_ptr<Node>> children` | ordered child ownership |
| `Node* parent_ptr` | non-owning parent link |
| `int line` | source line |
| `string type`, `string note` | semantic annotations |

`unique_ptr` gives each node one owner and frees the complete tree with its
root. The child vector preserves statement and expression order.

## Semantic-analysis structures

`SymbolTable` implements lexical scope as
`vector<unordered_map<string, SemSymbol>>`. The vector is a scope stack:
entering a scope pushes a map, exiting pops it, and lookup searches from the
innermost map to the global map.

`SemSymbol` records name, symbol kind (variable, parameter, or function),
type, declaration line, scope level, function parameter types, array flag,
and struct name.

`map<string, StructInfo> structs_` maps each struct name to declaration data
and `vector<pair<string, Type>>` field definitions. `vector<SemanticError>
errors_` retains semantic errors for final reporting.

## Frontend data-flow

```mermaid
flowchart LR
    source[/CITU source/]
    lexer[Lexer]
    lexTokens[(vector LexToken)]
    tokenFile["tokens.citu.txt"]
    parser[LL 1 Parser]
    grammar[(Grammar structures)]
    parseState[(Token vector and stack)]
    builder[AST Builder]
    ast[(Node tree)]
    astFile["ast.citu.txt"]
    semantic[Semantic Analyzer]
    scopes[(Scope stack)]
    structMap[(Struct map)]
    typedFile["typed_ast.citu.txt"]

    source --> lexer
    lexer --> lexTokens
    lexTokens --> tokenFile
    tokenFile --> parser
    grammar --> parser
    parser --> parseState
    parseState --> builder
    builder --> ast
    ast --> astFile
    astFile --> semantic
    scopes --> semantic
    structMap --> semantic
    semantic --> typedFile
```
