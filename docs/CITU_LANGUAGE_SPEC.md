# CITU Language Specification

## 1. Overview
CITU is an Urdu-keyword procedural language, structurally similar to a
restricted subset of C. This document is the single source of truth for
every identifier, keyword, operator, and construct the lexer, parser,
and semantic analyzer recognize.

## 2. Reserved keywords
shuru, khatam, agar, warna, jabtak, liye, nikalo, jari, wapas, likho,
padho, kaam, aur, ya, nahi, sach, jhoot, int, float, char, bool, void,
dhacha

| Keyword | Meaning                  |
|---------|--------------------------|
| shuru   | block start (`{`)        |
| khatam  | block end (`}`)          |
| agar    | if                       |
| warna   | else                     |
| jabtak  | while                    |
| liye    | for                      |
| nikalo  | break                    |
| jari    | continue                 |
| wapas   | return                   |
| likho   | print                    |
| padho   | read into a variable     |
| kaam    | function definition      |
| aur     | logical AND              |
| ya      | logical OR               |
| nahi    | logical NOT              |
| sach    | boolean true             |
| jhoot   | boolean false            |
| int, float, char, bool, void | primitive types |
| dhacha  | **reserved for future struct support — not implemented in this version** |

## 3. Explicitly unsupported constructs
- **Classes / object-oriented declarations**: not supported. No keyword
  reserves this; the word `class` has no special meaning and behaves as
  an ordinary identifier.
- **Do-while loops (`karo ... jabtak`)**: not supported. There is no
  grammar production for this form; using it produces a syntax error.
- **Structs (`dhacha`)**: the keyword is reserved for a future version
  but has no grammar rule yet — using it is a syntax error.

## 4. Operators
Arithmetic: `+  -  *  /  %`
Relational: `<  >  <=  >=  ==  !=`
Logical: `aur  ya  nahi`
Assignment: `=  +=  -=`
Increment/decrement: `++  --`

## 5. Literals
- Integer: `[0-9]+`
- Float: `[0-9]+\.[0-9]+` or `\.[0-9]+`
- String: `"..."`
- Char: `'.'`
- Boolean: `sach` / `jhoot`

## 6. Punctuators
`(  )  [  ]  ;  ,  .  :` — plus `{` and `}`, lexically recognized
(reserved for a possible future brace-delimited block syntax) but not
used by any current grammar rule; blocks are delimited by `shuru`/`khatam`.

## 7. Identifiers
`[A-Za-z_][A-Za-z0-9_]*`, excluding any reserved keyword above.

## 8. Grammar
See `grammar/grammar.txt` for the full LL(1) grammar (verified conflict-free,
zero left recursion).

## 9. Types and semantics
See `src/semantic/semantic.hpp`/`.cpp` for the authoritative type-checking
rules: implicit `int -> float` widening, no narrowing, array indexing must
be `int`, loop-control statements (`nikalo`/`jari`) only valid inside a
loop, non-void functions must return on every path, global variables
(top-level declarations) are visible from inside every function body.