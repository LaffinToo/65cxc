# CxC (Sexy) Changelog

All notable changes to the CxC High-Level Assembler (HLA), optimizing compiler, and 6502/65C02 execution engine are documented here.

## [2.11.10] - 2026-12-14
### Fixed
- **Strict C99 Desktop Linux (`glibc`) Portability**:
  - Added `-D_DEFAULT_SOURCE` and `$(EXTRA_CFLAGS)` passthrough to `CFLAGS` in `Makefile` so POSIX/BSD prototypes (`strcasecmp`, `strdup`, `strtok_r`, `fileno`, `usleep`) remain visible under `-std=c99` on desktop Linux distributions.
  - Added `#include <strings.h>` (guarded by `#ifndef _MSC_VER`) in `src/main.c` and `src/cxc_api.c`.
  - Replaced `useconds_t` cast with `unsigned int` in `src/cxc_vm.c` for strict C99 compatibility.
  
## [2.11.9] - 2026-12-08
### Added & Optimized
- **Host IR Optimizer (`src/cxc_optimizer.c`)**:
  - Added identity no-op elimination (`& 65535`, `| 0`, `^ 0`, `<< 0`, `>> 0`) in `cxc_opt_pass_algebraic_simplification`.
  - Added redundant `(& 255)` elimination immediately feeding an 8-bit `OP_STORE_FIELD` (`r_src == 1`) in `cxc_opt_pass_redundant_load_store`.
- **6502 Backend Multi-Instruction Fusions (`src/cxc_target_6502.c`)**:
  - Added 4-instruction `var = src +/- imm` fusion (`is_var_addsub_imm_store_seq`), 3-instruction `u8_var <op> imm8` fusion (`is_u8_cmp_imm_seq`), 2-instruction direct `dst = src` var copy (`OP_LOAD_FIELD -> OP_STORE_FIELD`), and 2-instruction immediate ALU/shift/compare fusion (`is_imm_op_seq`).
  - Added $O(1)$ branch-target cache (`is_branch_target_6502` / `invalidate_branch_target_cache`) for linear-time fusion checks.

### Changed
- **ZP-Free `cxc-c` Replacement (`apps/cxc-c.cxc`, `apps/cxc-c.cxb`, `docs/CXC_C_MANUAL.md`)**:
  - Replaced `apps/cxc-c.cxc` with table-driven 2-pass `HIMEM`/`LOMEM` downward-stack Small-C compiler (`module CxC_C`, configurable `zp_lomem`/`zp_sp`/`zp_himem`/`default_himem`/`cout_addr`, `_main` startup init, scoped Pass-1 `arg_size` & `local_size` enabling arbitrary params & full recursion via `(zp_sp),Y`, `char` 8-bit / `int` 16-bit type promotion, `//` comments, `if`/`else`, `while`, `struct`, `++`/`--`, `==`/`!=`/`<`/`<=`/`>`/`>=`, no built-in demo). Fits under the 16 KB ROM ceiling.

### Fixed
- **Multi-Bit 6502 Immediate Shifts (`src/cxc_target_6502.c`)**: Fixed `OP_SHR`/`OP_SHL` in `is_imm_op_seq` (`>> 8` -> `LDA t_hi; STA t_lo; STZ t_hi`, `1..3` unrolled, `4..7` `LDX #n` loop) instead of single-bit shifts.

## [2.11.8] - 2026-12-07
### Added
- **Symbolic Jump Tables & Indirect Dispatch (`OP_CALL_IND`, `CXC_TBL_FUNC_TAG`, `rts_tramp`)**:
  - Tagged `a:step_name` entries in `table:w` initializers (`parse_table_elements` and `apply_table_fixups_for_func`) with `CXC_TBL_FUNC_TAG`.
  - Marked scalar `a:fn` loads (`OP_LOAD_IMM` with `r_src = 1`) and resolved both indexed (`OP_VEC[idx]();`) and scalar (`fp();`) indirect calls via `OP_CALL_IND` in VM and 6502 backend (`zp_ptr` + 15-byte `rts_tramp` trampoline).
