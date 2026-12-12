# CITU Compiler

## Build

One command builds everything currently in `src/` — no file list to maintain. Run from the repo root:

```
build.bat
```

This builds the compiler as `bin\citu_compiler.exe`, the standalone assembler as `bin\citu_assembler.exe`, and the standalone linker as `bin\citu_linker.exe`. Compiler modules are picked up automatically; standalone entry points and test files are built separately or excluded. On failure the script stops and reports which build failed.

## Run (lex → parse → semantic analysis → codegen → CTP-1 → CTP-2)

```
bin\citu_compiler.exe docs\tests\cg_stress.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe
```

This one command does everything: tokenizes, parses (LL(1) or SLR(1) — swap the flag), runs semantic analysis, generates and optimizes assembly, and writes a Windows executable when `--emit-exe` is specified. The compiler now uses the custom CITU assembler and COFF linker to produce a linked object; GCC still performs the final executable/runtime link. The combined optimizer is enabled by default and prints one summary report. Use `--opt=0` for an unoptimized baseline or `--opt=1` for a CTP-1-only comparison. `--opt=2` explicitly selects the full optimizer. Swap the `.citu` filename and `--parser=` value freely; the flags can appear in any order.

Run the result:

```
src\codegen\output\<basename>.exe
```

where `<basename>` matches the input file's name without extension (e.g. `cg_stress.citu` → `cg_stress.exe`).

Run the linked `.exe` shown above, not the `.obj` file; the object file is only an intermediate input to the linker.

Omit `--emit-exe` to stop after generating `src\codegen\output\<basename>.asm` without assembling/linking.

**Note:** The custom linker currently merges relocatable COFF objects. GCC remains responsible for Windows startup/runtime imports and PE executable generation; replacing that final system-linker step is the next stage.

## Standalone CITU assembler (current milestone)

`build.bat` now also builds `bin\citu_assembler.exe`. It parses the backend's NASM-style assembly subset, encodes the supported x86-64 instructions, and writes a Windows AMD64 COFF object:

```
bin\citu_assembler.exe src\codegen\output\array_max.asm -o bin\array_max_custom.obj
```

For a quick execution check while PE generation remains external, use GCC after custom assembly:

```
gcc bin\array_max_custom.obj -o bin\array_max_custom.exe
bin\array_max_custom.exe
```

Expected output: `-12`, `-3`, `-27`, `-8`, `-19`, `yai raha max`, and `-3`.

## Standalone CITU COFF linker

The linker combines multiple AMD64 COFF objects, resolves CITU globals and local relocations, preserves unresolved runtime imports for the final system linker, and emits one merged relocatable object:

```
bin\citu_linker.exe bin\module_a.obj bin\module_b.obj -o bin\program.linked.obj
```

The main compiler pipeline also uses the custom assembler and linker when `--emit-exe` is enabled. GCC is still used only for the final Windows executable/runtime-link step.

### CITU cross-file linking

A library source can be compiled into a COFF object with `--library`. A caller may declare an imported function with a semicolon-terminated prototype, then pass the library object using `--link-object`:

```
bin\citu_compiler.exe docs\tests\linker_cross_library.citu docs\grammar\grammar.txt --parser=ll1 --library
bin\citu_compiler.exe docs\tests\linker_cross_main.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe --link-object=src\codegen\output\linker_cross_library.obj
.\src\codegen\output\linker_cross_main.exe
```

Expected output is `42` then `44`. The first command runs the library through lexing, parsing, semantic analysis, code generation, and the custom assembler. The second runs the caller through the full executable pipeline and custom-links its object with the separately compiled library object before GCC creates the executable. Library mode supports function definitions and literal-initialized globals; it does not emit a program entry point.

Single-file call/arithmetic regression test:

```
bin\citu_compiler.exe docs\tests\linker_single_file.citu docs\grammar\grammar.txt --parser=ll1 --emit-exe
.\src\codegen\output\linker_single_file.exe
```

Expected output is `42` then `43`.

The cross-file regression fixtures can be run directly:

```
bin\citu_assembler.exe src\assembler\testdata\link_main.asm -o bin\link_main.obj
bin\citu_assembler.exe src\assembler\testdata\link_helper.asm -o bin\link_helper.obj
bin\citu_linker.exe bin\link_main.obj bin\link_helper.obj -o bin\link_test.obj
gcc bin\link_test.obj -o bin\link_test.exe
bin\link_test.exe
echo %ERRORLEVEL%
```

The test executable returns `42`, demonstrating that the call to `helper` and the read of `shared_value` resolve across the two input objects.

To exercise the CITU float/SSE lowering through the custom assembler:

```
bin\citu_compiler.exe docs\tests\assembler_float.citu docs\grammar\grammar.txt --parser=ll1
bin\citu_assembler.exe src\codegen\output\assembler_float.asm -o bin\assembler_float.obj
gcc bin\assembler_float.obj -o bin\assembler_float.exe
bin\assembler_float.exe
```

Expected output: `3.500000`.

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
  [Lexer → Parser → Semantic Analysis → Code Generation → Optimizer]
       |
       ▼
Assembly (program.asm)
  (src/codegen/output/program.asm)
       |
       ▼
Custom CITU Assembler
  [NASM-style backend assembly → AMD64 COFF object]
       |
       ▼
Custom CITU COFF Linker
  [program.obj + optional --link-object libraries]
  [Cross-object symbol resolution and relocation]
  [Unresolved runtime imports preserved]
       |
       ▼
GCC system runtime linker
  [Windows startup + printf/scanf runtime imports]
       |
       ▼
Final Executable (program.exe)
  [Runnable Windows application]
```
