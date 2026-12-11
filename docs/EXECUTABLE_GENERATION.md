# CITU Executable Generation — Staged Plan

## Target and compatibility

The current backend emits NASM-style x86-64 assembly for the Windows x64 ABI (`nasm -f win64`). The first custom toolchain will therefore target 64-bit Windows COFF objects and PE32+ executables. Keeping the current ABI and file formats lets the new tools consume existing compiler output and link with the compiler's runtime calls.

The compiler currently emits calls to `printf` and `scanf`. The eventual custom linker must resolve CITU symbols across multiple object files and provide the required Windows imports/startup path; inter-file linking is a core acceptance requirement, not an optional extension.

## Milestones

### Stage 1 — Assembler source front end and shared object model

- Parse the NASM dialect currently emitted by the compiler into typed sections, symbols, labels, data declarations, instructions, and operands.
- Preserve source locations and return actionable errors for unsupported syntax.
- Establish the intermediate representation that instruction encoding and COFF writing will consume.
- Validate the parser against hand-authored edge cases and every available generated `.asm` output.

**Acceptance:** parser tests pass; all current generated assembly files parse; malformed syntax returns a line-specific diagnostic. No external assembler is used by this stage. This is a front-end milestone, not yet a byte-producing assembler.

### Stage 2 — x86-64 encoding and relocatable COFF writer — completed

- Encode the instruction forms and addressing modes the CITU backend emits, expanding coverage only with tests.
- Build `.text`, `.data`, `.rdata`, and `.bss` COFF sections, symbol tables, and required AMD64 relocations.
- Reject unsupported instructions or operand combinations rather than emitting corrupt objects.

**Acceptance met:** the standalone assembler emits AMD64 COFF objects for every available generated `.asm` file; GNU `objdump` recognizes their sections, symbols, and relocations; GCC links every generated object; representative array, optimizer, global-data, function-call, input/output, and CITU float-arithmetic programs execute with expected behavior.

### Stage 3 — Multi-object COFF linker core

- Read COFF objects, merge compatible sections, resolve local/global symbols, apply supported relocations, and report duplicate or unresolved symbols.
- Support linking multiple CITU object files, with function/data references crossing object boundaries.
- Define entry-point and object-order behavior explicitly.

**Acceptance:** two or more separately assembled objects resolve cross-file calls/data correctly; duplicate and missing definitions fail with useful diagnostics.

### Stage 4 — PE32+ executable writer and runtime startup

- Lay out PE headers and sections, build the import table/thunks needed for runtime calls, and apply image-base/section alignment rules.
- Provide a Windows startup entry that invokes the CITU `main` and exits with its return code.
- Link required system runtime imports without requiring NASM or GCC at final-link time.

**Acceptance:** generated PE32+ executables launch on Windows and preserve the behavior of the same programs built by the current toolchain, including console I/O.

### Stage 5 — Compiler integration and end-to-end hardening

- Add explicit assembler/linker CLI stages and diagnostics to the compiler pipeline.
- Add a multi-source build/link invocation while retaining the existing one-source command.
- Make the custom toolchain the selected path only after equivalence tests pass; preserve an explicit legacy-toolchain option during transition if needed.
- Update README commands and add regression coverage for optimization levels, data, calls, errors, and inter-file linking.

**Acceptance:** clean build; one-file and multi-file compile/assemble/link/run tests pass; existing tests retain expected output; custom execution no longer invokes NASM/GCC.

## Stages 1–2 — completed

Stage 1 implements the parser and source-aware assembly model in `src/assembler/`. It accepts the directives, sections, labels, data declarations, instructions, and operand forms emitted by the current backend, and reports malformed input with a source line. Stage 2 encodes the compiler-emitted x86-64 subset and writes Windows AMD64 COFF relocatable objects, including code/data sections, symbols, and `REL32` relocations. The regression test assembles every `.asm` file currently present in `src/codegen/output/`.

The standalone executable is `bin/citu_assembler.exe`, built by `build.bat`. It is not yet wired into the main compiler command; until the custom linker and final pipeline integration are complete, the normal `--emit-exe` path still uses NASM and GCC. The current assembler intentionally supports the backend's instruction subset, not the complete x86-64 ISA.

The encoded backend subset includes `mov`, `movss`, `movq`, `movsxd`, `movzx`, `lea`, integer arithmetic/comparison (`add`, `sub`, `and`, `or`, `xor`, `cmp`), `imul`, `neg`, `inc`, `idiv`, `cdq`, `cvtsi2ss`, `cvtss2sd`, scalar-single arithmetic/comparison, `pxor`, `push`/`pop`, `setcc`, conditional/unconditional branches, `call`, and `ret`. It handles the emitted register, immediate, frame-relative, and RIP-relative symbol operands, and the current `db`, `dd`, and `resb` data declarations. Unsupported instructions or operand combinations fail with a source-line diagnostic instead of producing an object.

