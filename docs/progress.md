# CITU Compiler — Progress and Architecture

This document is an evaluation-ready guide to the compiler pipeline, assembly generation, and the implemented CTP-1/CTP-2 optimization passes. The diagrams are intentionally top-to-bottom.

## 1. Compiler at a glance

The compiler accepts CITU source, analyzes it, and emits Windows x64 assembly. The optional executable path invokes NASM and GCC after assembly generation.

```text
CITU source file
        |
        v
Lexer: source characters -> tokens
        |
        v
Parser selection
        |
        +--> LL(1) parser
        |
        +--> SLR(1) parser
        |
        v
AST construction
        |
        v
Semantic analysis
        |
        v
Typed AST
        |
        v
Code generation into structured assembly items
        |
        v
CTP-1 conservative optimization
        |
        v
CTP-2 CFG/data-flow optimization
        |
        v
NASM text serialization
        |
        v
program.asm
        |
        v
Optional executable build: NASM -> program.obj -> GCC linker
        |
        v
program.exe
```

The parser stage selects LL(1) or SLR(1). The full optimizer is enabled by default. `--opt=0` disables optimization to provide a baseline, `--opt=1` runs CTP-1 only, and `--opt=2` explicitly selects CTP-1 followed by CTP-2.

## 2. Assembly representation and emission

### What the compiler emits internally

Code generation does not immediately concatenate every instruction into assembly text. `AsmEmitter` records text-section content as a sequence of `AsmItem` values:

- **Instruction:** a mnemonic string plus operands.
- **Label:** a label name, optionally marked as a function entry.
- **Comment** and **blank line:** formatting or diagnostic items.

An `Operand` records its kind (register, memory, immediate, or label) and text used for NASM output. It also carries supporting fields such as memory base, symbol, displacement, immediate value, and width. This is a practical structured representation for the current optimizer; it is not a fully typed x86 opcode IR.

The emitter separately stores external symbols, global symbols, and lines for `.data`, `.bss`, and `.rdata`. The optimizer receives the text `AsmItem` stream, so declarations and data-section contents are not rewritten by optimizer rules.

### Code-generation and emission flow

```text
Typed AST
        |
        v
CodeGenerator scans declarations
        |
        v
Register struct layouts, function signatures,
global symbols, and string/constant data
        |
        v
Visit function bodies and top-level statements
        |
        v
Lower expressions and statements
        |
        v
Emit operands, arithmetic, loads/stores,
control-flow labels/branches, calls, and returns
        |
        v
Append instructions and labels as AsmItems
        |
        v
Run selected optimization passes on text items
        |
        v
AsmEmitter serializes the final assembly sections
        |
        v
Write NASM source file
```

### Function and statement lowering

Functions are emitted with explicit function-entry labels. The `functionLabel` helper both marks the label as a function boundary for CFG analysis and registers it as a global symbol. The generated function body includes a stack-frame prologue, parameter homing, lowered statements, a return label, restoration of saved state, and `ret`. The compiler emits `main` for top-level executable statements.

Expressions are lowered into x86-64 instructions using the backend's current register and stack conventions. For example, an integer literal is loaded into a general-purpose register; arithmetic emits the corresponding integer instruction sequence; array or struct access computes an address and emits a memory operation. Branches and loops use generated labels and conditional/unconditional jumps. Calls use the target calling convention setup implemented by the code generator.

### NASM serialization flow

```text
AsmEmitter state
        |
        v
Write "default rel"
        |
        v
Write external symbol declarations
        |
        v
Write global symbol declarations
        |
        v
Write .data declarations
        |
        v
Write .bss declarations
        |
        v
Write .rdata declarations
        |
        v
Write .text section
        |
        v
Serialize each AsmItem in order
        |
Label -> label; instruction -> mnemonic and operands;
comment/blank -> comment or empty line
        |
        v
Return complete NASM source text
```

The compiler writes this text to `src/codegen/output/<program>.asm`. If `--emit-exe` is specified, the existing external toolchain assembles it with `nasm -f win64`, then links the object file with GCC. NASM/GCC currently perform assembly and linking; they are not optimizer passes.

## 3. Optimization pipeline design

CTP-1 and CTP-2 are sequential passes over the same structured text-item stream. CTP-2 receives CTP-1's in-memory result; it does not parse the serialized NASM file.

```text
Generated AsmItem stream
        |
        v
Apply selected level: --opt=0 (none), --opt=1 (CTP-1),
or default/--opt=2 (CTP-1 followed by CTP-2)
        |
        v
Serialize resulting stream as NASM
```

Optimizations are conservative by design. Unsupported instruction forms, unknown effects, unsafe register/flag cases, or uncertain memory aliasing should prevent a rewrite rather than risk changing program behavior.

## 4. CTP-1 — conservative local optimization

### Engineering approach

CTP-1 is the first pass and targets safe local simplifications. It uses a small rule set over the structured assembly items. Local value rules run first; control-flow cleanup then repeats within a bounded loop until it stops changing the stream or reaches its iteration bound.

```text
AsmItem stream
        |
        v
Count input instructions
        |
        v
Fold adjacent constant arithmetic
        |
        v
Simplify supported identity arithmetic
        |
        v
Propagate safe local register copies
        |
        v
Remove redundant full-width self-moves
        |
        v
Repeat bounded control-flow cleanup
        |
Remove duplicate jumps, unreachable straight-line
instructions, jumps to next labels, and unreferenced labels
        |
        v
Count output instructions and report statistics
```

