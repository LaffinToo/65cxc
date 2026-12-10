# CxC (Sexy) — High-Level Assembler (HLA), 6502/65C02 Compiler & Virtual Architecture

**Specification:** CxC Language Reference v2.11.10  
**Target Architecture:** MOS 6502 (NMOS) / MOS 65C02 (CMOS) / CxC Virtual Machine (`cxcm`)  
**Distribution:** Standalone C99 Edition (Zero External Dependencies)  

---

## 💡 Overview

**CxC** (pronounced *Sexy*) is a minimalist, uniform-prefix High-Level Assembler (HLA), optimizing compiler, and virtual machine runtime engineered specifically for MOS 6502, 65C02, and 6502-class virtual architectures. CxC combines the raw control and deterministic cycle counting of assembly with modern structured programming constructs:

- **Deterministic 2-Pass Compiler**: Zero-AST, 2-pass deterministic compilation that completely eliminates fixup lists and backpatching. Pass 1 discovers symbols, packet layouts, function addresses, and table fixups; Pass 2 directly generates machine bytecode and static table vectors with immediate symbol resolution.
- **Uniform Prefix Notation**: Strict, uniform syntax for unsigned/signed variables (`b:var;`, `sb:var;`, `w:var;`, `sw:var;`), memory access (`*b:addr`, `*sb:addr`, `*w:addr`, `*sw:addr`), and address-of (`a:var`, `a:func`).
- **Type-Driven Signed Relational Comparisons**: Standard `<`/`<=`/`>`/`>=` operators promote automatically to signed branch logic ($N \oplus V$ on 6502) whenever operands are signed.
- **Hardware Register Mapping**: Direct HLA access to CPU hardware registers (`_A`, `_X`, `_Y`, `_SP`, `_PC`) and 16-bit composite register pairs (`_AX`, `_XA`, etc.).
- **Zero Global Evaluation RAM**: Evaluation temporaries micro-lease an active 4-byte Zero-Page scratchpad (`$02..$05`), reserving 0 bytes of dummy RAM in the BSS heap.
- **On-Demand Selective Library Linker (`@library "name"`)**: Modular library linking with automatic dead-code stripping. Only routines actually called or referenced via `a:func` are linked into the binary; uncalled functions take 0 bytes and 0 instructions.
- **Generic Machine & OS Target Resolution (`@machine`, `@os`)**: Clean decoupling of hardware ROMs and operating systems from compiler binaries. Target vectors and shims are discovered dynamically in the shared library (`lib/`).
- **Pure NMOS 6502 & CMOS 65C02 Targets**: Select architecture via `@cpu '6502'` or `@cpu '65c02'`. NMOS targets automatically replace CMOS instructions (`STZ`, `BRA`, `PHX`/`PLX`, `INC A`/`DEC A`) with deterministic NMOS sequences.
- **Native Swap Operator (`<=>`)**: Directly exchange values between CPU registers, variables, or memory pointers in a single statement (`_A <=> _X;`, `v1 <=> v2;`, `*b:p1 <=> *b:p2;`).
- **Structured Packet Tables & Arrays**: Declare structured data types (`packet Point { b:x, b:y }`), instantiate tables in ROM (`table Point enemies[4] = [ ... ];`), or arrays in RAM (`packet Point pts[4];`), accessing members via dot syntax (`pts[1].x = 15;`).
- **Self-Describing CXB Container Format**: 16-byte header with target machine profile validation (`cxcm`), load address, execution entry point, and autorun flags.
- **Symbolic Jump Tables & Indirect Calls**: First-class function-pointer tables (`table:w OP_VEC = [ a:fn_a, a:fn_b ];`), scalar function pointers (`w:fp = a:fn;`), and indirect dispatch (`OP_VEC[idx]();`, `fp();`) via `OP_CALL_IND` and 6502 `rts_tramp`.
- **Expanded Large-Program Limits**: Supports up to 256 packet fields, 1024 symbols, and 16384 IR instructions with explicit overflow diagnostics and 64 KB binary capacity guard.
- **Dedicated MOS 6502/65C02 Emitter**: Direct generation of cycle-timed assembly (`.s`), flat binaries (`.bin`), and containerized executables (`.cxb`).