- **Large-Script Host Tooling (`v2.11.7` Sync)**: Added `apps/cxcbasic.cxc`, `lib/termio.cxc`, `docs/HOST_TOOLS.md`, and updated `examples/tetris.cxc`.

### Changed
- **Expanded Compiler Limits (`include/cxc.h`, `include/cxc_packet.h`, `include/cxc_symbols.h`)**: Raised `CXC_MAX_PACKET_FIELDS` (`32 -> 256`), `CXC_MAX_SYMBOLS` (`256 -> 1024`), and `CXC_MAX_CODE_SIZE` (`4096 -> 16384`) with explicit overflow diagnostics.
- **Parser Parameter Retention (`src/cxc_parser.c`)**: Preserved implicit globals created inside parameterized `step` bodies across parameter scope cleanup.

### Fixed
- **6502 Zero-Page & Overflow Fixes (`src/cxc_target_6502.c`)**:
  - Stopped promoting `0x10000` (`zp_t0`/`zp_t1`) operands to 3-byte ABS addressing and updated `ir_cmp_eq` / `ir_cmp_ne` relative branch offsets (`0x0C -> 0x0A`).
  - Added 32-bit `cur_addr` and 64 KB `bin[]` capacity guard (`emit.cap`, `emit.overflow`).
- **Optimizer Indirect Target Safety (`src/cxc_optimizer.c`)**: Guarded `OP_LOAD_IMM (r_src==1)` from constant folding, seeded DCE reachability from `CXC_TBL_FUNC_TAG` / `OP_LOAD_IMM (r_src==1)` / `is_referenced`, and remapped indirect targets in `cxc_opt_pass_compact_nops`.

## [2.11.5] - 2026-11-15
### Fixed
- **Multi-Line String Literal Scanner Defect**: Resolved string scanner defect inherited from line-scripting ancestry where the lexer aborted upon reaching raw physical newlines (`peek(lexer) != '\n'`). The lexer now scans across newlines until the closing quote while maintaining exact line and column tracking via `advance()`.
- **6502 Assembly Multi-Line String Constant Emission**: Added `emit_asm_string_constant` helper emitting safe `.byte` directives for strings with newlines and control characters, preventing broken `.asciiz` multi-line assembly generation.

### Added
- **Multi-Line String Literal Regression Test**: Added `examples/test_multiline_string.cxc` covering multi-line string literals in print statements, table declarations, VM execution, assembly generation, and binary emission (Test 20 in test suite).

## [2.11.4] - 2026-11-14
### Added
- **Signed Types and Memory Dereferences**: Added `sb:` (signed byte), `sw:` (signed word), `*sb:` (signed byte memory dereference with 16-bit sign extension), and `*sw:` (signed word memory dereference).
- **Type-Driven Signed Relational Comparisons**: Automatic promotion of standard comparison operators (`<`, `<=`, `>`, `>=`) to signed IR instructions (`OP_CMP_LTS`, `OP_CMP_LES`) whenever operands are signed, with backend lowering to 6502 $N \oplus V$ signed overflow branch sequences (`SBC` + `BVC` + `EOR #$80` + `BMI`/`BPL`).
- **Table Forward-Reference Fixups**: Added `TableFwdFixup` tracking and two-pass forward fixups (`apply_table_fixups_for_func`) allowing `table:w` entries referencing functions defined later in the source to resolve cleanly.
- **Dedicated Signed Regression Test**: Added `examples/test_signed.cxc` covering signed byte/word comparisons, pointer dereferences, and sign extensions to the standard test suite.

