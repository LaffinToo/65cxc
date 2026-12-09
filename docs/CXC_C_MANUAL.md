# `cxc-c` Native Small-C Compiler Manual

`apps/cxc-c.cxc` (module `CxC_C`) is a self-contained native Small-C compiler written in pure CxC for 6502 / 65C02 targets. It compiles a C subset directly into 65C02 machine code using a **2-pass dynamic inline `<data>` + `HIMEM`/`LOMEM` downward stack ABI** (`JMP _main` / `<data>` / `sp_sub` & `sp_add` / `_main` / `code`) without hardcoded heap addresses.

It is sized to fit under a **16 KB ROM ceiling** (`cxc apps/cxc-c.cxc --rom -o cxc-c.bin`) while keeping Zero-Page base pointers (`zp_lomem`, `zp_sp`, `zp_himem`), fallback `default_himem`, and character output (`cout_addr`) configurable in `CompilerState`.

---

## 1. Architecture & Memory Map

### Configurable Zero-Page & System Bases (`CompilerState`)
| Field | Default | Purpose |
| :--- | :--- | :--- |
| `zp_lomem` | `$69` (`$69/$6A`) | 16-bit `LOMEM` pointer (initialized by `_main` to the next 256-byte page after program end). |
| `zp_sp` | `$6F` (`$6F/$70`) | 16-bit downward stack frame pointer (`SP`), initialized from `HIMEM`. |
| `zp_himem` | `$73` (`$73/$74`) | 16-bit `HIMEM` pointer (initialized to `default_himem` if `0`). |
| `default_himem` | `$9600` | Fallback `HIMEM` address when `(*zp_himem) == 0`. |
| `cout_addr` | `$FDED` | Character output routine (`JSR cout_addr`). |

### 2-Pass `HIMEM` / `LOMEM` Stack & Inline `<data>` Layout
1. **Pass 1 (`scan_symbols`):** Scans the C source with scope tracking (`cur_scope`):
   * Global `int` (2B), `char` (1B), and `struct` declarations allocate in inline `<data>` (`data_base = out_addr + 3`).
   * Each function (`int` or `char`) records its `fn_arg_size` (sum of parameter sizes, supporting arbitrary parameter counts) and `fn_local_size` (sum of local variable/struct sizes).
   * After scanning a function body, all parameter offsets are shifted above locals (`arg_off += fn_local_size`).
2. **Pass 2 (`compile_program`):**
   * **`[out_addr + 0..2]`:** `JMP _main` (`$4C lo hi`).
   * **`[data_base ..]`:** Zero-initialized `<data>` (`[data_base..+1]` = 16-bit return cell, `[data_base+2]` = 1B `sp_tmp`, `[data_base+3..]` = globals & optional 4B `print_tmp`).
   * **`sp_sub` / `sp_add`:** Emitted once when any function uses stack frames (`26` bytes total).
   * **`_main`:** Sets `LOMEM = (prog_end + $FF) & $FF00` (patched at end of Pass 2), initializes `HIMEM` to `default_himem` if zero, copies `HIMEM -> SP`, then calls `JSR main; RTS;` (if `int main()` is declared).
   * **Downward Stack Frames (`(zp_sp),Y` + `sp_bias`):**
     * **Caller:** `SP -= arg_size`, evaluates each argument into `(SP)+0..` while `sp_bias` shifts caller local/arg reads transparently (enabling nested calls and recursion like `fact(n - 1)`), emits `JSR fn`, then restores `SP += arg_size`.
     * **Callee:** Prologue `SP -= local_size`; `return` / epilogue `SP += local_size; RTS`. Locals live at `(SP)+0..local_size-1`, args at `(SP)+local_size..`.

### Buffers, Tables & Limits
* **Internal source buffer (`source[256]`):** Up to 255 characters plus NUL when `src_addr == 0`.
* **Internal output buffer (`code[1024]`):** Mirrors/stores up to 1,024 emitted bytes (`code_len < 1024`).
* **External RAM pointers (`CompilerState`):** Set `src_addr` and `out_addr` to compile directly from/to external RAM.
* **Symbol table:** Up to 32 scoped symbols (`sym_hashes[32]`), 8 functions (`fn_hashes[8]`), 24 total parameters (`arg_sizes[24]`), 16 forward call patches (`fwd_patches[16]`).
* **Control-flow / call stack:** 32-entry `ctrl_stk[32]` for nested `if`/`else`, `while`, and nested/recursive calls.
* **Struct metadata:** Up to 4 struct tags (`struct_tags[4]`), 16 total members (`mbr_hashes[16]`).

