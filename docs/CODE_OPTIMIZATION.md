# CITU Compiler Optimization Phase

## Implemented architecture

The compiler lowers typed AST nodes into a structured assembly-item stream. The complete optimizer runs CTP-1 followed by CTP-2 on that stream, and the emitter serializes the result into assembly syntax consumed by the CITU assembler. The CITU assembler writes AMD64 COFF; the CITU linker resolves objects and writes a Windows PE32+ executable.

The design should preserve the existing separation between executable text instructions and non-code sections such as `.data`, `.bss`, and `.rdata`. Optimizer transformations must not accidentally rewrite data declarations, extern declarations, or global declarations.

## Overall optimization pipeline

```text
Typed AST
    |
    v
CodeGenerator
    |
    v
Structured assembly representation
    |
    v
CTP-1: Conservative Optimization
    |
    v
CTP-1 optimized instruction stream
    |
    v
CTP-2: Advanced Optimization
    |
    v
Final optimized instruction stream
    |
    v
AsmEmitter / CITU assembly serializer
    |
    v
program.asm
    |
    v
CITU assembler
    |
    v
CITU linker / PE writer
    |
    v
Executable
```

Both passes consume and produce the same structured representation. CTP-2 must not need to parse CTP-1's textual assembly output. This gives the pipeline a stable internal contract and allows each pass to be tested independently.

The optimizer is not an assembler or linker. It emits the supported assembly-item stream that the CITU emitter and assembler consume.

## Current implementation boundary

The combined CTP-1 → CTP-2 optimizer runs by default in the main compiler pipeline. Use `--opt=0` to disable optimization for a baseline, `--opt=1` for the CTP-1-only comparison mode, or `--opt=2` to explicitly select the full pipeline.

The implemented CTP-1 rules are:

- **Redundant instructions:** remove same-register moves only for full-width 64-bit general-purpose registers. A 32-bit self-move is retained because it zero-extends the corresponding 64-bit register.
- **Algebraic and constant simplification:** fold adjacent constant `add`, `sub`, and `imul` operations; simplify register `add`/`sub` by zero and `imul` by one. These transformations require the affected flags to be dead. Narrow-register operations are rewritten as same-width `mov` instructions when removing them would lose zero-extension or truncation behavior.
- **Local register-copy propagation:** propagate copies through straight-line, same-width general-purpose register `mov` instructions. Facts are invalidated on writes to overlapping register aliases and at labels or other instructions.
- **Jump simplification:** remove duplicate direct jumps and direct jumps to the following internal label. Remove unreferenced non-function labels.
- **Straight-line unreachable-code elimination:** remove instructions after a direct unconditional jump or return up to the next referenced label or function entry. Unknown indirect jumps conservatively preserve potential targets.

The optimizer changes only structured text items; data sections, extern declarations, and global declarations remain outside its input. Unsupported instructions and operand forms are left unchanged. Flag analysis recognizes the supported x86 status-flag readers and writers and stops conservatively at labels, control-flow boundaries, calls, and unknown instructions. The compiler prints one combined optimization report with instruction counts, net reduction, rewrites, and summarized value/data-flow and control-flow simplifications.

**CTP-1 status: complete for this defined conservative rule set.** CTP-2's implemented analyses and transformations are described below; the two passes run in order as one optimizer in the normal pipeline.

### CTP-2 implementation status

The first CTP-2 stage constructs a function-aware basic-block graph after CTP-1 and reports function, block, edge, and indirect-jump counts. It identifies labels and branch boundaries, resolves direct branch targets within their owning function, and does not create fallthrough edges across function boundaries. Missing/duplicate labels and cross-function jumps are reported as optimization errors. Indirect jumps conservatively connect to every block in their function.

The second stage performs forward, width-aware integer constant propagation over reachable CFG blocks. Equal constants are retained at predecessor merges; conflicting or unknown values are discarded. Supported register-to-register uses are rewritten to immediates only when the target instruction form and immediate encoding preserve the exact value. Writes to registers, partial aliases, calls, and unknown instructions invalidate facts conservatively. Memory values and floating-point values are not propagated.

