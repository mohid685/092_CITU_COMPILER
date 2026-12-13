# CITU Native Executable Pipeline

## Status

The Windows x64 executable pipeline is integrated. `citu` compiles one source
and optional linked CITU sources through lexing, the selected parser, semantic
analysis, code generation, the complete optimizer, the custom assembler, the
custom COFF linker, and the PE32+ writer.

```text
source.citu (+ linked CITU sources)
        |
        v
Lexer -> LL(1)/SLR(1) parser -> AST -> semantic analysis
        |
        v
Code generation -> CTP-1 -> CTP-2
        |
        v
CITU assembly -> AMD64 COFF object(s)
        |
        v
CITU linker -> merged sections and resolved relocations
        |
        v
CITU PE writer -> runnable Windows x64 executable
```

The PE writer adds a process-entry stub, section headers, import descriptors,
and per-import thunks. The entry stub invokes CITU `main` and forwards its
return value to `ExitProcess`. Relocations are resolved against final section
RVAs. Cross-module CITU calls and data references are resolved by the custom
COFF linker before PE emission.

## Runtime requirements and supported scope

The generated executable imports `ExitProcess` from Windows `KERNEL32.dll`.
Generated console I/O calls import `printf` and `scanf` from Windows
`msvcrt.dll`. These are Windows runtime dependencies; the CITU compilation
pipeline does not invoke NASM, GCC, or another external assembler/linker.

The target is AMD64 COFF and PE32+ on Windows x64. The assembler supports the
instruction forms emitted by the current compiler backend, not the complete
x86-64 ISA. The linker currently supports AMD64 `REL32` relocations and the
`.text`, `.data`, `.rdata`, and `.bss` sections. PE imports are limited to the
runtime symbols above; unsupported unresolved externals fail instead of
producing a success-shaped executable.

## Build and run

From the repository root in CMD:

```cmd
build.bat
citu docs\tests\daily_min_max.citu --parser=ll1 --link-source=docs\tests\library.citu
.\src\codegen\output\daily_min_max.exe
```

The compiler defaults to `docs\grammar\grammar.txt`, full optimization, and
executable generation. `--parser=slr` selects SLR(1); an explicit grammar file
may be supplied after the source path. The example prints the five daily
temperatures, then maximum `28` and minimum `-9`; its deliberately redundant
main source reports a 13.21% instruction reduction with the current optimizer.

The standalone linker accepts multiple COFF objects. An `.exe` output path
selects native executable generation:

```cmd
bin\citu_linker.exe bin\module_a.obj bin\module_b.obj -o bin\program.exe
```

## Regression coverage

The curated end-to-end CITU cases cover cross-source function calls, array
indexing and negative values, optimizer behavior, floating-point output,
integer input through `padho`, programs without console I/O, and invalid
source diagnostics. The assembly linker fixtures also cover cross-object
calls and data references, duplicate global rejection, and local symbol
isolation.