### Changed & Refactored
- **v2 Surface Freeze & Legacy Cleanup**: Completely purged legacy v1 keywords (`let`, `var`, `table8`, `table16`, `setcpu`, `.setcpu`), dropping dead grammar paths and enforcing uniform prefix typing (`b:`, `w:`, `sb:`, `sw:`, `table:b`, `table:w`).
- **Two-Pass Parameter vs Global Variable Decoupling**: Added `is_param` tracking to symbol table to cleanly preserve global packet fields and type metadata across two-pass compilation while keeping parameter scopes isolated.
- **Zero-Initialization Safety**: Guaranteed zero-initialization of `CxCParser` and per-pass reset of table fixup counters, preventing uninitialized memory reads during forward fixup application.

## [2.11.1] - 2026-11-06
### Added
- **Dynamic `@machine` and `@os` Directives**: Support for auto-resolving machine ROM and OS vectors from shared libraries (`lib/machines/<machine>/rom.cxc`, `lib/<machine>/rom.cxc`, `lib/<machine>/<os>.cxc`).
- **Machine-Qualified OS Resolution**: Prevents cross-platform namespace and routine collisions (e.g., loading `dos33` when targeting `c64`).

### Changed & Refactored
- **Compiler Core Simplicity**: Completely purged hardcoded hardware ROM addresses (`cout`, `rdkey`, `bell`, etc.) from C compiler sources (`cxc_parser.c`, `cxc_target_6502.c`). All target ROM entry points now cleanly reside in user scripts or standard library files.
- **Unified Shared Library Path Engine (`resolve_shared_path`)**: Removed redundant legacy `resolve_library_path` and `safe_copy_path`. Unified `@library`, `@machine`, `@os`, and `import` path discovery through `CXC_SHARED` with a `./lib` fallback.
- **Parser Redundancy Reduction**:
  - Unified member dot resolution (`resolve_packet_member`) across scalars, arrays, and swap operations.
  - Unified function, built-in (`print`/`println`), and scoped call dispatch (`parse_func_call_tail`) across expressions and statements.
- **Zero-Config Architecture**: Removed legacy `CxConfig` dependency, config lookups, and configuration manifest parsing from the compiler executable.

## [2.11.0] - 2026-11-04
### Added
- **Host Streaming Pipeline Architecture (`tools/`)**:
  - Clear architectural separation between Native 6502 Target Applications (`apps/`) and Host Streaming Tools (`tools/`).
  - Added `tools/disa.cxc`: Host streaming disassembler reading binary machine code from stdin and emitting cycle-timed disassembly to stdout.
  - Added `tools/lifter.cxc`: Host streaming HLA lifter decompiling raw 6502 binary streams into structured CxC modules on stdout.
  - Added `tools/cxc-c.cxc`: Host streaming Small-C compiler translating C source code from stdin into raw 65C02 machine code on stdout.
  - Added `tools/cxc.cxc`: Host streaming self-hosted CxC compiler compiling CxC source code from stdin directly into 65C02 machine code on stdout.
  - Native VM standard I/O streaming support in `src/cxc_vm.c` with accurate non-blocking EOF detection using `_isatty(_fileno(stdin))` and `ungetc` lookahead on Windows, macOS, and Linux.
  - Added `-q` / `--quiet` CLI flag and automatic suppression of variable heap dumps when stdout is redirected to pipes or files.
  - Pipeline chaining support allowing multiple tools to be composed via shell pipes (`cxc -q --run tools/cxc-c.cxc < input.c | cxc -q --run tools/disa.cxc`).
- **Self-Describing CXB Container Format**:
  - Implemented 16-byte CXB binary container header specification (`magic: "CXB\0"`, `profile: "cxcm"`, `load_addr`, `exec_addr`, `length`, `flags`).
  - Added `--format cxb` and `-o file.cxb` CLI output support to compiler backend.
- **14K Virtual Machine Hypervisor (`apps/cxcmachine.cxc`)**:
  - Dual 64K segment execution model separating host hypervisor state and emulated 64KB guest space.
  - Complete 14K memory architecture: 1KB low memory system page (Zero Page, Stack, page-aligned 256-byte input/output ring buffers), 50KB unbroken user RAM ($0400..$CBFF), 1KB MMIO device window ($CC00..$CFFF), and 12KB ROM window ($D000..$FFFF).
  - 1KB MMIO trap engine routing guest console UART ($CC00..$CC0F), machine control & timers ($CC10..$CC1F), and block I/O into native host VM handlers.