---

## 🏛️ Flagship Showcase Suite (`apps/`)

All major tools in the CxC ecosystem are self-hosted and written in CxC:

- **`cxcbasic.cxc`**: Interactive BASIC interpreter & large-program showcase (`~58 KB` 65C02 binary).
- **`cxcmachine.cxc`**: 14K Virtual Machine Hypervisor featuring dual 64K segments, 1KB low-memory system page (ZP, stack, dual 256-byte input/output ring buffers), 50KB unbroken user RAM, 1KB MMIO device window, and 12KB ROM space. Bridges guest I/O directly to native host VM routines.
- **`cxcrom.cxb`**: 12KB System ROM featuring **CxCMon** (Wozmon-inspired minimalist monitor at `$FF00`), hardware vectors, and hypervisor MMIO drivers.
- **`cxc-c.cxc`**: Native Small-C compiler written in CxC, emitting ZP-free 65C02 machine code (under 16 KB ROM ceiling; see [`docs/CXC_C_MANUAL.md`](docs/CXC_C_MANUAL.md)).
- **`cxc-oc.cxc`**: Multi-pass optimizing Small-C compiler featuring in-memory Linear IR, compile-time constant folding, 65C02 `STZ` zero-stores, and direct in-place `INC`/`DEC` instructions.
- **`cxc.cxc` & `cxco.cxc`**: Self-hosted CxC in-memory compilers with single-cycle keyword dispatch and resident peephole optimization.
- **`cxci.cxc`**: Lightweight in-memory diagnostic script interpreter.
- **`6502disa.cxc`**: Cycle-timed 6502/65C02 disassembler available as both a CLI tool and an interactive monitor command.
- **`asm2cxc.cxc`**: Legacy 6502 assembly to modern structured CxC HLA decompiling transpiler.
- **`tetris.cxc`**: Authentic 1984-style text-mode Tetris homage with `[]` tetrominoes and ANSI terminal rendering.

---

## 🛠️ Building & Running

Built with pure C99 with **zero external dependencies**:

```bash
# Build compiler and runtime binary (bin/cxc or cxc.exe)
make

# Run an HLA script directly on the internal VM
./cxc examples/hello_6502.cxc --run

# Compile script to self-describing 65C02 CXB binary
./cxc my_script.cxc -o my_script.cxb

# Compile script to 6502 assembly
./cxc my_script.cxc -t 6502 -o my_script.s

# Boot the 14K Machine Hypervisor with ROM into Wozmon
./cxc -run apps/cxcmachine.cxc -rom apps/cxcrom.cxb

# Boot the Hypervisor and auto-run an application
./cxc -run apps/cxcmachine.cxc -rom apps/cxcrom.cxb examples/tetris.cxc

# Run complete test suite
make test
```

---

## 📚 Documentation Suite

Comprehensive technical manuals and reference guides are located in `docs/`:
- **[USER_MANUAL.md](docs/USER_MANUAL.md)**: Complete language reference, prefix notation, grammar, and examples.
- **[TECHNICAL_MANUAL.md](docs/TECHNICAL_MANUAL.md)**: 2-pass compiler architecture, IR opcode set, and 6502 backend implementation.
- **[OPTIMIZER_SPEC.md](docs/OPTIMIZER_SPEC.md)**: 6-pass IR optimizer, instruction fusion, and peephole engine.
- **[STDLIB_SPEC.md](docs/STDLIB_SPEC.md)**: Standard library module catalog (`math`, `memory`, `strings`, `sys`).
- **[MEMORY_MAP.md](docs/MEMORY_MAP.md)**: 64KB Apple II & 14K CxC-Machine memory maps, MMIO layouts, and ring buffers.
- **[TODO.md](docs/TODO.md)**: Active project roadmap and milestone tracker.
