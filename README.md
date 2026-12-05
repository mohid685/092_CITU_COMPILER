# CITU Compiler

## Build

One command builds everything currently in `src/` — no file list to maintain. Run from the repo root:

```
build.bat
```

This compiles every `.cpp` under `src/` into `bin\citu_compiler.exe`, automatically picking up any new file you add. On failure it prints `*** BUILD FAILED ***` and stops; on success, `*** BUILD SUCCEEDED ***`.

## Run (lex → parse → semantic analysis → codegen → CTP-1, optional CTP-2)

```
bin\citu_compiler.exe docs\tests\cg_stress.citu docs\grammar\grammar.txt --parser=ll1 --opt=1 --emit-exe
```

This one command does everything: tokenizes, parses (LL(1) or SLR(1) — swap the flag), runs semantic analysis, generates assembly, applies CTP-1 optimization, and (with `--emit-exe`) assembles and links it into a Windows executable via NASM/GCC. CTP-1 is enabled by default; use `--opt=0` to disable optimization and produce an unoptimized baseline, or `--opt=1` to enable CTP-1 explicitly. `--opt=2` opts into CTP-1 plus CTP-2 control-flow analysis, integer constant propagation, constant-branch folding, and unreachable-block removal. Swap the `.citu` filename and `--parser=` value freely; the flags can appear in any order.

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

The program should print `40`, `7`, `9`, and `8`, each on its own line. The compiler's CTP-1 report should show instruction reduction and control-flow rule applications. Run the same command with `--opt=0` to check that the unoptimized executable prints the same results.

## CTP-2 constant propagation regression test

Run the CTP-2 test through the normal compiler pipeline:

```
bin\citu_compiler.exe docs\tests\optimizer_ctp2.citu docs\grammar\grammar.txt --parser=ll1 --opt=2 --emit-exe
```

The program should print `42` and `9`. The CTP-2 report should include nonzero CFG and dataflow metrics, plus constant operand propagation, constant-branch folding, and unreachable-block removal. Use `--opt=1` to compare its output with CTP-1 alone.

## Compiler Pipeline

```text
CITU Source Code
  (program.citu)
       |
       ▼
CITU Compiler (C++)
  [Lexer → Parser (LL(1) or SLR(1)) → Semantic Analysis → Code Generation → CTP-1 → optional CTP-2]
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