- **12KB System ROM with CxCMon (`apps/cxcrom.cxc`, `apps/cxcrom.cxb`)**:
  - Wozmon-inspired minimalist monitor at `$FF00` for interactive memory examination, hex deposits, and execution jumping.
  - Standard 6502 hardware vector table at `$FFFA..$FFFF`.
  - ROM image packaging support via `--rom` and `--rom-size <8k|12k|16k>`.
- **Authentic 1984 Pajitnov Tetris (`examples/tetris.cxc`)**:
  - Text-mode 1984 homage featuring authentic `<!` and `!>` boundaries, `[]` tetrominoes, and ANSI terminal rendering.
- **Cycle-Timed 6502/65C02 Disassembler (`apps/6502disa.cxc`)**:
  - Full addressing mode decoding, cycle-accurate instruction analysis, and interactive/standalone disassembly.
- **6502 to CxC HLA Lifter (`apps/asm2cxc.cxc`)**:
  - Transpiles raw 6502 machine code into structured CxC HLA loops, conditionals, and variables.
- **Small-C Compiler Suite (`apps/cxc-c.cxc` & `apps/cxc-oc.cxc`)**:
  - Modernized `cxc-c.cxc`: Native Small-C compiler written in pure CxC.
  - Modernized `cxc-oc.cxc`: Multi-pass optimizing Small-C compiler featuring Linear IR, compile-time constant folding, 65C02 `STZ` zero-stores, and direct in-place `INC`/`DEC` instructions.
- **String Table Expansion**:
  - Expanded `CXC_MAX_STRINGS` from 64 to 256 in `include/cxc_parser.h` to support complex decompilers and formatters.
- **Comprehensive 14-Target Verification Suite**:
  - Expanded `Makefile` to automate execution and verification across all 14 compiler targets, applications, and containers.

## [2.10.1] - 2026-10-28
### Changed
- **Self-Hosted Compiler Performance & Memory Optimization (`apps/cxc.cxc` & `apps/cxco.cxc`)**:
  - **Direct 1-Cycle Keyword Dispatch**: Eliminated 9-iteration array lookup loops by tracking initial identifier character `first_ch` and evaluating only the specific candidate keyword hash.
  - **Direct Punctuation Dispatch**: Eliminated the 12-iteration `op_chars`/`op_tokens` scanning loop for common delimiters (`;`, `(`, `)`, `{`, `}`, `,`, `:`, `*`), switching to direct immediate comparisons.
  - **Purged 42 Bytes of Table RAM**: Removed `op_chars`, `op_tokens`, and `kw_hashes` tables from `CompilerState`, dropping resident RAM heap footprint from 234 bytes to **192 bytes**.
  - **Branchless Word Emitter**: Inlined `emit_w` 16-bit word stores to eliminate double subroutine call overhead on every emitted address and operand.
  - **Reverse Symbol Table Scanning**: Modified `find_or_add_sym` to scan backwards from `sym_count`, resolving recently declared symbols in minimal cycles.
  - **Fast Whitespace Skipping**: Streamlined `skip_ws` to `cur_ch <= 32 && cur_ch != 0`.
- **Global Evaluation Scratch Heap Purge (`src/cxc_target_6502.c`)**:
  - Eliminated global `eval_base` BSS RAM reservation (`get_eval_frame_size()` now returns 0).
  - Micro-leased Zero-Page scratchpad (`$02..$05`) for transient evaluation temporaries, reducing binary RAM heap size to exact user variables only.

## [2.10.0] - 2026-10-27
### Added
- **Native In-Memory Diagnostic Interpreter (`apps/cxci.cxc`)**:
  - Direct token-by-token script execution engine in resident memory.
  - Zero compilation overhead, full call-stack unwinding, variable state inspection, and loop execution.