### Implemented CTP-1 transformations

- **Constant arithmetic folding:** combines supported adjacent constant `add`, `sub`, and `imul` operations when the required flag behavior is safe.
- **Identity arithmetic:** simplifies supported operations such as adding/subtracting zero or multiplying by one, subject to flag and width requirements.
- **Local register-copy propagation:** reuses a known register copy in a safe straight-line region and invalidates facts when register aliases or control-flow boundaries make them uncertain.
- **Redundant self-move removal:** removes supported full-width general-purpose register self-moves. A 32-bit self-move is not automatically redundant because writing a 32-bit register changes the upper half of its 64-bit register.
- **Jump and unreachable-code cleanup:** removes duplicate jumps, jumps to the following label, unreachable instructions after unconditional control transfer, and unreferenced non-function labels where safe.

Flag liveness, instruction width, register aliases, labels, and conservative fallback are important parts of these rules. CTP-1 does not perform whole-function CFG data-flow analysis.

## 5. CTP-2 — CFG and data-flow optimization

### Engineering approach

CTP-2 analyzes function-scoped control flow. It builds basic blocks and edges, performs data-flow analysis, applies transformations, and rebuilds the graph when branches or reachable code change. The analysis/cleanup loop is bounded.

```text
CTP-1 output
        |
        v
Build function-aware control-flow graph
        |
        v
Partition functions into basic blocks
        |
        v
Add branch and fall-through edges
        |
        v
Solve reachable-block integer constant data flow
        |
        v
Propagate proven constants into supported operands
        |
        v
Fold conditional branches with proven compare results
        |
        v
Rebuild CFG and remove unreachable basic blocks
        |
        v
Repeat analysis/branch cleanup when changed (bounded)
        |
        v
Eliminate safe local common subexpressions
        |
        v
Eliminate conservative local dead stores
        |
        v
Rebuild/validate CFG and collect report statistics
        |
        v
CTP-2 output
```

### Implemented CTP-2 transformations

- **Function-aware CFG construction:** identifies function boundaries, basic blocks, branch targets, fall-through, and control-flow edges. It reports malformed or unresolved control-flow structures as errors. Indirect jumps are handled conservatively.
- **Integer register constant propagation:** tracks supported width-aware integer register constants across reachable blocks. At a merge, a constant survives only when incoming paths agree. Calls, aliasing writes, and unknown instructions invalidate affected facts.
- **Constant conditional-branch folding:** folds a conditional branch only when its immediately relevant comparison and flags are proven sufficiently to determine the branch outcome.
- **Unreachable basic-block elimination:** removes blocks not reachable from function entry after CFG construction, while preserving conservative handling for indirect branches and relevant labels.
- **Local dead-store elimination:** removes overwritten stores only for proven-private frame-relative stack bytes, within a basic block, and under conservative memory-effect conditions.
- **Basic-block local CSE:** recognizes repeated supported integer register arithmetic and reuses an available result only while dependencies and flags remain safe. It may also remove a narrowly verified, balanced load/push/pop setup slice when reusing a value from a private stack slot.

**Scope note:** strength reduction is intentionally not part of the current optimizer. CTP-2 is complete for the selected scope above, not a claim that the compiler implements every possible global optimization.

## 6. Unified optimization report

The command-line output presents one combined **Optimization report** rather than exposing CTP-1 and CTP-2 as separate user-facing phases. It summarizes:

- Assembly instruction count before and after optimization, including percentage reduction.
- Rewritten instruction count when applicable.
- Summarized value/data-flow simplifications.
- Summarized control-flow simplifications.

The internal split into CTP-1 and CTP-2 is an engineering boundary that helps organize implementation and validation. It is intentionally hidden in the normal report.

## 7. Validation examples

The repository includes end-to-end CITU programs that exercise the compiler rather than a standalone optimizer test:

- `docs/tests/optimizer_ctp1.citu` exercises control-flow cleanup and compares optimized and unoptimized behavior.
- `docs/tests/optimizer_ctp2.citu` exercises constant propagation/branch folding, repeated arithmetic, and an overwritten local store. Expected output is `42`, `9`, `42`, `2`.
- `docs/tests/array_max.citu` prints five negative array values, then `yai raha max`, then the maximum (`-3`).

For behavioral validation, compile a test with `--opt=0` and with the default optimizer, run both executables, and compare their output. The optimizer's instruction-count reduction is a useful activity metric, but fewer instructions alone do not prove faster execution; performance claims require repeatable benchmarks.

## 8. Short evaluation explanation

> “The compiler lowers the typed AST into a structured stream of assembly items rather than optimizing raw assembly text. CTP-1 performs conservative local simplifications and branch cleanup. CTP-2 builds a function-aware control-flow graph and performs integer constant propagation, constant-branch folding, unreachable-block removal, conservative local dead-store elimination, and basic-block local common-subexpression elimination. Both passes run in sequence by default, then the emitter serializes declarations, data sections, and the final text section into NASM syntax. We validate by compiling CITU test programs with optimization off and on and comparing their executable output.”
