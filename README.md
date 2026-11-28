# CITU Compiler

## Build

One command builds everything currently in `src/` — no file list to maintain. Run from the repo root:

```
build.bat
```

This compiles every `.cpp` under `src/` into `bin\citu_compiler.exe`, automatically picking up any new file you add. On failure it prints `*** BUILD FAILED ***` and stops; on success, `*** BUILD SUCCEEDED ***`.

## Run (frontend → code generation)

Four steps, in order. Swap the `.citu` filename and the `--parser=` flag — everything else stays the same regardless of which test file or parser you use.

```
bin\citu_compiler.exe docs\tests\test1.citu docs\grammar\grammar.txt --parser=ll1
bin\codegen_test.exe src\semantic\output\typed_ast.citu test1
nasm -f win64 src\codegen\output\test1.asm -o src\codegen\output\test1.obj
gcc src\codegen\output\test1.obj -o src\codegen\output\test1.exe
src\codegen\output\test1.exe
```

**Note:** the `nasm` step is a placeholder for the project's own assembler, and `gcc`'s linking step is a placeholder for the project's own linker — both are planned replacements in a later phase. Once those exist, this same four-step shape (compile → assemble → link → run) stays the same; only the assemble/link commands themselves change.

## Compiler Pipeline

```text
CITU Source Code
  (program.citu)
       |
       ▼
CITU Compiler (C++)
  [Lexer → Parser (LL(1) or SLR(1)) → Semantic Analysis → Code Generation]
       |
       ▼
Assembly (program.asm)
  (src/codegen/output/program.asm)
       |
       ▼
Optimization
  (planned — custom peephole optimizer, operates on AsmEmitter's instruction
   stream before the final .asm is written)
       |
       ▼
Assembler
  (currently NASM — nasm -f win64)
  ├── Windows → program.obj
  └── Linux   → program.o
       |
       ▼
Linker
  (currently MinGW-w64 GCC toolchain — planned: custom linker)
  [CITU Object File + External Libraries (UCRT: printf/scanf)]
  [Symbol Resolution & Library Linking]
       |
       ▼
Final Executable (program.exe)
  [Runnable Windows Application]
```