- **Memory Architecture Documentation (`docs/MEMORY_MAP.md`)**:
  - Published comprehensive 64KB Apple II address space map and hardware MMIO register guide (`$C000 - $C0FF`).
  - Documented critical memory safety warnings for sensitive system areas (CPU stack `$0100..$01FF` and system vectors).
### Changed
- **Self-Hosted Compiler Modernization (`apps/cxc.cxc` & `apps/cxco.cxc`)**:
  - Updated to modern uniform prefix notation (`b:var`, `w:var`, `*b:addr`, `*w:addr`).
  - Standardized on pure in-memory compilation (`srccode` -> `emitcode`) with zero file I/O and zero library/import overhead.
  - Added support for `break;` statements and unrestricted direct memory access.

## [2.9.0] - 2026-10-27
### Added
- **Full CxC Standard Library Suite (`lib/`)**:
  - `lib/math.cxc`: Complete integer arithmetic (`abs`, `min`, `max`, `clamp`, `sign`, `pow`, `sqrt`, `square`, `cube`).
  - `lib/memory.cxc`: Sized memory operations (`memcpy`, `memset`, `memcmp`, `memmove`) using prefix memory access.
  - `lib/strings.cxc`: Null-terminated string manipulation (`strlen`, `strcmp`, `stricmp`, `strcpy`, `strcat`, `strncat`, `strfind`, `strsub`, `strinsert`, `strreplace`, `strltrim`, `strrtrim`, `strlrtrim`) referencing CToolbox conventions with zero dynamic allocation.
  - `lib/apple/sys/`: Verified Apple II ROM and OS interfaces (`rom.cxc`, `dos33.cxc`, `prodos.cxc`).
  - `lib/apple/av/`: Audio and video interfaces (`speaker.cxc`, `text.cxc`, `lores.cxc`).
- **Loop `break` Statement**:
  - Added full support for `break;` across `while`, `do-while`, and `for` loops with automatic backpatching.
### Changed
- **Total Elimination of Virtual Registers (`r0..r15`)**:
  - Purged virtual registers from lexer, parser, grammar, and disassembler.
  - Standardized all variable and packet declarations on clean prefix size specifiers (`b:`, `w:`, `d:`).
  - Standardized C-style statement syntax with semicolons `;`.

## [2.8.1] - 2026-10-27
### Changed
- **Standardized `@library "name"` Syntax**:
  - Unified library linking syntax strictly to `@library "name"`, eliminating ambiguity.
- **Documentation Alignment & Virtual Register Cleanup**:
  - Updated `README.md`, `USER_MANUAL.md`, `TECHNICAL_MANUAL.md`, `STDLIB_SPEC.md`, `TODO.md`, and `BUGS.md` to remove retired `r0..r15` virtual register references in favor of hardware CPU registers (`_A`, `_X`, `_Y`, `_SP`, `_PC`), deterministic 2-pass compilation, `a:` address-of prefix, and retro hex `$XXXX` notation.

## [2.8.0] - 2026-10-27
### Added
- **Deterministic 2-Pass Compiler**:
  - Completely eliminated all fixup tables, table patch arrays, and forward-reference fixup lists.
  - Pass 1 computes all packet layouts, variable offsets, and exact function entry IPs in `prog->symbols`.
  - Pass 2 directly emits code and resolves table entries with immediate symbol resolution.
- **On-Demand Selective Library Linker (`@library <name>`)**:
  - Added on-demand modular library linking via `@library <name>`, `@library "name"`, and `#library`.
  - Only routines that are actually called or referenced via `a:func` are linked into the executable stream. Uncalled library functions consume 0 bytes of RAM and 0 instructions.
- **`a:` Address-Of Prefix**:
  - Language-consistent address-of operator alongside `b:`, `w:`, and `d:`.
  - Resolves variable packet offsets (`a:var`) and function entry IPs (`a:fn`).
  - Rejects CPU registers (`_A`, `_X`, `_Y`, `_SP`, `_PC`) with explicit compile error.