The third stage folds conditional branches only when the immediately preceding compare is proven constant and computes flags exactly for the tracked operand width. It then rebuilds the CFG and removes blocks unreachable from the function entry, preserving address-taken labels and conservatively modeling indirect jumps as reaching every block.

The fourth stage removes redundant stores to the same proven-private `rbp`-relative stack bytes within a basic block. It does not optimize functions that take a frame address, does not remove stores across control-flow boundaries, and flushes pending candidates at calls or unknown memory accesses.

The fifth stage performs local value-numbered common-subexpression elimination for repeated integer register arithmetic in a basic block. It can reuse a still-available register value or a tracked private stack slot, invalidates facts on register/memory writes, and rewrites only when the affected status flags are dead. When reuse comes from a private stack slot, it removes the duplicate expression's register-load and balanced push/pop setup only if those instructions form the complete, side-effect-free input slice. Unknown effects and functions that take frame addresses disable the relevant memory facts.

`docs/tests/optimizer_ctp2.citu` exercises constant propagation/branch folding, repeated `a + b`, and an overwritten local store through the full compiler pipeline. The optimized and CTP-1-only builds must print the same output (`42`, `9`, `42`, `2`); the full pass should report at least one CSE and one dead store removed.

**CTP-2 status: complete for the selected scope—CFG, integer register constant propagation, constant branch folding, unreachable-block elimination, conservative local dead-store elimination, and basic-block local CSE. Strength reduction is intentionally excluded.** The default pipeline runs CTP-1 followed by CTP-2; `--opt=1` remains available for CTP-1-only comparisons.

### End-to-end CTP-1 regression program

`docs/tests/optimizer_ctp1.citu` exercises return-path cleanup, unreachable statements after returns, loop `break`/`continue` paths, and source-level identity arithmetic through the normal compiler pipeline. Run it with the default optimization or `--opt=1`, then again with `--opt=0`; both executions should print the same values (`40`, `7`, `9`, `8`). The optimized run should report applications of control-flow cleanup rules.

This CITU test intentionally validates only optimizations that the current code generator emits in recognizable forms. The code generator lowers arithmetic expressions to register-based instructions, so source-level identities need not trigger the optimizer's immediate-operand identity rules. A zero count for such rules is not itself a test failure; compare program behavior and confirm that applicable control-flow rules run.

## Shared optimizer infrastructure

### Structured assembly representation

The proposed representation should distinguish instructions from other assembly-stream elements.

A conceptual design is:

```text
AsmItem
  |
  +-- Instruction
  |     +-- mnemonic
  |     +-- operands
  |     +-- operand widths / type information
  |     +-- instruction category
  |     +-- optional source location
  |
  +-- Label
  |     +-- label name
  |
  +-- Comment
  |
  +-- Blank / formatting item
```

An instruction should contain, at minimum:

- Mnemonic/opcode.
- Ordered operand list.
- Structured operands, retaining operand kind.
- Operand width or sufficient width metadata to determine instruction semantics.
- Instruction category or effect classification.
- Optional source-line or code-generation origin metadata for diagnostics and reports.

The existing operand kinds are a useful starting point, but the optimizer will need more information than a raw operand string in some cases. In particular, memory operands may need structured base/index/scale/displacement or symbol information, and memory width must be known where it cannot be inferred safely from the opcode or surrounding type information.

The assembler intentionally accepts the NASM-style addressing forms emitted by the backend, not every x86-64 or NASM form. Unsupported operand forms are rejected by the assembler or conservatively left untouched by optimization.

### Instruction-effect model

Each supported instruction should have an effect description used by both passes.

The model should describe:

- Registers read.
- Registers written.
- Memory read behavior.
- Memory write behavior.
- Processor flags read.
- Processor flags written or undefined.
- Control-flow behavior.
- Whether the instruction may have externally observable side effects.
- Whether it is a call, return, branch, stack operation, or ordinary computation.

Illustrative examples:

| Instruction family | Typical effects | Optimization concern |
|---|---|---|
| `mov` | Reads source; writes destination; normally preserves flags | Destination overwrite and memory aliasing |
| `add`, `sub` | Read operands; write destination; modify flags | Flags may be consumed by later conditional branches |
| `cmp`, `test` | Read operands; write flags | Flags are observable by subsequent conditional branches |
| `jmp` | Changes control flow | Label references and reachability |
| Conditional jumps | Read flags and change control flow | Must preserve flag-producing instruction |
| `call` | Transfers control; may read arguments and clobber caller-saved state; may access memory | Treat as a conservative analysis boundary unless call effects are known |
| `ret` | Transfers control to caller | Function boundary |
| `push`, `pop` | Read/write stack memory and stack pointer | Stack state and calling convention |
| Floating-point/SSE instructions | Operate on XMM registers and may affect floating-point status | Preserve precision and floating-point semantics |

The table is illustrative, not a complete x86-64 specification. The implementation must define exact effects for every instruction it intends to optimize. Unknown instructions should be treated conservatively.

### Optimization rule registry

Optimization logic should be organized as individual rules rather than one large collection of nested conditionals.

A conceptual rule contains:

```text
OptimizationRule
    - rule identifier / name
    - pattern matcher
    - preconditions and safety checks
    - transformation
    - statistics counter
```

Example:

```text
RULE: REDUNDANT_SELF_MOVE

MATCH:
    mov REG, REG

PRECONDITIONS:
    source and destination identify the same register
    instruction has no relevant observable side effect

TRANSFORM:
    remove the instruction
```

A rule should declare the assumptions under which it is valid. If the required facts cannot be established, it must not transform the instruction.

### Shared statistics and reporting

The shared reporting layer should track:

- Instruction count before the pass.
- Instruction count after the pass.
- Number of instructions removed.
- Number of instructions rewritten.
- Number of transformations by rule.
- Number of basic blocks before and after, where applicable.
- Number of unreachable blocks removed, where applicable.
- Instruction-count reduction percentage.

The percentage is:

```text
reduction (%) =
    (before_count - after_count) / before_count * 100
```

Handle a zero-instruction input without division by zero.

Instruction count is a simple and reproducible metric, not a complete measure of runtime performance. Where practical, later benchmarking can include executable size and execution time.

## CTP-1 — Conservative Optimization

### Purpose and philosophy

CTP-1 is the first optimizer pass. Its responsibility is to simplify the instruction stream using local patterns and limited state tracking.

Its guiding principle is:

> Remove or simplify unnecessary work when the equivalence can be established locally, without requiring whole-function control-flow or global data-flow analysis.

CTP-1 should be predictable, conservative, and easy to test. It establishes the first measurable improvement before CTP-2 performs broader analysis.

### Proposed CTP-1 techniques

#### Redundant instruction elimination

Remove instructions that have no useful effect and whose removal does not change observable state.

Initial candidate patterns include:

- Same-register moves whose exact operand-width semantics make them redundant. In this x86-64 backend, a 32-bit self-move such as `mov eax, eax` is not generally removable because it clears the upper half of `rax`; CTP-1 removes only supported full-width general-purpose register self-moves.
- Identity operations such as adding or subtracting zero, but only when the effect on flags is proven irrelevant.
- Other narrowly defined identity patterns when the exact instruction semantics are modeled.

**Important flag constraint:** `add reg, 0` and `sub reg, 0` modify processor flags. They are not universally removable. A rule may remove such an instruction only when the flags it writes are not live or otherwise observable after the instruction. By contrast, a self-move generally preserves flags, but its exact removal still depends on the supported instruction form and metadata.

Do not treat `xor reg, 0` as a general identity-removal rule: it changes the destination and flags according to the instruction's actual semantics. `xor reg, reg` is a separate idiom with different behavior and must not be confused with a no-op.

#### Algebraic simplification

Simplify supported operations involving identities where the resulting value and all observable side effects remain equivalent.

Candidate cases include:

- Addition by zero.
- Subtraction by zero.
- Multiplication by one.
- Carefully validated constant arithmetic patterns.

The optimizer must account for:

- Integer width and signedness.
- Overflow and truncation behavior.
- Processor flags.
- Operand constraints.
- Whether the operation is integer or floating point.

