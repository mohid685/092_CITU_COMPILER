# CITU Compiler

## Build

One command builds everything currently in `src/` — no file list to maintain. Run from the repo root:

```
build.bat
```

This compiles every `.cpp` under `src/` into `bin\citu_compiler.exe`, automatically picking up any new file you add. On failure it prints `*** BUILD FAILED ***` and stops; on success, `*** BUILD SUCCEEDED ***`.

## Run (lex → parse → semantic analysis → codegen)

```
bin\citu_compiler.exe docs\tests\cg_stress.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe
```

This one command does everything: tokenizes, parses (LL(1) or SLR(1) — swap the flag), runs semantic analysis, generates NASM assembly, and (with `--emit-exe`) assembles and links it into a real Windows executable via `nasm`/`gcc`( later to be swapped with citu's own assembler and linker ). Swap the `.citu` filename and `--parser=` value freely; both flags can appear in any order.

Run the result:

```
src\codegen\output\<basename>.exe
```

where `<basename>` matches the input file's name without extension (e.g. `cg_stress.citu` → `cg_stress.exe`).

Omit `--emit-exe` to stop after generating `src\codegen\output\<basename>.asm` without assembling/linking.

**Note:** `nasm`/`gcc` here are placeholders for the project's own assembler/linker, planned for a later phase — once those exist, this same one-command pipeline shape stays the same, only the internal assemble/link step changes.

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