- **Retro Hex Notation (`$XXXX`) & Structured Table Vector Records**:
  - Direct 6502-style hex literals in lexer (`$FDED`).
  - Bracketed record initializers `{ "cout", $FDED, a:cout }` inside table declarations.
### Changed
- **Virtual Register Removal**:
  - Fully removed virtual registers `r0..r15`, replacing them with pre-defined variables `_A`, `_X`, `_Y`, `_SP`, `_PC` marked as `CPUREG | PREDEFINED`.

## [2.7.0] - 2026-10-25
### Added
- **6502 (NMOS) and 65C02 (CMOS) Targets via HLA Compiler Directives & Conditionals**:
  - Directives: `@cpu '6502'`, `@cpu '65c02'`, `setcpu 6502;`, `.setcpu "6502"`, and `@machine '<name>'` with zero `#pragma` overhead.
  - Conditionals: `@ifcpu`, `@ifncpu`, `@ifmachine`, `@ifnmachine`, `@else`, `@ifend`, and `@endif` with nested block skipping.
  - CLI Flags: `--cpu <6502|65c02>` and `--machine <name>`.
  - NMOS 6502 Parity: CMOS `STZ` is replaced with `LDA #$00; STA`, indirect `(zp_ptr)` with `LDY #0; LDA (zp_ptr), Y`, `BRA` with zero-delta conditional branch equivalents, and stack pushes/pulls with Zero-Page scratch register usage.
- **Native Swap Operator (`<=>`)**:
  - Full single-pass support for `a <=> b;` across CPU registers (`_A <=> _X`), CPU register <=> variable (`_A <=> var`), variable <=> variable (`var1 <=> var2`), and memory pointers (`*b:p1 <=> *b:p2`).
- **Creation of Tables with Packets & Flat Auto-Offset Dot Syntax**:
  - Packet layout definitions: `packet Layout { b:member, w:member }` defining struct member offsets and strides.
  - ROM structured tables: `table Layout name[N] = [ ... ]` stored sequentially in ROM space.
  - RAM structured arrays: `packet Layout name[N];` allocated inside the resident packet frame.
  - Zero-AST Dot Access: `name[i].field` and `name.field` compile directly into flat Base + Auto-Offset element loads and stores.

## [2.6.0] - 2026-10-25
### Added
- **Unencumbered `packet` Auto-Sequential Offset Allocation**:
  - `packet Name { ... }` fields auto-compute contiguous byte offsets (`offset += elem_sz * count`) without requiring explicit manual offset coordinates.
- **Direct ROM Table Indexing & Table Bloat Elimination**:
  - Constant initialized tables (`table:b`, `table:w`) are indexed directly from code/ROM space with zero RAM duplication.
- **3-Pass Fixed-Point Self-Hosting Verification Pipeline**:
  - Added VM native binary emission hook (`CXC_DUMP_BIN`) to export compiled machine code from memory.
  - Verified 3-Pass bootstrap fixed-point parity: self-hosted compilers compiled themselves in VM, producing bit-for-bit identical binaries.

## [2.5.0] - 2026-10-23
### Added
- **Optimizing Native 65C02 Compiler (`cxco.cxc`)**:
  - Implemented the self-hosted optimizing native compiler with multi-pass in-place machine code peephole optimization.
- **Self-Hosted Native 65C02 Compiler (`cxc.cxc`)**:
  - Implemented the self-hosted CxC base compiler in pure size-prefixed CxC (`*b:`, `*w:`), CPU registers (`_A`, `_X`, `_Y`), and direct memory access.
- **Target ROM & High-RAM Variant Packaging**:
  - Added CLI flags `--rom`, `--rom-size <8k|12k|16k>`, and `--high-ram`.
  - Automated ceiling checks, automatic hardware vector generation at `$FFFA..$FFFF`, and separation of read-only ROM code/tables from RAM heaps.