Transformations such as replacing multiplication by a power of two with a shift should not be enabled merely because the mathematical values appear equivalent. They may have different flag behavior and target-dependent performance characteristics. Such transformations are deferred to the CTP-2 evaluation stage and require explicit validation.

#### Local instruction-sequence simplification

Use a small local register-state analysis to identify redundant data movement within a straight-line instruction region.

Illustrative sequence:

```asm
mov eax, 10
mov ebx, eax
mov ecx, ebx
```

If no intervening instruction changes `eax`, the last instruction may be rewritten to read from `eax`:

```asm
mov eax, 10
mov ebx, eax
mov ecx, eax
```

This is an illustrative opportunity, not a blanket rewrite rule. The implementation must verify:

- The original source register still contains the same value.
- No intervening instruction overwrites it.
- Register widths and sub-register relationships are compatible.
- The instruction does not rely on memory or other side effects.
- The rewrite does not cross a label, branch, call, or other analysis boundary unless the required facts are established.

A more conservative implementation may initially limit this rule to adjacent or very short sequences.

#### Jump simplification

Perform local control-flow cleanup without constructing a full CFG.

Candidate transformations:

- Remove an unconditional jump whose target label is the immediately following executable location.
- Remove duplicate consecutive unconditional jumps when the first jump already determines the same target.
- Identify labels with no incoming references and remove them only when they are not function entry points, exported symbols, or otherwise externally significant.

Labels must be tracked as structured items or through a reliable label-reference table. Text matching alone is insufficient.

#### Straight-line unreachable instruction elimination

Within a local linear region, remove instructions that cannot execute because an unconditional transfer of control precedes them and execution cannot reach them before the next valid target label.

Example:

```asm
jmp L1
mov eax, 10
add eax, 5
L1:
```

The two instructions between the jump and `L1` are unreachable by fall-through and may be removed, provided no other branch targets either instruction.

This rule requires label-reference information. It should not remove an instruction that is a valid branch target.

### CTP-1 boundaries

CTP-1 should not require:

- Whole-function CFG construction.
- Iterative global data-flow analysis.
- Interprocedural call-graph analysis.
- Full register allocation.
- Aggressive loop transformations.

It may use local register facts and label references, but should leave broader analysis to CTP-2.

### CTP-1 output

CTP-1 produces the same structured instruction representation it receives, with safe local transformations applied.

It should also produce a pass report containing:

- Input instruction count.
- Output instruction count.
- Removed instructions.
- Rewritten instructions.
- Per-rule application counts.
- Any skipped/unsupported instruction categories, if useful for diagnostics.

## CTP-2 — Advanced Optimization

### Purpose and philosophy

CTP-2 consumes the structured instruction stream produced by CTP-1. It performs broader analysis across basic blocks and control-flow paths.

Its guiding principle is:

> Understand how instructions interact across a function, identify redundant computation and memory operations, and simplify control flow while preserving the program's observable behavior.

CTP-2 is the more analysis-intensive pass. Its architecture should be built around basic blocks, a control-flow graph, and reusable data-flow information.

### Basic block construction

A basic block is a straight-line sequence of instructions with one entry point and no branch into its middle. Control may leave the block only at its end.

Identify leaders using these rules:

1. The first instruction of each function is a leader.
2. Every branch target is a leader.
3. The instruction immediately following a conditional or unconditional branch is a leader, if such an instruction exists.
4. Function entry and exit boundaries must be respected.

Partition the instruction stream at these leaders.

The implementation must first identify function boundaries reliably. It must not accidentally connect the end of one function to the beginning of another as though they were ordinary fall-through instructions.

### Control-flow graph construction

Represent each basic block as a graph node.

Add directed edges for possible control transfers:

- Conditional branch: an edge to the branch target and an edge to the fall-through block.
- Unconditional jump: an edge to the target block only.
- Ordinary block completion: an edge to the next block when fall-through is valid.
- Return: no successor within the current function.
- Calls: remain ordinary control-flow fall-through at the caller level unless a separate interprocedural model is introduced.

Illustrative graph:

```text
              ENTRY
                |
                v
           [Condition]
             /     \
          True     False
           |         |
           v         v
        [Block A] [Block B]
             \      /
              \    /
                v
               EXIT
```

The graph should maintain predecessor and successor relationships. This representation will support reachability and data-flow analyses.

### Constant propagation

Track values known to be constant and propagate them through subsequent instructions.

Illustrative sequence:

```asm
mov eax, 10
mov ebx, 20
add eax, ebx
```

A constant-propagation analysis may establish that the resulting value in `eax` is 30. The final rewrite must preserve the original register and flag behavior; replacing the entire sequence with a single `mov eax, 30` is not automatically valid if flags produced by `add` are observable.

Use an abstract value domain such as:

| Abstract value | Meaning |
|---|---|
| Constant(value, width) | The tracked location is known to contain a specific constant |
| Unknown / Overdefined | The value cannot be represented as one known constant |
| Uninitialized / Not yet analyzed | No usable definition has been established at the current analysis point |

For a CFG, merge information from predecessor blocks using a defined meet/join operation. Where predecessor values disagree, the result becomes unknown unless the analysis can establish a common constant.

Invalidate facts when:

- A register is overwritten.
- A memory location is written.
- A call may modify relevant state.
- An unknown instruction may affect tracked state.
- Control-flow merging makes the value uncertain.

Initially prioritize integer constants. Floating-point constant propagation may be added only with explicit precision, rounding, NaN, signed-zero, and exception/flag considerations.

### Dead store elimination

Remove a store when its value is overwritten before any possible read and the store has no other observable effect.

Illustrative sequence:

```asm
mov dword [rbp-4], 10
mov dword [rbp-4], 20
mov eax, dword [rbp-4]
```

If both stores refer to the same proven local stack location and no intervening operation can observe the first value, the first store is redundant:

```asm
mov dword [rbp-4], 20
mov eax, dword [rbp-4]
```

Initial scope should focus on statically identifiable local stack slots.

Treat the following conservatively until alias and side-effect analysis is sufficient:

- Global variables.
- Array elements with potentially dynamic indices.
- Struct members where addresses may alias.
- Memory passed to external functions.
- Arbitrary pointer-based memory.
- Volatile or otherwise observable memory, if supported in the language/target model.

The analysis must account for reads along all reachable paths, not only the next textual instruction.

### Common subexpression elimination (CSE)

Identify repeated computations whose operands have not changed between evaluations.

Illustrative sequence:

```asm
mov eax, [rbp-4]
mov ebx, [rbp-8]
add eax, ebx
mov [rbp-12], eax

mov eax, [rbp-4]
mov ebx, [rbp-8]
add eax, ebx
mov [rbp-16], eax
```

Both computations appear to calculate the same expression:

```text
local_A + local_B
```

If the two memory locations are proven unchanged and the computed value remains available, the second computation may reuse the first result.

A value-numbering approach is proposed. An expression signature can include:

```text
operation + operand identities + operand widths/types
```

Example:

```text
ADD | INT32 | STACK[-4] | STACK[-8]
```

The analysis should:

- Canonicalize operand order for operations that are genuinely commutative under the relevant semantics.
- Track definitions and invalidations.
- Invalidate expressions when dependencies are modified.
- Respect register overwrites and memory writes.
- Avoid reusing a value across calls or unknown side effects without proof.
- Preserve required processor-flag behavior.

CSE must not assume that mathematically equivalent expressions are always machine-equivalent. Floating-point reassociation, signed overflow, integer width, and flag behavior require separate treatment.

### Unreachable basic block elimination

Use graph reachability to remove entire basic blocks that cannot be reached from the function entry.

Procedure:

1. Identify the entry block for a function.
2. Traverse successor edges from that block.
3. Mark all visited blocks as reachable.
4. Identify blocks not visited.
5. Remove unreachable blocks and their contained instructions.
6. Rebuild or validate label references and branch targets.
7. Ensure no function entry, exported symbol, or externally visible target is removed.

This extends CTP-1's local unreachable-instruction cleanup to function-level control-flow analysis.

### Branch and control-flow simplification

