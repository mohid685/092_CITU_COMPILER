# CITU Compiler

CITU is a Windows x64 compiler for the CITU language. One `citu` command runs
the compiler, optimizer, assembler, linker, and native PE executable writer.

## Complete pipeline

```text
CITU source file(s)
        |
        v
Lexer -> LL(1) or SLR(1) parser -> AST -> semantic analysis
        |
        v
Code generation -> CTP-1 -> CTP-2 optimizer
        |
        v
CITU assembly -> CITU x64 assembler -> AMD64 COFF object(s)
        |
        v
CITU linker -> PE32+ Windows executable
```

The generated program imports `ExitProcess` from Windows `KERNEL32.dll`;
programs using `likho` or `padho` also use `printf`/`scanf` from the Windows
`msvcrt.dll`. No external assembler or linker is run while compiling CITU
programs.

## Build

From the repository root in Windows CMD:

```cmd
build.bat
```

The build produces `bin\citu.exe`, `bin\citu_assembler.exe`, and
`bin\citu_linker.exe`. `citu.bat` lets you invoke the compiler as `citu` from
the repository root. A C++17 `g++` toolchain is needed to build these tools,
not to compile CITU programs.

## Compile and run check

The default grammar is `docs\grammar\grammar.txt`, full optimization is enabled,
and executable generation is the default. The daily max/min example stores
five temperatures in an array, imports its max/min functions from `library.citu`,
and deliberately includes redundant code for an optimizer demonstration:

```cmd
citu docs\tests\daily_min_max.citu --parser=ll1 --link-source=docs\tests\library.citu
.\src\codegen\output\daily_min_max.exe
```

Expected output includes the five temperatures, maximum `28`, and minimum
`-9`. With the current optimizer this test reports a 13.21% reduction for its
main source. Choose `--parser=slr` to use the SLR(1) parser.

## Cross-file linking check

The same daily max/min test demonstrates linking: the main source declares
`maxOfFour` and `minOfFour` prototypes, and `--link-source` compiles and links
their definitions from `library.citu`.

```cmd
citu docs\tests\daily_min_max.citu --parser=ll1 --link-source=docs\tests\library.citu
.\src\codegen\output\daily_min_max.exe
```

Useful options:

- `--opt=0`: disable optimization; `--opt=1`: CTP-1 only; `--opt=2`: full optimizer.
- `--link-source=<file.citu>`: compile and link another CITU source module.
- `--link-object=<file.obj>`: link a previously assembled COFF object.
- `--emit-asm`: stop after generating assembly instead of producing an executable.
- `--library`: compile one source module to `src\codegen\output\<name>.obj`.

## Demonstration checks

Run each command from the repository root; generated executables are written
under `src\codegen\output\` with the source file's basename. The curated CITU
tests also include optimizer, floating-point, broader code-generation, and
no-console-I/O examples.

```cmd
citu docs\tests\optimizer_ctp1.citu --parser=ll1
.\src\codegen\output\optimizer_ctp1.exe

citu docs\tests\optimizer_ctp2.citu --parser=ll1
.\src\codegen\output\optimizer_ctp2.exe

citu docs\tests\assembler_float.citu --parser=slr
.\src\codegen\output\assembler_float.exe
```

Expected outputs respectively: `40, 7, 9, 8`; `42, 9, 42, 2`; and `3.500000`.

The standalone CITU linker can also produce a Windows executable directly from
COFF objects:

```cmd
bin\citu_assembler.exe src\assembler\testdata\link_main.asm -o bin\link_main.obj
bin\citu_assembler.exe src\assembler\testdata\link_helper.asm -o bin\link_helper.obj
bin\citu_linker.exe bin\link_main.obj bin\link_helper.obj -o bin\link_test.exe
.\bin\link_test.exe
echo %ERRORLEVEL%
```

The cross-object test exits with code `42`.

## Target and current boundaries

The native executable target is 64-bit Windows PE32+. The assembler implements
the x86-64 instruction and operand subset emitted by the current CITU backend;
unsupported instructions, relocations, or unresolved external symbols fail
with diagnostics. Runtime imports are limited to the Windows APIs and C runtime
functions used by the current compiler.
