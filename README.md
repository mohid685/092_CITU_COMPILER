# CITU Compiler

## Build

```
g++ -std=c++17 -O2 -Isrc/lexer -Isrc/parser -Isrc/semantic -o bin/citu_compiler.exe src/main.cpp src/lexer/lexer.cpp src/parser/tokens.cpp src/parser/grammar.cpp src/parser/firstfollow.cpp src/parser/table.cpp src/parser/parser.cpp src/parser/astbuilder.cpp src/parser/slr_parser.cpp src/semantic/semantic.cpp
```

## Run

```
bin\citu_compiler.exe docs/tests/test5.citu docs/grammar/grammar.txt --parser=slr
bin\citu_compiler.exe docs/tests/test5.citu docs/grammar/grammar.txt --parser=ll1
```


## Compiler Pipeline

```text
CITU Source Code
  (program.citu)
       |
       ▼
CITU Compiler (C++)
  [Frontend → Semantic Analysis → Code Generation]
       |
       ▼
Assembly (program.asm)
       |
       ▼
Optimization
       |
       ▼
Assembler
  ├── Windows → program.obj
  └── Linux   → program.o
       |
       ▼
Linker
  [CITU Object File + External Libraries]
  [Symbol Resolution & Library Linking]
       |
       ▼
Final Executable (program.exe)
  [Runnable Windows Application]
```
