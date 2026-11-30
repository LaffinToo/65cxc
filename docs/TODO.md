# CxC (Sexy) Constrained Systems Language — Roadmap & Architecture Specification

**Document Identifier:** CXC-STANDALONE-ROADMAP-v2.11.0  
**Target Platform:** MOS 6502 (NMOS) / MOS 65C02 (CMOS) / CxC Virtual Machine (`cxcm`)  
**Core Directive:** Self-contained, zero-dependency High-Level Assembler (HLA), optimizing compiler, and 14K virtual machine hypervisor.

---

## 🚀 Completed Flagship Milestones: v2.11.0 Standalone Flagship & 14K Virtual Machine

- [x] **1. Standalone Repository Independence**
  - [x] Initialized dedicated Git repository.
  - [x] Removed all legacy retirement notices and external dependencies.
  - [x] Updated documentation suite for standalone distribution.
  - [x] Clean standalone build scripts and 14-target automated test suite.

- [x] **2. Self-Describing CXB Container Format & Machine Profiles**
  - [x] Implement 16-byte CXB binary header specification:
    - `magic[4]`: `"CXB\0"`
    - `profile[4]`: Machine Profile ID (`"cxcm"` for 14K CxC Machine)
    - `load_addr`: 16-bit little-endian target RAM load address (e.g. `$0400` or `$D000`)
    - `exec_addr`: 16-bit little-endian execution entry point PC
    - `length`: 16-bit little-endian payload byte count
    - `flags`: 16-bit bitfield (0x0001 = AutoRun, 0x0002 = ROM/Write-Protected)
  - [x] Add `--format cxb` / `.cxb` emission to `cxc` compiler CLI.
  - [x] Validate machine profile during binary emission and container packaging.

- [x] **3. `cxcmachine.cxc` — 14K Virtual Machine Hypervisor**
  - [x] Dual 64K Segment Model:
    - Segment 0: Hypervisor execution space, instruction dispatch tables, decoded CPU state.
    - Segment 1: Emulated guest address space ($0000..$FFFF).
  - [x] 14K Architecture Memory Mapping:
    - `$0000..$00FF`: Guest Zero Page (256 B)
    - `$0100..$01FF`: Hardware Stack (256 B)
    - `$0200..$02FF`: Input Ring Buffer (256 B, page-aligned for zero-mask 8-bit wrap)
    - `$0300..$03FF`: Output Ring Buffer (256 B, page-aligned for zero-mask 8-bit wrap)
    - `$0400..$CBFF`: Contiguous User Application RAM (50 KB!)
    - `$CC00..$CFFF`: MMIO Device & Hypervisor Control Window (1 KB)
    - `$D000..$FFFF`: System ROM (12 KB)
  - [x] 1KB MMIO Trap Engine:
    - `$CC00..$CC0F`: Console UART (TX/RX data, `kbhit` status, echo control)
    - `$CC10..$CC1F`: Machine Control & Timer (clock ticks, cycle counter, exit/halt)
    - `$CC20..$CC3F`: Host Block I/O (guest buffer pointer, sector/block, read/write/status)
    - `$CC40..$CC5F`: Host Compiler / Diagnostic Execution
  - [x] Trap forwarding directly into native `cxc` VM host routines (`cout`, `cin`, file ops).

- [x] **4. `cxcrom.cxc` / `cxcrom.cxb` — 12KB System ROM**
  - [x] **CxCMon**: Minimalist monitor at `$FF00` (Wozmon-inspired 256-byte core for memory inspection, hex deposits, and execution jumping).
  - [x] Ring buffer driver routines for fast input/output.
  - [x] Standard 6502 vector table at `$FFFA..$FFFF` (NMI, Reset, IRQ/BRK).
  - [x] Auto-boot trampoline for `application.cxc` payloads.

- [x] **5. Flagship Application Suite**
  - [x] **`cxc-c.cxc`**: Native Small-C compiler written in pure CxC.
  - [x] **`cxc-oc.cxc`**: Multi-pass optimizing Small-C compiler with Linear IR, constant folding, STZ, and INC/DEC.
  - [x] **`cxc.cxc`**: In-guest self-hosting native compiler running in 50KB RAM.
  - [x] **`cxco.cxc`**: In-guest self-hosting optimizing compiler with resident peephole engine.
  - [x] **`cxci.cxc`**: Lightweight in-guest diagnostic script interpreter.
  - [x] **`6502disa.cxc`**: Standalone CLI and in-ROM 6502/65C02 disassembler.
  - [x] **`asm2cxc.cxc`**: Legacy 6502 assembly to modern structured CxC HLA decompiling transpiler.
  - [x] **`tetris.cxc`**: Authentic 1984 text-mode Tetris homage with `[]` tetrominoes and ANSI terminal rendering.

---

