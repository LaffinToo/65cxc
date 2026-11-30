# CxC (Sexy) User Manual & Language Reference

**Language Version:** CxC 2.11.5  
**Target Environment:** MOS 6502 / 65C02 Dedicated Native Backend & In-Memory Runtime Engine  

---

## Table of Contents

1. [Introduction](#1-introduction)
2. [Program Structure & Modules](#2-program-structure--modules)
3. [Packets, Variables & CPU Registers](#3-packets-variables--cpu-registers)
4. [Functions & Visibility (Export vs. Private)](#4-functions--visibility-export-vs-private)
5. [Forward Declarations & 2-Pass Resolution](#5-forward-declarations--2-pass-resolution)
6. [Control Structures](#6-control-structures)
7. [Direct Memory Addressing (*b:, *w:)](#7-direct-memory-addressing-b-w)
8. [Standard Library & Selective Linker (@library)](#8-standard-library--selective-linker-library)
9. [The Self-Hosted In-Memory App Suite](#9-the-self-hosted-in-memory-app-suite)
10. [CLI & Compiler Tooling](#10-cli--compiler-tooling)
11. [Progressive Example Walkthrough](#11-progressive-example-walkthrough)

---

## 1. Introduction

**CxC** (also known by its binary alias `sexy`) is a target-independent systems scripting language and High-Level Assembler (HLA) engineered for constrained 8-bit and 16-bit architectures, specifically the MOS 6502 and 65C02 microprocessors.

Rather than relying on dynamic heap allocators or complex runtime runtimes, CxC programs operate over structured, statically sized **Packet Frames** resident in memory.

### Deterministic 2-Pass Compilation
CxC compiles without Abstract Syntax Trees (AST) or fixup backpatch lists:
- **Pass 1 (Symbol & Layout Discovery)**: Scans source tokens, calculates exact packet layouts, sizes, and records function entry points.
- **Pass 2 (Direct Machine Emission)**: Emits cycle-timed MOS 6502/65C02 assembly (`.s`) or flat machine code binaries (`.bin`) with immediate $O(1)$ symbol address resolution.

---

## 2. Program Structure & Modules

Every CxC file defines a module namespace:

```cxc
module SensorApp;
```

If omitted, the module name defaults to `Main`.

### Applications vs. Modules
- **Applications**: Contain top-level statements or an `export step` representing the entry point (e.g., `main` or `run`).
- **Modules**: Reusable libraries declaring packets and exposing `export step` functions while keeping internal helpers private.

---

## 3. Packets, Variables & CPU Registers

State is held within an explicitly structured **Packet Frame** in resident RAM. Variables are declared using uniform prefix notation:
- `b:var;` — 1-byte (8-bit) unsigned scalar
- `sb:var;` — 1-byte (8-bit) signed byte scalar
- `w:var;` — 2-byte (16-bit) unsigned word scalar
- `sw:var;` — 2-byte (16-bit) signed word scalar
- `*b:addr` — 8-bit unsigned byte dereference at memory address
- `*sb:addr` — 8-bit signed byte dereference at memory address (sign-extended to 16 bits)
- `*w:addr` — 16-bit unsigned word dereference at memory address
- `*sw:addr` — 16-bit signed word dereference at memory address
- `a:var` / `a:func` — Address-of operator returning packet offset or function entry address

### Type-Driven Signed Relational Comparisons
Comparisons (`<`, `<=`, `>`, `>=`) preserve standard C-style syntax (`xx < sig`) and are automatically promoted to signed operations when either operand is signed (`sb:`, `sw:`, `*sb:`, `*sw:`, or negative literals):
- `<` lowers to signed less-than (`OP_CMP_LTS`) using 6502 $N \oplus V$ overflow branch logic.
- `<=` lowers to signed less-or-equal (`OP_CMP_LES`).
- `>` and `>=` are synthesized cleanly via logical inversion (`!`) without clobbering CPU state.

```cxc
packet SensorState {
    w:reading,
    w:offset,
    b:status,
    b:flags
}
```

### User Variable Freedom (`r0..r15`)
`r0..r15` are **not reserved keywords** and are never banned. User scripts can freely declare and use them as standard identifiers:
```cxc
b:r0 = 42;
w:r1 = 1000;
```

### Pre-Defined CPU Hardware Registers
CxC provides direct High-Level Assembler access to pre-defined CPU hardware registers:
- **8-bit Hardware Registers**: `_A` (Accumulator), `_X` (X Index), `_Y` (Y Index), `_SP` (Stack Pointer), `_PC` (Program Counter).
- **16-bit Composite Pairs**: `_AX`, `_XA`, `_AY`, `_YA`, `_XY`, `_YX`.

```cxc
_A = 100;
_X = 25;
w:sum = _A + _X;
```

### Array Fields
Packets support fixed-size scalar arrays:
```cxc
packet BufferState {
    w:buffer[4]
}

buffer[0] = 10;
buffer[1] = 20;
buffer[2] = buffer[0] + buffer[1];
```

### Structured Packet Tables & Arrays
Packets define lightweight data structure layouts for ROM tables or RAM arrays:

```cxc
packet Point {
    b:x,
    b:y
}

// 1. Structured table in ROM (constant code space)
table Point enemies[4] = [
    10, 20,
    30, 40,
    50, 60,
    70, 80
];

// 2. Structured array in RAM (packet frame)
packet Point pts[4];

export step update {
    pts[1].x = 15;
    pts[1].y = enemies[1].y;
    return pts[1].y;
}
```

### Native Swap Operator (`<=>`)
Directly exchanges values between registers, variables, or memory pointers:
- `_A <=> _X;` (Hardware register to hardware register)
- `_A <=> var;` (Hardware register to variable)
- `v1 <=> v2;` (Variable to variable)
- `*b:p1 <=> *b:p2;` (Pointer to pointer)

---

## 4. Functions & Visibility (Export vs. Private)

Functions encapsulate logic with strict compile-time boundaries:

### Private Functions (`step` / `func`)
Functions declared without `export` are private to the module. They can be invoked freely within the module, but cannot be called by external modules:

```cxc
step clamp_value(val, min_v, max_v) {
    if (val < min_v) { return min_v; }
    if (val > max_v) { return max_v; }
    return val;
}
```

### Public Functions (`export step` / `export func`)
Functions declared with `export` are exposed to consuming modules and external entry points:

```cxc
export step process_sample {
    reading = clamp_value(reading, 0, 1024);
    return reading;
}
```

---

## 5. Forward Declarations & 2-Pass Resolution

Functions can be called before their definition appears in source code. Pass 1 calculates entry IPs, and Pass 2 immediately resolves calls:

```cxc
// Forward declaration
step helper_b;

step helper_a {
    cout(65);
    helper_b(); // Resolved immediately in Pass 2
}

step helper_b {
    cout(66);
}
```

---

## 6. Control Structures

CxC supports structured control flow with strict block scoping:

### If / Else
```cxc
if (temperature > 100) {
    status = 2;
} else {
    if (temperature > 150) {
        status = 3;
    } else {
        status = 0;
    }
}
```

### While Loops & `break;`
```cxc
while (counter > 0) {
    counter--;
    if (counter == 5) {
        break;
    }
}
```

### Do ... While Loops
```cxc
do {
    sample = read_sensor();
} while (sample == 0);
```

### For Loops
```cxc
for (i = 0; i < 10; i++) {
    total = total + i;
}
```

### Repeat Loops
```cxc
repeat (5) {
    pulse_clock();
}
```

---

## 7. Direct Memory Addressing (`*b:`, `*w:`)

CxC operates directly against native memory without an operating system layer:
- **Byte Read**: `b:val = *b:$C000;`
- **Byte Write**: `*b:$C030 = 0;`
- **Word Read**: `w:vector = *w:$03F2;`
- **Word Write**: `*w:ptr = $0800;`

### Critical Safety Warnings
> [!WARNING]
> **Zero Page (`$00..$FF`)**: CxC requires only 3 16-bit word pairs (6 bytes total) in Zero Page for runtime operations (`zp_ptr`, `zp_scratch0`, and `zp_scratch1`). These locations are fully customizable per project or platform via the `@zp` source directive or the `-zp` CLI flag (e.g., `@zp $04` or `-zp $04,$1A,$FE`). Ensure your assigned 3 pairs do not conflict with hardware registers or system-reserved vectors on your target machine.
>
> **CPU Stack (`$0100..$01FF`)**: Direct writes to Page 1 overwrite return addresses pushed by `JSR` and stack pointers, which will corrupt execution flow and crash upon the next `RTS`.

---

## 8. Standard Library, Platforms & Selective Linker (`@library`, `@machine`, `@os`)

CxC provides a clean standard library and platform definition system in `lib/`:
- **`@library "math"`**: Integer math (`abs`, `min`, `max`, `clamp`, `sign`, `pow`, `sqrt`, `square`, `cube`).
- **`@library "memory"`**: Byte/word memory operations (`memcpy`, `memset`, `memcmp`, `memmove`).
- **`@library "strings"`**: String utilities (`strlen`, `strcmp`, `stricmp`, `strcpy`, `strcat`, `strncat`, `strfind`, `strsub`).

### Hardware ROM & Machine Target Resolution (`@machine`)
Hardware ROM definitions and platform vectors are decoupled from compiler internals and loaded cleanly via the shared library search path:
```cxc
@machine "apple2"; // Automatically searches lib/machines/apple2/rom, lib/apple2/rom, etc.
```
- Declares platform entry points and vectors (e.g., `cout`, `rdkey`, `prbyte`, `bell`).
- Supplies VM emulation shims when executing bare scripts via `--run` without a ROM binary.

### Operating System Target Resolution (`@os`)
OS interfaces (such as disk drivers or OS entry points) are resolved with machine-qualification to avoid cross-platform symbol collisions:
```cxc
@machine "apple2";
@os "dos33";       // Resolves lib/machines/apple2/dos33.cxc, lib/apple2/dos33.cxc, or lib/apple2-dos33.cxc
```

### Shared Library Search Order (`CXC_SHARED`)
Both `@library`, `@machine`, and `import` use `CXC_SHARED` (or the default fallback `./lib`):
1. Direct file path check.
2. Directories in the `CXC_SHARED` environment variable (delimited by `;` on Windows, `:` on POSIX).
3. Local `./lib/` fallback directory.

### Dead-Code Stripping
Functions in `@library` modules are only emitted if actively called or referenced via `a:func`. Uncalled library functions consume 0 bytes of RAM and 0 instructions.

```cxc
@library "math"

export step main {
    w:val = square(5);
    return val;
}
```

---

## 9. Native Target Applications (`apps/`) vs Host Streaming Tools (`tools/`)

CxC maintains a strict architectural separation between **Native 6502 Target Applications** (`apps/`) and **Host Streaming Pipeline Tools** (`tools/`):

### 9.1 Native Target Applications (`apps/`)
These standalone programs target retro 6502/65C02 machines or in-guest hypervisors (`cxcmachine`) with dedicated memory models:

| Application | File | Mode | Description |
| :--- | :--- | :--- | :--- |
| **`cxcmachine`** | `apps/cxcmachine.cxc` | Hypervisor VM | 14K Virtual Machine Hypervisor with dual 64K segments, 1KB low memory (ZP, stack, dual ring buffers), 50KB user RAM, 1KB MMIO, and 12KB ROM window. |
| **`cxcrom`** | `apps/cxcrom.cxc` | System ROM | 12KB System ROM with **CxCMon** (Wozmon-inspired monitor at `$FF00`) and standard 6502 hardware vectors. |
| **`cxc-c`** | `apps/cxc-c.cxc` | Small-C Compiler | Native Small-C compiler written in CxC, generating 65C02 machine code. |
| **`cxc-oc`** | `apps/cxc-oc.cxc` | Optimizing Small-C | Multi-pass optimizing Small-C compiler with Linear IR, constant folding, STZ, and INC/DEC. |
| **`cxc`** | `apps/cxc.cxc` | Compiler | Ultra-fast native compiler. Reads `srccode` (`$4000`), emits 65C02 machine code into `emitcode` (`$0800`). |
| **`cxco`** | `apps/cxco.cxc` | Optimizing Compiler | 2-pass compiler with in-place peephole optimizer (tail-call, redundant load/store, register transfer simplification). |
| **`cxci`** | `apps/cxci.cxc` | Interpreter | Dedicated diagnostic interpreter. Directly executes script text at `$4000` with zero compilation and zero bytecode emission. |
| **`6502disa`** | `apps/6502disa.cxc` | Disassembler | Standalone CLI and interactive monitor 6502/65C02 disassembler. |
| **`asm2cxc`** | `apps/asm2cxc.cxc` | HLA Lifter | Machine code decompiler lifting raw 6502 code to structured CxC statements. |
| **`tetris`** | `examples/tetris.cxc` | Game | Authentic 1984 text-mode Tetris homage with ANSI terminal rendering. |

### 9.2 Host Streaming Pipeline Tools (`tools/`)
Host tools execute inside the native CxC VM via `./cxc -q --run` and act as standard UNIX/Windows stream filters consuming standard input (`stdin`) and emitting directly to standard output (`stdout`):

| Tool | File | Function | Pipeline Syntax |
| :--- | :--- | :--- | :--- |
| **`disa`** | `tools/disa.cxc` | Stream Disassembler | `./cxc -q --run tools/disa.cxc < binary.bin > out.s` |
| **`lifter`** | `tools/lifter.cxc` | Stream HLA Lifter | `./cxc -q --run tools/lifter.cxc < binary.bin > out.cxc` |
| **`cxc-c`** | `tools/cxc-c.cxc` | Stream Small-C Compiler | `./cxc -q --run tools/cxc-c.cxc < source.c > binary.bin` |
| **`cxc`** | `tools/cxc.cxc` | Stream CxC Compiler | `./cxc -q --run tools/cxc.cxc < source.cxc > binary.bin` |

#### Pipeline Chaining Examples
You can chain tools directly across pipes without temporary intermediate files on Windows, macOS, and Linux:

```bash
# Stream Small-C source into compiler, then directly disassemble the output binary:
./cxc -q --run tools/cxc-c.cxc < program.c | ./cxc -q --run tools/disa.cxc

# Stream CxC source into native compiler, then lift back to HLA representation:
./cxc -q --run tools/cxc.cxc < program.cxc | ./cxc -q --run tools/lifter.cxc
```

---

## 10. CLI & Compiler Tooling

The native host compiler is invoked as `./cxc`:

| Flag | Purpose | Example |
| :--- | :--- | :--- |
| `--run` | Execute program in integrated native VM | `./cxc app.cxc --run` |
| `-q, --quiet` | Quiet mode (suppress register/packet heap dumps on pipe redirection) | `./cxc -q --run tools/disa.cxc < in.bin` |
| `-t, --target <cpu>` | Target CPU architecture (`6502` NMOS or `65c02` CMOS) | `./cxc app.cxc -t 65c02 -o app.bin` |
| `--format <fmt>` | Output format (`asm`, `bin`, or `cxb`) | `./cxc app.cxc --format cxb -o app.cxb` |
| `-o, --out <path>` | Set output file path (`.s`, `.bin`, `.cxb`) | `./cxc app.cxc -o app.cxb` |
| `--rom` | Emit ROM image with hardware vectors ($FFFA..$FFFF) | `./cxc app.cxc --rom -o app.cxb` |
| `--rom-size <sz>` | ROM image ceiling (`8k`, `12k`, `16k`) | `./cxc app.cxc --rom --rom-size 12k -o rom.cxb` |
| `--high-ram` | Emit High-RAM / Language Card variant ($D000) | `./cxc app.cxc --high-ram -o app.bin` |
| `--org <addr>` | Set code origin address (default: `0x0800`, `$0800`) | `./cxc app.cxc --org 0x2000 -o app.bin` |
| `--data <mode>` | Data placement policy (`end` default or `front`) | `./cxc app.cxc --data end -o app.bin` |
| `-zp <addr>` | Explicit 2-byte ZP scratch addresses | `./cxc app.cxc -zp $04,$1A` |
| `--symbols` | Display module symbol table and packet fields | `./cxc app.cxc --symbols` |
| `--disasm` | Disassemble intermediate bytecode | `./cxc app.cxc --disasm` |
| `--repl` | Launch interactive REPL session | `./cxc --repl` |

---

## 11. Progressive Example Walkthrough

Verified examples in `examples/`:
1. `01_basic.cxc`: Prefix variable declarations, assignments, and arithmetic.
2. `02_functions.cxc`: Internal functions and step execution.
3. `03_forward_decl.cxc`: Forward declarations resolved in 2-pass compilation.
4. `04_visibility.cxc`: Private internal helpers vs. exported steps.
5. `05_control_structures.cxc`: `while`, `do..while`, `for`, and `repeat` loops.
6. `06_local_helpers.cxc`: Module math operations.
7. `07_local_import.cxc`: Scoped module calls.
8. `13_operators_and_mmio.cxc`: Direct hardware MMIO and softswitches.
9. `14_cpu_registers.cxc`: Direct hardware CPU register access (`_A`, `_X`, `_Y`, `_AX`).
10. `test_library.cxc`: On-demand selective library linking via `@library`.
11. `test_stdlib.cxc`: Standard library test suite verification.
12. `tetris.cxc`: 1984 text-mode Tetris homage.