Use known conditions and CFG structure to simplify branches.

Illustrative sequence:

```asm
mov eax, 0
cmp eax, 0
je L1
```

If analysis proves the comparison result and confirms that the flags used by the branch are exactly those produced by the comparison, the conditional branch may be replaced with an unconditional jump:

```asm
jmp L1
```

The now-unreachable fall-through path may subsequently be removed through CFG reachability.

Other candidate transformations:

- Remove redundant unconditional branches.
- Simplify blocks that contain only a jump to another block.
- Merge compatible adjacent basic blocks when predecessor/successor conditions permit.
- Simplify constant conditional branches.
- Remove unreachable branch paths after a condition is proven.

Every branch transformation must preserve label correctness and must not merge across function boundaries or discard externally visible entry points.

### Strength reduction — controlled extension

Strength reduction is a candidate extension within CTP-2, not an unconditional initial transformation.

For example, multiplication by a power of two may sometimes be represented using a shift. However, the operations can differ in flags, overflow interpretation, operand constraints, and performance on the target CPU.

Only implement a specific replacement after:

- The operand width and signedness are known.
- The exact result semantics are equivalent.
- Flag effects are either preserved or proven irrelevant.
- The target instruction is valid for the operand form.
- Tests establish correctness and the expected benefit.

It is acceptable to defer this technique if the required safety model is not ready.

## Pass interaction and ordering

The agreed order is:

```text
Code generation
    |
    v
CTP-1
    |
    v
CTP-2
    |
    v
CITU assembly serialization
```

CTP-1 is deliberately conservative and prepares a cleaner stream. CTP-2 then performs broader analysis over that stream.

Both passes must use the same instruction representation and effect model. CTP-2 should not depend on CTP-1's internal implementation details; it depends only on the shared representation and documented invariants.

Pass ordering matters. For example:

- Local simplification in CTP-1 may expose simpler instructions for CTP-2.
- CTP-2 constant propagation may expose new unreachable blocks.
- Dead-store elimination may depend on the CFG and data-flow facts constructed by CTP-2.

Within CTP-2, transformations may need to run in a defined sequence or to a fixed point. The implementation should avoid unbounded repeated optimization. A bounded worklist or explicit iteration limit can be used where analyses require convergence.

The initial implementation should use a documented deterministic pass order. Re-running a pass should not cause uncontrolled changes.

## Correctness and safety requirements

Optimization must preserve the observable behavior of the unoptimized program for the supported CITU and target subset.

### Register dependencies

Track register reads and writes. Account for overlapping x86-64 register names and widths, such as `rax`, `eax`, `ax`, and `al`. A write to a sub-register may affect the full register according to x86-64 semantics; the model must represent this correctly.

### Processor flags

Flags are part of machine state. Arithmetic and comparison instructions may write flags, and conditional branches may read them.

A transformation must preserve flags when they are live. The optimizer must not remove or replace a flag-producing instruction merely because the destination value appears unchanged.

### Memory dependencies and aliasing

A memory location may be read or written through different operand forms. Initially optimize only locations whose identity can be established reliably, especially known local stack slots.

Unknown memory effects should invalidate potentially affected facts rather than invite speculative optimization.

### Calls and calling conventions

A function call may:

- Read arguments.
- Write return-value registers.
- Clobber caller-saved registers.
- Access global or aliased memory.
- Produce externally observable side effects.

Until function-specific effect summaries exist, treat calls as conservative barriers for register and memory facts that may be affected.

Preserve stack alignment, shadow-space requirements where applicable, argument setup, callee/caller-saved register conventions, and return-value handling used by the current code generator and target ABI.

### Stack and control flow

Do not remove, reorder, or rewrite stack operations without tracking stack-pointer state and their interaction with calls, local variables, and returns.

Preserve function boundaries, labels, branch targets, return paths, and externally visible symbols.

### Unknown instructions and unsupported forms

If the optimizer encounters an instruction or operand form for which its effect model is incomplete, it must preserve that item and invalidate any facts that could be affected.

**Conservative fallback is the default.** Skipping an optimization is preferable to emitting incorrect code.

