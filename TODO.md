# CxC (Sexy) Constrained Systems Language — Roadmap & Architecture Specification

**Document Identifier:** CXC-STANDALONE-ROADMAP-v2.11.10  
**Target Platform:** MOS 6502 (NMOS) / W65C02S (CMOS) / CxC Virtual Machine (`cxcm`)  
**Core Directive:** Self-contained, zero-dependency High-Level Assembler (HLA), optimizing compiler, and W65C02S headless virtual machine emulator.

---

## 🚀 Completed Flagship Milestones: v2.11.10 Optimizer Shift-Count Fix & Bit-Tagged `cxc-c`

- [x] **1. Host Optimizer Strength-Reduction Fix (`src/cxc_optimizer.c`)**
  - [x] Fixed `* 2`, `* 4`, and `/ 2` strength reduction to rewrite `LOAD_IMM` to shift count `1` / `2` (`OP_SHL` / `OP_SHR`) instead of setting `OP_NOP` + `r_src = 0` (which shifted by register `t0`).
- [x] **2. Bit-Tagged & Chunked `cxc-c` Refinements (`apps/cxc-c.cxc`, `apps/cxc-c.tpl.cxc`, `docs/CXC_C_MANUAL.md`)**
  - [x] Consolidated `apps/cxc-c.cxc` emitters into bit-tagged `tpl_code[174]` + `emit_tpl`, and fixed `emit_op` high-byte handling for 8-bit `char` operands to honor `op_id` (`LDA`/`ADC`/`SBC`/`CMP`/`EOR #0`).
  - [x] Added chunked-template variant `apps/cxc-c.tpl.cxc` and updated `docs/CXC_C_MANUAL.md`.

---

## 🚀 Completed Flagship Milestones: v2.11.9 Host Optimizer Fusions, Multi-Bit Shifts & ZP-Free `cxc-c`

- [x] **1. Host IR Optimizer & 6502 Backend Fusions (`src/cxc_optimizer.c`, `src/cxc_target_6502.c`)**
  - [x] Eliminated identity ops (`& 65535`, `| 0`, `^ 0`, `<< 0`, `>> 0`) and dead `(& 255)` before 8-bit `OP_STORE_FIELD`.
  - [x] Added `var = src +/- imm`, `u8_var <op> imm8`, direct `dst = src` var copy, immediate ALU/shift/compare fusions, multi-bit `SHL`/`SHR` emission, and $O(1)$ branch-target caching.
- [x] **2. ZP-Free `cxc-c` Replacement (`apps/cxc-c.cxc`, `docs/CXC_C_MANUAL.md`)**
  - [x] Replaced `apps/cxc-c.cxc` and rebuilt `apps/cxc-c.cxb` with table-driven 2-pass `HIMEM`/`LOMEM` `CxC_C` (downward `(zp_sp),Y` stack frames, arbitrary params, recursion, `char`/`int` widths, `//` comments, `if`/`else`, `while`, `struct`, `_main -> main()`, no demo, under 16 KB ROM budget).

---

## 🚀 Completed Flagship Milestones: v2.11.8 Large-Script Capacity, Symbolic Jump Tables & ZP Fixes

- [x] **1. Symbolic Jump Tables & Indirect Dispatch (`OP_CALL_IND`, `CXC_TBL_FUNC_TAG`, `rts_tramp`)**
  - [x] Tagged `a:step_name` entries in `table:w` initializers (`parse_table_elements` & `apply_table_fixups_for_func`) with `CXC_TBL_FUNC_TAG`.
  - [x] Emitted `OP_LOAD_IMM (r_src=1)` for scalar `a:fn` and lowered indexed (`OP_VEC[idx]();`) and scalar (`fp();`) calls via `OP_CALL_IND` and 6502 `rts_tramp`.
- [x] **2. Expanded Compiler Capacity & Parser Parameter Retention**
  - [x] Raised `CXC_MAX_PACKET_FIELDS` (`256`), `CXC_MAX_SYMBOLS` (`1024`), and `CXC_MAX_CODE_SIZE` (`16384`) with explicit overflow diagnostics.
  - [x] Preserved implicit globals created inside parameterized `step` bodies across `parse_function` cleanup.
- [x] **3. 6502 Zero-Page & Optimizer Hardening**
  - [x] Stopped promoting `0x10000` (`zp_t0`/`zp_t1`) operands to 3-byte ABS and fixed `ir_cmp_eq`/`ir_cmp_ne` ZP branch offsets (`0x0C -> 0x0A`).
  - [x] Guarded `OP_LOAD_IMM (r_src==1)` and `CXC_TBL_FUNC_TAG` in optimizer DCE and NOP compaction.

---

## 🚀 Completed Flagship Milestones: v2.11.5 Multi-Line String Literal Support & Scanner Hardening

- [x] **1. Multi-Line String Literal Scanner Fix**
  - [x] Removed line-bound check (`peek(lexer) != '\n'`) in string scanner to allow multi-line strings.
  - [x] Maintained exact line and column diagnostic tracking through `advance()`.
  - [x] Ensured standard C99 compatibility and zero-dependency footprint.
- [x] **2. Assembly String Emission Safety**
  - [x] Implemented `emit_asm_string_constant` to emit raw byte sequences (`.byte $XX, ...`) for strings with newlines or non-printable characters.
- [x] **3. Regression Test Suite Expansion**
  - [x] Added Test 20 (`examples/test_multiline_string.cxc`) verifying multi-line string VM execution and target assembly/binary emission. All 20 tests pass cleanly.

---

## 🚀 Completed Flagship Milestones: v2.11.4 CxC v2 Surface Freeze, Signed Backports & Table Fixups

