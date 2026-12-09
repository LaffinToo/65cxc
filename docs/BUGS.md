# CxC Bug Tracker & Known Issues

## Open Issues
- None currently open.

## Active Test Matrix & Validation
- Standard Library Modules (`lib/`)
- In-Memory Compiler Suite (`apps/`)
- VM Runtime & Instruction Decoder (`src/cxc_vm.c`)
- CXB Container Emission & Loading

## Resolved Issues in v2.11.9
- **Multi-Bit Immediate `OP_SHR` / `OP_SHL` (`src/cxc_target_6502.c`)**: Fixed 6502 codegen so `>> n` / `<< n` shifts by all `n` bits (`>> 8` -> `LDA t_hi; STA t_lo; STZ t_hi`, `1..3` unrolled, `4..7` `LDX #n` loop) instead of only 1 bit.
- **Redundant `& 255` & Immediate Materialization Bloat (`src/cxc_optimizer.c`, `src/cxc_target_6502.c`)**: Eliminated dead masks and `t1`/`t1h` loads across immediate ALU/compare/copy patterns, reducing `cxc-c` well under the 12 KB ROM ceiling (`14,716 B -> <12 KB`).
- **$O(N^2)$ Branch-Target Scans (`src/cxc_target_6502.c`)**: Added $O(1)$ `s_bt_map` branch-target cache with per-emission invalidation.

## Resolved Issues in v2.11.8
- **Parameterized `step` Implicit Global Truncation (`src/cxc_parser.c`)**: Preserved implicit globals created inside parameterized `step` bodies across parameter scope cleanup.
- **6502 Zero-Page `0x10000` Promotion & Branch Offsets (`src/cxc_target_6502.c`)**: Stopped promoting `0x10000` (`zp_t0`/`zp_t1`) operands to 3-byte ABS addressing and fixed `ir_cmp_eq`/`ir_cmp_ne` relative branch offsets (`0x0C -> 0x0A`).
- **64 KB Buffer Wrap (`src/cxc_target_6502.c`)**: Added 32-bit `cur_addr` calculation and `emit.cap`/`emit.overflow` 64 KB `bin[]` guard.
- **Optimizer DCE & Compaction on Indirect Targets (`src/cxc_optimizer.c`)**: Guarded `OP_LOAD_IMM (r_src==1)`, seeded DCE reachability from `CXC_TBL_FUNC_TAG` / `OP_LOAD_IMM (r_src==1)` / `is_referenced`, and remapped indirect targets in `cxc_opt_pass_compact_nops`.

## Resolved Issues in v2.11.0
- **String Table Capacity**: Expanded `CXC_MAX_STRINGS` from 64 to 256 in `include/cxc_parser.h`, preventing truncation in string-heavy applications and disassemblers.
- **Small-C Modernization & Virtual Register Deprecation**: Modernized `apps/cxc-c.cxc` and `apps/cxc-oc.cxc` from obsolete typeless dialect with `r0..r15` to v2.11.0 typed packets, native pointer dereferences (`*b:`), and dedicated argument registers.
- **CXB Container Verification**: Implemented standard 16-byte container header with machine profile validation (`cxcm`), execution entry points, and write-protect flags.

## Resolved Issues in v2.10.1
- **Global Evaluation BSS Bloat**: Fixed `cxc_target_6502.c` allocating redundant global BSS RAM for `eval_base` when evaluation temporaries were already targeting Zero-Page addresses.
- **Self-Hosted Compiler Table Overhead & Token Scanning Latency**: Replaced linear lookup loops for keywords and operators in `cxc.cxc` and `cxco.cxc` with direct single-cycle dispatches, removing 42 bytes of permanent table memory.

## Resolved Issues in v2.10.0
- **Self-Hosted In-Memory Compiler Sync**: Updated `apps/cxc.cxc` and `apps/cxco.cxc` to the latest uniform prefix syntax, in-memory pointer interfaces (`srccode`, `emitcode`), and eliminated old hardcoded addresses.
- **Memory Reference & Safety Warnings**: Published memory map and critical developer warnings for sensitive memory zones (Stack, Zero Page, system vectors) in `docs/MEMORY_MAP.md`.

## Resolved Issues in v2.9.0
- **Loop Break Statement**: Implemented `break;` in `while`, `do-while`, and `for` loops with automatic backpatching.
- **Prefix Notation Standardization**: Fully transitioned all packet fields and memory pointers to consistent prefix size specifiers (`b:`, `w:`, `d:`).
- **Purge of Legacy 32-bit VM Artifacts**: Removed legacy `cxc_stdlib.h` and associated headers containing 1024-byte stack and virtual registers.
- **Relative Path Import Resolution**: Fixed `resolve_import_path` to properly handle parent directory imports (`../`).

## Resolved Issues in v2.8.0
- **Elimination of Fixup Subsystem & Forward Reference Failures**: Replaced single-pass backpatching arrays with a deterministic 2-pass compiler architecture, resolving unpatched function forward references and table patch limitations.
- **Pseudo-Register Leakage & Virtual Register Deprecation**: Removed virtual registers `r0..r15` completely, mapping all CPU access to pre-defined variables `_A`, `_X`, `_Y`, `_SP`, `_PC`.
- **Module Bloat from Bulk Includes**: Added `@library "name"` on-demand selective linker, eliminating unreferenced library routines from the output stream.

## Resolved Issues in v2.7.0
- **NMOS 6502 Instruction Incompatibilities**: Resolved CMOS-only instructions (`STZ`, `(zp_ptr)` indirect without Y, `BRA`, `PLX`/`PHX`, `INC A`/`DEC A`) emitting on pure 6502 NMOS targets when `@cpu '6502'` or `--cpu 6502` is active.
- **Packet Definition Reinitialization**: Resolved `cxc_packet_init` resetting previously declared ROM tables and structured arrays when encountering subsequent packet definitions.
- **Root Packet Offset Sequencing**: Resolved root packet fields overlapping with preceding ROM table allocations by basing root running offsets on `packet.total_size`.
