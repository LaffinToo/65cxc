# CxC Technical & Compiler Architecture Manual

**Compiler Version:** CxC Core Engine 2.11.0  
**Target Architecture:** MOS 6502 / 65C02 Dedicated Native Emitter & In-Memory Execution Engine  

---

## Table of Contents

1. [Architectural Principles & Design Goals](#1-architectural-principles--design-goals)
2. [Lexical Analysis (`cxc_lexer.c`)](#2-lexical-analysis-cxc_lexerc)
3. [Symbol Table & Visibility Tracking (`cxc_symbols.c`)](#3-symbol-table--visibility-tracking-cxc_symbolsc)
4. [Deterministic 2-Pass Compiler (`cxc_parser.c`)](#4-deterministic-2-pass-compiler-cxc_parserc)
5. [Intermediate Representation (IR Architecture)](#5-intermediate-representation-ir-architecture)
6. [Virtual Machine Runtime Engine (`cxc_vm.c`)](#6-virtual-machine-runtime-engine-cxc_vmc)
7. [Dedicated MOS 6502 / 65C02 Target Emitter (`cxc_target_6502.c`)](#7-dedicated-mos-6502--65c02-target-emitter-cxc_target_6502c)
8. [Memory Layout & Zero-Page Micro-Leasing](#8-memory-layout--zero-page-micro-leasing)
9. [Self-Hosted In-Memory App Suite (`cxc.cxc`, `cxco.cxc`, `cxci.cxc`)](#9-self-hosted-in-memory-app-suite)
10. [Selective Library Linker (`@library "name"`)](#10-selective-library-linker-library-name)

---

## 1. Architectural Principles & Design Goals

The CxC compiler is designed specifically for constrained 8-bit systems (such as the MOS 6502 and 65C02 microprocessors) with the following core guarantees:

- **Zero-AST, Deterministic 2-Pass Compilation**: Eliminates AST tree allocations and fixup backpatch lists. Pass 1 calculates packet structure, variable offsets, and function entry points; Pass 2 directly generates machine bytecode and static table vectors with immediate symbol resolution.
- **Predictable Resident State**: All variables and arrays live in static resident memory (`packet` frames). Function calls do not push activation frames or variable slots onto the limited 256-byte CPU stack.
- **Zero Global Evaluation RAM**: Evaluation temporaries (`t0..t7`) do not reserve dummy global RAM in the BSS heap. Instead, temporaries micro-lease an active 4-byte Zero-Page scratchpad (`$02..$05`).
- **Dedicated Native Code Generation**: Direct generation of cycle-timed 6502/65C02 assembly (`.s`) and flat machine code binaries (`.bin`).
- **Zero Runtime Dependencies**: Emits standalone bare-metal executables without dynamic loaders or operating system overhead.

---

## 2. Lexical Analysis (`cxc_lexer.c`)

The lexer converts UTF-8/ASCII source code into a strongly typed token stream with greedy lookahead:

```c
typedef enum {
    TOK_EOF,
    TOK_MODULE, TOK_PACKET, TOK_EXTERN, TOK_EXPORT, TOK_STEP, TOK_FUNC,
    TOK_IF, TOK_ELSE, TOK_WHILE, TOK_DO, TOK_FOR, TOK_REPEAT,
    TOK_BREAK, TOK_CONTINUE, TOK_RETURN, TOK_YIELD, TOK_HALT,
    TOK_LET, TOK_VAR, TOK_IMPORT,
    TOK_IDENT, TOK_INT, TOK_STRING,
    TOK_REG_A, TOK_REG_X, TOK_REG_Y, TOK_REG_SP, TOK_REG_PC,
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_PERCENT,
    TOK_AMP, TOK_PIPE, TOK_CARET, TOK_NOT, TOK_LSHIFT, TOK_RSHIFT,
    TOK_ASSIGN, TOK_PLUS_ASSIGN, TOK_MINUS_ASSIGN,
    TOK_EQ, TOK_NE, TOK_LT, TOK_LE, TOK_GT, TOK_GE,
    TOK_AND, TOK_OR,
    TOK_COLON, TOK_COLON_COLON, TOK_SEMICOLON, TOK_COMMA,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_LBRACKET, TOK_RBRACKET,
    TOK_SWAP,   // <=>
    TOK_ERROR
} CxCTokenType;
```

Supports retro hex notation (`$FDED`) alongside standard C hex literals (`0xFDED`).

---

## 3. Symbol Table & Visibility Tracking (`cxc_symbols.c`)

The symbol table (`CxCSymbolTable`) manages scoped name bindings:

```c
typedef enum {
    SYM_REGISTER,
    SYM_FIELD,
    SYM_FUNC,
    SYM_EXTERN,
    SYM_MODULE
} CxCSymbolType;

typedef struct {
    char          name[32];
    uint32_t      hash;
    CxCSymbolType type;
    uint16_t      offset;          // Packet offset or address
    bool          is_exported;     // True if declared with 'export'
    bool          is_step;         // True if step (false if func)
    int           func_entry_ip;   // Bytecode instruction pointer (-1 if forward decl)
    bool          is_forward_decl; // True if declared but not yet defined
    int           line_declared;   // Line number of declaration
} CxCSymbol;
```

### Identifier Freedom
Identifiers matching `r0..r15` are treated as valid user variables, not reserved registers.

---

## 4. Deterministic 2-Pass Compiler (`cxc_parser.c`)

CxC operates in two distinct phases:

1. **Pass 1 (Symbol & Layout Resolution)**:
   - Scans tokens from source text.
   - Computes packet offsets and array field layouts.
   - Discovers all step and func definitions, recording their entry IPs.
   - Suppresses code emission and undefined-symbol errors for forward calls.
2. **Pass 2 (Direct Machine Emission)**:
   - Rewinds the source text to index 0 and clears `prog->code_len = 0`.
   - Generates machine bytecode and initializers with immediate $O(1)$ symbol address lookup.
   - Zero fixup tables or backpatch arrays required.
3. **Post-Parse Validation**:
   - Verifies that all forward declarations were implemented.

---

## 5. Intermediate Representation (IR Architecture)

CxC compiles to a flat 32-bit instruction word:

```c
typedef struct {
    CxCOpcode opcode;         // 8-bit Opcode
    uint8_t   r_dst;          // Destination register (expression temporary)
    uint8_t   r_src;          // Source register (expression temporary)
    uint16_t  imm_or_offset;  // 16-bit immediate, packet offset, or jump target
    int       line;           // Source line for disassembly
} CxCInstr;
```

### Core Opcode Set
| Opcode | Mnemonic | Behavior |
| :--- | :--- | :--- |
| `0x01` | `LOAD_IMM` | `scratch[dst] = imm` |
| `0x02` | `LOAD_FIELD` | `scratch[dst] = *(payload + imm)` |
| `0x03` | `STORE_FIELD` | `*(payload + imm) = scratch[dst]` |
| `0x04` | `LOAD_ELEM` | `scratch[dst] = *(payload + imm + scratch[src]*2)` |
| `0x05` | `STORE_ELEM` | `*(payload + imm + scratch[src]*2) = scratch[dst]` |
| `0x06` | `LOAD_STR` | `scratch[dst] = str_idx` |
| `0x07` | `MOV` | `scratch[dst] = scratch[src]` |
| `0x08..0x17` | Arithmetic / Bitwise | `ADD`, `SUB`, `MUL`, `DIV`, `MOD`, `AND`, `OR`, `XOR`, `SHL`, `SHR` |
| `0x18..0x1E` | Comparisons | `CMP_EQ`, `CMP_NE`, `CMP_LT`, `CMP_LE`, `CMP_GT`, `CMP_GE`, `NOT` |
| `0x1F..0x21` | Branching | `JMP target`, `JZ cond, target`, `JNZ cond, target` |
| `0x22` | `CALL_INTERNAL`| Push return IP to call stack; jump to target IP |
| `0x23` | `CALL_HOST` | Invoke host system dispatch at coordinate |
| `0x24` | `RET` | Return from routine or halt VM |
| `0x27..0x28` | Byte Element Access | `LOAD_ELEM_U8`, `STORE_ELEM_U8` |
| `0x29..0x2C` | Direct Memory Access | `PEEK_U8`, `PEEK_U16`, `POKE_U8`, `POKE_U16` |
| `0x2D..0x2E` | CPU Hardware Registers | `GET_CPUREG`, `SET_CPUREG` (`_A`, `_X`, `_Y`, `_SP`) |
| `0x2F` | `SWAP` | Swap register/variable/pointer operands (`a <=> b`) |

---

## 6. Virtual Machine Runtime Engine (`cxc_vm.c`)

The standalone CxC VM executes compiled IR directly:

```c
typedef struct {
    uint16_t scratch[8];         // Expression evaluation temporaries
    int      ip;                 // Instruction pointer
    int      call_stack[128];    // Nested call return stack
    int      sp;                 // Stack pointer
    bool     halted;             // Execution halt flag
    bool     yielded;            // Cooperative yield flag
    int      exit_code;          // Final exit status
} CxCVM;
```

---

## 7. Dedicated MOS 6502 / 65C02 Target Emitter (`cxc_target_6502.c`)

CxC features a direct, dedicated backend targeting the MOS 6502 (NMOS) and 65C02 (CMOS):
- **Assembly Generation (`.s`)**: Cycle-timed assembly compatible with standard assemblers.
- **Flat Binary Generation (`.bin`)**: Emits flat binaries aligned to `--org` (default `$0800`).
- **CXB Container Format (`.cxb`)**: Emits a self-describing 16-byte header prepended to the binary payload:
  - `magic[4]`: `"CXB\0"` ($43 $58 $42 $00)
  - `profile[4]`: Target Machine Profile ID (`"cxcm"` for 14K CxC-Machine)
  - `load_addr`: 16-bit little-endian target load address (e.g. `$0400`, `$0800`, `$D000`)
  - `exec_addr`: 16-bit little-endian execution entry point PC
  - `length`: 16-bit little-endian binary payload byte count
  - `flags`: 16-bit bitfield (`0x0001` = AutoRun, `0x0002` = ROM / Write-Protected)
- **NMOS Fallback Sequences**: Pure 6502 targets replace CMOS instructions with NMOS equivalents:
  - `STZ $addr` $\longrightarrow$ `LDA #$00; STA $addr`
  - `BRA label` $\longrightarrow$ `JMP label`
  - `PHX` / `PLX` $\longrightarrow$ `TXA; PHA` / `PLA; TAX`
  - `PHY` / `PLY` $\longrightarrow$ `TYA; PHA` / `PLA; TAY`
  - `INC A` / `DEC A` $\longrightarrow$ `CLC; ADC #$01` / `SEC; SBC #$01`
- **Instruction Fusion Peepholes**:
  - `is_cmp_imm_jz_seq`: Fuses variable load, immediate compare, and conditional jump directly into `LDA abs; CMP #imm; BEQ/BNE`.
  - `is_var_incdec_seq`: Emits direct in-place `INC abs` / `DEC abs`.
  - `is_direct_store_seq`: Fuses immediate load and variable store into direct `LDA #imm; STA abs` or `STZ abs`.

---

## 8. Memory Layout & Zero-Page Micro-Leasing

Memory is partitioned into predictable bare-metal zones:

```text
  +---------------------------------------+  $0000
  | Zero Page: Host / System Reserved     |  ($0000 - $00FF)
  | Leased Evaluation Scratch (t0..t3)    |  ($0002 - $0005)
  +---------------------------------------+  $0100
  | Hardware Call & Return Stack (JSR/RTS)|  ($0100 - $01FF)
  +---------------------------------------+  $0200
  | System Work Area & Input Buffers      |  ($0200 - $03FF)
  +---------------------------------------+  $0400 / $0800
  | Text / Graphics Display Pages         |  ($0400 - $07FF)
  +---------------------------------------+  $0800 (Default --org)
  | Application Code (.bin / JMP Entry)   |  ($0800 .. code_end)
  +---------------------------------------+
  | Resident Application Packet (BSS Heap)|  (code_end ..)
  +---------------------------------------+
```

### Zero Global Evaluation RAM
In `cxc_target_6502.c`, `get_eval_frame_size()` returns 0. No global dummy variables (`eval_base`) are generated in the BSS heap.

---

## 9. Flagship Showcase & Native App Suite (`apps/`)

All major tools in the CxC ecosystem are self-hosted and written in CxC:

1. **`cxcmachine.cxc` (14K Virtual Machine Hypervisor)**:
   - Dual 64K segment hypervisor running on host VM.
   - Features 1KB low-memory system page (ZP, stack, dual 256-byte input/output ring buffers), 50KB unbroken user RAM ($0400..$CBFF), 1KB MMIO device window ($CC00..$CFFF), and 12KB ROM space ($D000..$FFFF).
2. **`cxcrom.cxc` / `cxcrom.cxb` (12KB System ROM)**:
   - Houses **CxCMon** (Wozmon-inspired minimalist monitor at `$FF00`), hardware vectors, and hypervisor MMIO drivers.
3. **`cxc-c.cxc` & `cxc-oc.cxc` (Small-C Compilers)**:
   - `cxc-c.cxc`: Native Small-C compiler written in pure CxC.
   - `cxc-oc.cxc`: Multi-pass optimizing Small-C compiler with Linear IR, compile-time constant folding, 65C02 `STZ` zero-stores, and direct in-place `INC`/`DEC` instructions.
4. **`cxc.cxc` & `cxco.cxc` (In-Memory Compilers)**:
   - High-efficiency self-hosted compilers with 1-cycle keyword dispatch and resident peephole optimization. Memory footprint: 192 bytes RAM heap.
5. **`cxci.cxc` (In-Memory Diagnostic Interpreter)**:
   - Direct token-by-token script execution engine in resident memory. Memory footprint: 330 bytes RAM heap.
6. **`6502disa.cxc` (6502/65C02 Disassembler)**:
   - Full instruction and addressing mode decoder with cycle timing analysis.
7. **`asm2cxc.cxc` (6502 to CxC HLA Lifter)**:
   - Decompiles raw 6502 machine code into structured CxC loops, conditionals, and variables.
8. **`tetris.cxc` (1984 Text-Mode Tetris)**:
   - Authentic 1984 text-mode Tetris homage with ANSI terminal rendering.

---

## 10. Selective Library Linker & Platform Resolution (`@library`, `@machine`, `@os`)

Modular compilation links only required routines using unified shared library resolution (`CXC_SHARED` / `./lib`):

```cxc
@machine "apple2"
@os "dos33"
@library "math"
@library "memory"
```

- **Unified Shared Library Path (`CXC_SHARED`)**: Replaces complex config-driven probing with a centralized path resolution engine falling back to `./lib`.
- **Platform Separation**: ROM and OS routines are not hardcoded inside the C compiler. Instead:
  - `@machine <name>` resolves machine ROM vectors (`lib/machines/<name>/rom.cxc`, `lib/<name>/rom.cxc`, or `lib/<name>.cxc`).
  - `@os <name>` resolves machine-qualified OS definitions (`lib/machines/<machine>/<os>.cxc`, `lib/<machine>/<os>.cxc`, or `lib/<machine>-<os>.cxc`), preventing cross-platform collision.
- **Dead-Code Stripping**: Functions defined in `@library` modules are parsed in Pass 1, but are only emitted into machine code in Pass 2 if called or referenced via `a:func`.
- **Zero Overhead**: Uncalled routines consume 0 bytes of RAM and 0 instructions in the output binary.
