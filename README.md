# CITU Compiler

## Build

One command builds everything currently in `src/` — no file list to maintain. Run from the repo root:

```
build.bat
```

This compiles every `.cpp` under `src/` into `bin\citu_compiler.exe`, automatically picking up any new file you add. On failure it prints `*** BUILD FAILED ***` and stops; on success, `*** BUILD SUCCEEDED ***`.

## Run (lex → parse → semantic analysis → codegen → CTP-1 → CTP-2)

```
bin\citu_compiler.exe docs\tests\cg_stress.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe
```

This one command does everything: tokenizes, parses (LL(1) or SLR(1) — swap the flag), runs semantic analysis, generates assembly, optimizes it, and (with `--emit-exe`) assembles and links it into a Windows executable via NASM/GCC. The combined optimizer is enabled by default and prints one summary report. Use `--opt=0` for an unoptimized baseline or `--opt=1` for a CTP-1-only comparison. `--opt=2` explicitly selects the full optimizer. Swap the `.citu` filename and `--parser=` value freely; the flags can appear in any order.

Run the result:

```
src\codegen\output\<basename>.exe
```

where `<basename>` matches the input file's name without extension (e.g. `cg_stress.citu` → `cg_stress.exe`).

Run the linked `.exe` shown above, not the `.obj` file; the object file is only an intermediate input to the linker.

Omit `--emit-exe` to stop after generating `src\codegen\output\<basename>.asm` without assembling/linking.

**Note:** NASM/GCC are currently used for assembly and linking; the project's own assembler/linker are planned for a later phase.

## CTP-1 regression test

Run the dedicated CITU test through the normal compiler pipeline:

```
bin\citu_compiler.exe docs\tests\optimizer_ctp1.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe
```

The program should print `40`, `7`, `9`, and `8`, each on its own line. The combined optimization report summarizes instruction reduction and rewrites without exposing individual optimizer modules. Run the same command with `--opt=0` to check that the unoptimized executable prints the same results.

## CTP-2 end-to-end regression test

Run the CTP-2 test through the normal compiler pipeline:

```
bin\citu_compiler.exe docs\tests\optimizer_ctp2.citu docs\grammar\grammar.txt --parser=ll1 --opt=2 --emit-exe
```

The program should print `42`, `9`, `42`, and `2`, each on its own line. Use `--opt=1` for a CTP-1-only comparison; it should produce identical output to the full optimizer.

## Array maximum example

Compile and run the array example with optimization disabled to verify that the regular code-generation pipeline handles negative values and dynamic array indexing:

```
bin\citu_compiler.exe docs\tests\array_max.citu docs\grammar\grammar.txt --parser=ll1 --opt=0 --emit-exe
src\codegen\output\array_max.exe
```

It should print `-12`, `-3`, `-27`, `-8`, `-19`, then `yai raha max` and `-3`, each on its own line. Omit `--opt=0` to run the same program through the default optimizer.

## Compiler Pipeline

```text
CITU Source Code
  (program.citu)
       |
       ▼
CITU Compiler (C++)
  [Lexer → Parser (LL(1) or SLR(1)) → Semantic Analysis → Code Generation → CTP-1 → CTP-2]
       |
       ▼
Assembly (program.asm)
  (src/codegen/output/program.asm)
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
