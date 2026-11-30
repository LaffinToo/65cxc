# CxC Optimization Pipeline & 6502 Backend Architecture Specification

> **Category**: Compiler Optimization & Target Code Generation  
> **Compiler Version**: CxC Core Engine 2.10.1  
> **Scope**: 6-Pass IR Optimizer, Native 6502 Instruction Fusion, and Self-Hosted Machine Peephole Engine  

---

## 1. Overview

Optimization in CxC operates at two distinct pipeline stages:
1. **Host IR Optimization (`cxc_optimizer.c`)**: Multi-pass algebraic simplification, constant folding, and dead code elimination performed on 32-bit intermediate representation words before target emission.
2. **Native 6502 Instruction Fusion (`cxc_target_6502.c`)**: Backend peephole windowing that fuses multi-instruction IR sequences into optimal 6502/65C02 addressing modes.
3. **In-Place Machine Code Peephole Optimizer (`apps/cxco.cxc`)**: Runtime byte scanner that removes redundant loads, tail calls, and duplicate register transfers in self-hosted environments.
4. **Multi-Pass Small-C IR Optimizer (`apps/cxc-oc.cxc`)**: Linear IR optimization pipeline executing compile-time constant folding, 65C02 STZ zero stores, and direct memory INC/DEC instruction generation.

---

## 2. Host IR 6-Pass Optimization Pipeline (`cxc_optimizer.c`)

When optimization is enabled (`-O1` or `-O2`), the program's IR is processed iteratively:

```text
  ┌────────────────────────────────────────────────────────────────────────┐
  │                        6-PASS IR OPTIMIZER                             │
  ├───────────────┬────────────────────────────────────────────────────────┤
  │ PASS          │ PURPOSE & OPTIMIZATION ACTION                          │
  ├───────────────┼────────────────────────────────────────────────────────┤
  │ Pass 1        │ Constant Folding (compile-time arithmetic evaluation)  │
  │ Pass 2        │ Algebraic Simplification & Strength Reduction          │
  │ Pass 3        │ Redundant Load / Store Elimination                     │
  │ Pass 4        │ Status Flag & Zero-Branch Optimization                 │
  │ Pass 5        │ Dead Code & Unreachable Block Elimination              │
  │ Pass 6        │ NOP Compaction & Jump Target Relocation                │
  └───────────────┴────────────────────────────────────────────────────────┘
```

### Pass 1: Constant Folding across Immediate Patterns
Fuses adjacent `LOAD_IMM` instructions combined with arithmetic or comparison operations:
- `t0 = 5; t1 = 3; t0 = t0 + t1;` $\longrightarrow$ `t0 = 8;`
- Supports `ADD`, `SUB`, `MUL`, `DIV`, `MOD`, `AND`, `OR`, `XOR`, `SHL`, `SHR`, and all comparison relations (`EQ`, `NE`, `LT`, `LE`, `GT`, `GE`).

### Pass 2: Algebraic Simplification & Strength Reduction
Replaces costly arithmetic with zero-cost or bitshift operations:
- Identity additions and subtractions (`x + 0`, `x - 0`) $\longrightarrow$ eliminated.
- Identity multiplications (`x * 1`) $\longrightarrow$ eliminated.
- Multiplications by powers of two (`x * 8`) $\longrightarrow$ converted to shift `x << 3`.
- Multiplications by zero (`x * 0`) $\longrightarrow$ `LOAD_IMM 0`.

### Pass 3: Redundant Load / Store Elimination
Eliminates round-trip memory transfers between packet fields and evaluation temporaries:
- A store to a packet field followed immediately by a reload of the same field into another temporary reuses the existing register.

### Pass 4: Status Flag & Zero-Branch Optimization
Takes advantage of 6502 CPU status flags set automatically by arithmetic and load instructions:
- When a comparison against zero (`CMP 0`) immediately follows an operation that already sets the Zero and Negative flags, the explicit comparison instruction is dropped.

### Pass 5: Dead Code Elimination
- Scans for unreachable blocks following unconditional jumps (`OP_JMP`, `OP_RET`, `OP_HALT`) that lack incoming branch targets.
- Replaces dead instructions with `OP_NOP`.

### Pass 6: NOP Compaction
- Compacts all `OP_NOP` instructions out of the code array.
- Adjusts all branch, jump, and call offsets to point to valid post-compaction instruction indices.

---

## 3. Native 6502 Instruction Fusion (`cxc_target_6502.c`)

During code generation, `cxc_target_6502.c` inspects multi-instruction IR sequences to emit optimal native 6502 code:

### 1. Fused 4-Instruction Compare + Jump (`is_cmp_imm_jz_seq`)
Detects:
```text
ip+0: OP_LOAD_FIELD  (r_dst=tA, offset=off)
ip+1: OP_LOAD_IMM    (imm=val)
ip+2: OP_CMP_EQ/NE   (r_dst=tA, r_src=tB)
ip+3: OP_JZ          (target=label)
```
Emits direct 6502 zero-overhead comparison:
```assembly
LDA     pkt_base + offset
CMP     #val
BEQ/BNE label
```
Bypasses temporary register writes and boolean condition synthesis entirely.

### 2. In-Place Variable Increment / Decrement (`is_var_incdec_seq`)
Detects variable loads followed by addition/subtraction of 1 and storage back to the same variable:
```assembly
INC     pkt_base + offset
; or
DEC     pkt_base + offset
```
Directly executes on memory without touching the Accumulator.

### 3. Direct Store Optimization (`is_direct_store_seq`)
Detects constant or register assignments to packet variables:
- Value is zero: Emits `STZ pkt_base + offset` (on 65C02).
- Non-zero: Emits `LDA #imm; STA pkt_base + offset`.

### 4. Zero Global Evaluation Scratch RAM
Evaluation temporaries (`ARG_T_LO`, `ARG_T_HI`) are mapped to the micro-leased Zero-Page scratchpad (`$02..$05`). Dummy global BSS memory reservation (`eval_base`) is 0 bytes.

---

## 4. Self-Hosted Peephole Optimizer (`apps/cxco.cxc`)

In standalone 6502 environments without host compiler tooling, `cxco.cxc` executes an in-place machine code peephole pass:

1. **Redundant Load after Store**:
   `STA $addr` (8D lo hi) followed immediately by `LDA $addr` (AD lo hi) has its `LDA` converted to `NOP` ($EA), saving 4 CPU cycles.
2. **Tail Call Optimization**:
   `JSR target; RTS` ($20 lo hi; $60) is converted to `JMP target; NOP` ($4C lo hi; $EA), saving 6 CPU cycles and preserving hardware stack depth.
3. **Redundant Register Transfers**:
   `TAX; TXA` ($AA $8A) and `TAY; TYA` ($A8 $98) have the inverse transfer converted to `NOP`, preserving the index register without clobbering the Accumulator.

---

## 5. Multi-Pass Small-C IR Optimizer (`apps/cxc-oc.cxc`)

The native Small-C compiler features a dedicated 3-pass optimization pipeline operating over a linear intermediate representation:

1. **Constant Folding**: Pre-computes immediate binary operations at compile time (e.g. `40 + 2` $\longrightarrow$ `42`) and tombstones redundant addition instructions with `IR_NOP`.
2. **65C02 STZ Zero-Store**: Converts immediate stores of `0` into direct single-instruction `STZ $zp`, saving 2 code bytes and 2 execution cycles.
3. **65C02 INC / DEC In-Place**: Detects variable increments or decrements by 1 and emits direct `INC $zp` or `DEC $zp` instructions, eliminating accumulator churn and saving 5 bytes per operation.