## Testing and validation strategy

Testing will be performed at three levels.

### Level 1 — Individual rule tests

Each optimization rule should have isolated input and expected output tests.

Example test categories:

| Category | Example | Expected property |
|---|---|---|
| Self-move | `mov eax, eax` | Removed when rule preconditions hold |
| Identity arithmetic | Add/subtract zero | Removed only when flag effects are irrelevant |
| Register sequence | Redundant register transfer | Rewritten only when source value is still valid |
| Jump to next label | `jmp L1` immediately followed by `L1:` | Jump removed |
| Unreachable sequence | Instructions after unconditional jump | Removed only if not branch targets |
| Constant propagation | Known constant used in later operation | Constant fact propagated safely |
| Dead store | Local stack slot overwritten before any read | Earlier store removed when all paths prove it dead |
| CSE | Repeated expression with unchanged dependencies | Redundant computation reused safely |
| Unreachable block | CFG node not reachable from function entry | Block removed and labels revalidated |
| Constant branch | Condition proven true/false | Branch simplified and CFG updated |

Each test should include negative cases where a superficially similar optimization must **not** happen, such as a flag value being consumed by a later conditional jump or a call invalidating a tracked value.

### Level 2 — Compiler integration tests

Run the existing CITU test programs through the full compiler pipeline with optimization disabled, with CTP-1 enabled, and with both CTP-1 and CTP-2 enabled.

The existing parser modes must remain supported:

- LL(1)
- SLR(1)

Because both parser modes share AST construction and downstream stages, the optimizer should receive the same kind of generated instruction representation regardless of parser selection.

Integration tests should cover:

- Integer arithmetic.
- Floating-point operations.
- Conditional statements.
- Loops.
- Functions and calls.
- Local and global variables.
- Arrays.
- Structs and member access.
- Input/output operations.
- Break, continue, and return paths.
- Generated labels and multiple functions.

### Level 3 — Execution equivalence

For each suitable test program:

```text
                         CITU source
                              |
                 +------------+------------+
                 |                         |
                 v                         v
          Optimization OFF          Optimization ON
                 |                         |
                 v                         v
          Unoptimized code          CTP-1 -> CTP-2
                 |                         |
                 v                         v
          CITU assembly              CITU assembly
                 |                         |
                 v                         v
             Executable A             Executable B
                 |                         |
                 +------------+------------+
                              |
                              v
                    Compare observable behavior
```

Compare standard output, relevant program results, exit status, and other observable effects appropriate to the test.

Matching test outputs are evidence, not a formal proof. Correctness also depends on explicit rule preconditions, instruction-effect modeling, and targeted negative tests.

Where possible, retain the unoptimized assembly and optimized assembly as test artifacts to make transformations inspectable.

## Optimization metrics and reports

Each pass should report its own results. A combined summary should compare the original stream, the CTP-1 output, and the CTP-2 output.

Illustrative report format:

```text
CITU OPTIMIZATION REPORT
========================

CTP-1
----
Instructions before:       <measured>
Instructions after:        <measured>
Instructions removed:      <measured>
Instructions rewritten:    <measured>
Rule applications:         <measured>
Instruction reduction:    <measured>%

CTP-2
----
Instructions before:       <measured>
Instructions after:        <measured>
Instructions removed:      <measured>
Instructions rewritten:    <measured>
Basic blocks before:       <measured>
Basic blocks after:        <measured>
Unreachable blocks removed:<measured>
Rule applications:         <measured>
Instruction reduction:    <measured>%

COMBINED
--------
Original instructions:     <measured>
Final instructions:        <measured>
Total instruction reduction:<measured>%
```

All values must be calculated from the actual instruction stream. Do not hardcode sample statistics.

Metrics to consider:

- Instruction count.
- Number of transformations by rule.
- Number of basic blocks.
- Number of unreachable blocks eliminated.
- Assembly file size.
- Executable size.
- Execution time for suitable repeatable benchmarks.

Instruction-count reduction is useful for demonstrating optimizer activity, but fewer instructions do not automatically guarantee faster execution. Performance claims should be supported by repeatable measurements on the target environment.