## 🏛️ Completed Foundation Milestones (v2.10.x)

- [x] **v2.10.1 & v2.10.0 Modernization Milestones (Completed)**
  - **Zero Virtual Registers (`r0..r15`)**: Completely eliminated legacy virtual registers. User code declares explicit size-prefixed variables (`b:var`, `w:var`, `d:var`) and utilizes CPU hardware registers (`_A`, `_X`, `_Y`, `_SP`, `_PC`) and composite pairs (`_AX`, `_XA`).
  - **Zero Global Evaluation RAM (`eval_base = 0`)**: Purged dummy global RAM allocations in `cxc_target_6502.c`; all temporary evaluation expressions use micro-leased Zero-Page scratchpad `$02..$05`.
  - **Loop `break;` Support**: Implemented `break;` across `while`, `do-while`, and `for` loops with automatic backpatching in `cxc_parser.c`.
  - **Standard Library Suite (`lib/`)**: Full module suite for integer math, memory blocks, CToolbox string operations, and Apple II hardware/OS interfaces (`rom.cxc`, `dos33.cxc`, `prodos.cxc`, `text.cxc`, `lores.cxc`, `speaker.cxc`).
  - **Self-Hosted In-Memory Suite (`apps/`)**:
    - `cxc.cxc`: Rapid in-memory compiler with 1-cycle hash keyword dispatch, branchless word emitter, and 192-byte RAM heap.
    - `cxco.cxc`: In-memory optimizing compiler with 192-byte RAM heap.
    - `cxci.cxc`: Direct in-memory diagnostic interpreter.
  - **Memory Map Specification**: Added `MEMORY_MAP.md` covering Apple II 64KB layout, MMIO softswitches, and safety boundaries.

- [x] **2-Pass Deterministic Compiler**
  - **Motivation:** Single-pass backpatching and fixup lists for forward-referenced functions and table data create complex fixup tables and edge cases. A deterministic 2-pass compilation model completely eliminates fixup lists without requiring an AST.
  - **Pass 1 (Symbol & Layout Resolution):** Scans the source, defines packet structures, assigns variable offsets, and calculates exact function entry IPs in `prog->symbols`. Forward references emit placeholder values and suppress undefined-symbol errors.
  - **Pass 2 (Direct Code & Table Generation):** Re-compiles from source with `prog->code_len = 0`. All symbol addresses, function entry points (`func_entry_ip`), and packet offsets resolve immediately upon lookup.
  - **Elimination of Fixups:** Complete removal of `fixups[]`, `table_fixups[]`, `add_fixup()`, and `apply_fixups()`.

- [x] **On-Demand Selective Library Linker (`@library`)**
  - Modular library inclusion via `@library "math"`.
  - Dead-code stripping ensures uncalled functions are omitted from output code.

- [x] **Address-Of Operator (`a:`)**
  - Uniform prefix operator `a:var` or `a:fn` returning packet offsets or function entry pointers.

---

## 🏛️ Resident Jump Table & Native Runtime Architecture

- [x] **1. Unified Vector Table Interface (`$0A00 - $0AFF`)**
  - **Purpose:** Provide a stable API vector jump table between resident compilers, guest programs, and hypervisor routines.
  - **Vectors:**
    - `0x0A00` (`sys_reset`): Hard reset vector
    - `0x0A03` (`sys_peek`): Dynamic memory read
    - `0x0A06` (`sys_poke`): Dynamic memory write
    - `0x0A09` (`vm_run_ip`): Execute compiled bytecode
    - `0x0A0C` (`vm_exec_op`): Single-step instruction execution
    - `0x0A0F` (`cxc_opt_step`): Execute in-place peephole optimization pass
    - `0x0A12` (`cxc_dump_bin`): Binary memory dump

---

## 🖥️ Workstation Tooling & CLI

- [x] **Workstation CLI (`./cxc`)**
  - Fast standalone compiler and runner for Linux, macOS, and Windows.
  - Interactive REPL (`--repl`).
  - Intermediate representation disassembler (`--disasm`).
  - Symbol table and packet layout inspector (`--symbols`).
  - Target output: Assembly (`.s`), flat binary (`.bin`), and CXB container (`.cxb`).
  - ROM image packaging (`--rom`, `--rom-size 12k`).
  - Zero-page scratch configuration (`-zp $04,$1A`).

---

## 🚫 Architectural Decisions & Non-Goals

- **Self-Contained Lexer Tables:**
  - Keyword lookup and delimiter tables are kept directly in C tables. Build is 100% self-contained standard C99.
- **No Abstract Syntax Trees (AST):**
  - Direct 2-pass deterministic compilation without AST node allocation overhead.
- **Zero Global Evaluation RAM:**
  - Temporaries micro-lease Zero-Page scratchpad bytes ($02..$05); no persistent heap space allocated.