---

## 2. Differences Between Standard C and `cxc-c`

| Area | Standard C | `cxc-c` Behavior |
| :--- | :--- | :--- |
| **Program entry** | Requires `int main(void) { ... }` | **Supports `int main() { ... }`** via `_main` (`LOMEM`/`HIMEM`/`SP` init + `JSR main; RTS`). |
| **Functions & Recursion** | Arbitrary params, stack frames, recursion | **Arbitrary parameter counts, scoped locals, and full recursion** on the downward `HIMEM`/`SP` stack via `(zp_sp),Y`. Forward calls are backpatched automatically. |
| **Preprocessor** | `#include`, `#define`, macros | **Not supported** (`#` is skipped). Copy/paste `lib/` source routines as needed. |
| **Comments** | `// line` and `/* block */` | **`//` single-line comments supported.** Block `/* ... */` comments are not supported. |
| **Types & Width Rules** | `char` (8-bit), `int` (16-bit), promotion | **`char` = 1 byte, `int` = 2 bytes:** `char = char + char` stays 8-bit; `int = char + char`, `int = int + char`, and `int = int + int` emit 16-bit arithmetic; `char = int + char` truncates to 8-bit. |

> **Narrowing Note:** Assigning an `int` expression to a `char` variable (`char = int + char`) intentionally truncates to 8-bit low-byte arithmetic for smaller, faster 6502 code rather than emitting a type error.
| **Arithmetic (`+`, `-`, `*`, `/`)** | Full precedence, `*`, `/`, unary `-` | **Single binary `+` or `-` per expression, plus `++` / `--`.** `*` and `/` are omitted because the 6502/65C02 lacks hardware multiply/divide instructions and `cxc-c` has no inline `asm` support; implement `mul`/`div` as functions. |
| **Control flow** | `if`/`else`, `for`, `while`, `switch`, `break` | **Nested `if` / `else`, `while`, and `return`.** Conditions support `==`, `!=`, `<`, `<=`, `>`, `>=` (8-bit or 16-bit depending on operand widths). |
| **Literals** | Decimal, `0x` hex, `'c'`, `"str"` | **Decimal and `$`-prefixed hex** (`42`, `$0C00`). |

---

## 3. Keywords & Language Reference

### Active Keywords
* **`int` / `char`**: Variable declarations (`int x = ...;`, `char c = ...;`), function prototypes, and function definitions (`int sum3(int a, int b, int c) { ... }`).
* **`struct`**: `struct Pair { int a; char b; };` and `struct Pair p;` (both global and local).
* **`if` / `else`**: Braced `{ ... }` or single-statement conditional branches.
* **`while`**: Braced `{ ... }` or single-statement loops (`BRA` when `< 126` bytes, `JMP` otherwise).
* **`return`**: Evaluates `<expr>` (16-bit) into `[data_base..+1]`, frees local stack (`SP += local_size`), and emits `RTS`.
* **`print` / `println`**: Decimal unsigned 16-bit output via `print_u16` and `cout_addr`.

### Example Program (Recursion, Multi-Param & Type Promotion)
```c
// Recursive factorial + 3-param helper + char/int widths
int mul(int x, int y) {
    int acc = 0;
    int i = 0;
    while (i < y) { acc = acc + x; i++; }
    return acc;
}

int fact(int n) {
    if (n <= 1) { return 1; }
    return mul(n, fact(n - 1));
}

int sum3(int a, int b, int c) {
    int tmp = a + b;
    return tmp + c;
}

int main() {
    char c1 = 200;
    char c2 = 100;
    char s8 = c1 + c2;   // 8-bit: 44
    int s16 = c1 + c2;   // 16-bit: 300
    return sum3(fact(5), s16, s8);
}
```

---

## 4. Invocation & Diagnostic Error Codes
* **`export step run`:** Calls `compile_program()` on `CompilerState` and returns `status` (`0` on success).
* **Compiling:** `cxc apps/cxc-c.cxc -o cxc-c.cxb` / `cxc apps/cxc-c.cxc --rom -o cxc-c.bin`.
* **Errors:** `?CODE` (`code_len >= 1024`), `?SYM` (`sym_count >= 32`), `?NO MEMORY` (`next_addr > data_base + 256`), `?PRINT` (`print_np >= 8`), `?EXPR` (missing `(`/` )`).