- [x] **1. CxC v2 Surface Freeze & Legacy Cleanup**
  - [x] Completely purged legacy v1 keywords: `let`, `var`, `table8`, `table16`, `setcpu`, `.setcpu`.
  - [x] Removed postfix field typing syntax in `packet` definitions (`field:b`, `field:w`); strictly standardized on prefix typing (`b:`, `w:`, `sb:`, `sw:`, `table:b`, `table:w`).
- [x] **2. Signed Type & Pointer Backports**
  - [x] Added signed byte (`sb:`) and signed word (`sw:`) scalar variables and packet fields.
  - [x] Added signed direct memory dereferencing (`*sb:` with 16-bit sign extension and `*sw:`).
  - [x] Integrated sign tracking across expressions, pointer operations, and variable loads.
- [x] **3. Type-Driven Signed Comparison Lowering**
  - [x] Automatically promote `<` and `<=` to `OP_CMP_LTS` and `OP_CMP_LES` when either operand is signed.
  - [x] Synthesize signed `>` and `>=` via logical NOT (`!`) without clobbering CPU registers.
  - [x] Lower signed comparisons to MOS 6502 $N \oplus V$ signed overflow branching (`SBC` + `BVC` + `EOR #$80` + `BMI`/`BPL`).
- [x] **4. Table Forward-Reference Fixups**
  - [x] Added `TableFwdFixup` tracking and two-pass fixup resolution (`apply_table_fixups_for_func`) for functions declared later in source.
- [x] **5. Standalone Regression Test Suite**
  - [x] Added Test 19 (`examples/test_signed.cxc`) covering signed byte/word comparisons, pointer dereferences, and sign extensions to `make test`. All 19 tests pass cleanly.

---

## 🚀 Completed Flagship Milestones: v2.11.1 W65C02S Headless Architecture & Shared Library Linker

- [x] **1. W65C02S Headless Virtual Machine Architecture (`apps/cxcmachine.cxc`)**
  - [x] Replaced legacy `$C000..$CFFF` MMIO window with a clean W65C02S memory map:
    - `$0000..$00FF`: Zero Page (256 B)
      - `$0002..$0007`: CxC Interpreter register pairs (`zp_ptr`, `zp_t0`, `zp_t1`)
      - `$0010..$0016`: 7-Byte MMIO Control Block (I/O Subsystem DMA interface)
    - `$0100..$01FF`: Hardware Stack (256 B)
    - `$0200..$CFFF`: Contiguous User Application RAM (51.5 KiB)
    - `$D000..$FFFF`: 12 KiB System ROM ($D000 shell/monitor entry, $FFFA..$FFFF hardware vectors)
  - [x] Private Subsystem Ring Buffers:
    - Dedicated 512-byte Rx and Tx ring buffers owned and advanced solely by the I/O engine.
  - [x] 7-Byte Zero-Page MMIO Control Block Contract:
    - `$0010` (`IO_DIR`): Direction (0 = READ [Rx -> RAM], 1 = WRITE [RAM -> Tx])
    - `$0011` (`IO_SRC`): 16-bit little-endian source address in user RAM ($0200..$CFFF)
    - `$0013` (`IO_LEN`): 16-bit little-endian transfer length (1..512 bytes)
    - `$0015` (`IO_CMD`): Command byte (1=PEEK, 2=CONSUME, 3=STAGE, 4=COMMIT, 5=HALT) — writing triggers atomic transfer engine!
    - `$0016` (`IO_STATUS`): Result status (0=OK, 1=BUSY, 2=INVALID_LEN, 3=SRC_RANGE, 4=DST_RANGE, 5=ADDR_WRAP, 6=BUFFER_ERR)
  - [x] Atomic Transfer Validation:
    - Pre-validates length, source address range, 16-bit overflow wrap, ROM write-protection boundary, and buffer capacity before moving any bytes or pointers.

- [x] **2. Decoupled Machine Profiles & Modular Shared Resolution**
  - [x] Removed hardcoded Apple II ROM routine addresses (`$FDED`, `$FD8E`, `$FDDA`, etc.) and hardcoded system vector lookups from compiler core.
  - [x] Decoupled `@machine "<id>"` directive to dynamically discover machine ROM wrappers via `resolve_shared_path()` (`lib/machines/<machine>/rom.cxc`, `lib/<machine>/rom.cxc`, etc.).
  - [x] Decoupled `@os "<id>"` directive to load machine-qualified OS support libraries (e.g. `lib/machines/<machine>/<os>.cxc` or `lib/apple/sys/<os>.cxc`).
  - [x] Added `lib/machines/cxcm/rom.cxc` for clean W65C02S headless I/O routines (`putc`, `getc`, `puts`).

- [x] **3. Compiler Core Simplification & Zero-Dependency Cleanup**
  - [x] Removed `cxc_config` subsystem and all external configuration dependencies.
  - [x] Unified library and include search paths into single zero-dependency `resolve_shared_path()` with cross-platform forward-slash normalization.
  - [x] Deduplicated function calls and built-ins (`print`, `println`, scoped calls) into `parse_func_call_tail()`.
  - [x] Deduplicated struct/packet member offset resolution across scalars and arrays into `resolve_packet_member()`.
  - [x] Fixed two-pass forward declaration function entry IP resolution in `src/cxc_parser.c`.

- [x] **4. Headless System ROM (`apps/cxcrom.cxc`)**
  - [x] Ported 12KB System ROM from legacy `$CC00` UART writes to the new 7-byte ZP MMIO control block.
  - [x] Full headless interactive monitor/shell for memory inspection and execution dispatch.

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
