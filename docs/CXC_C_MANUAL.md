# `cxc-c` Native Small-C Compiler Manual

`apps/cxc-c.cxc` (module `CxC_C`) is a self-contained native Small-C compiler written in pure CxC for 6502 / 65C02 targets. It compiles a C subset directly into 65C02 machine code using a **2-pass dynamic inline `<data>` layout** (`JMP _main` / `<data>` / `_main` / `code`) without Zero Page (`$00..$FF`) scratch registers or hardcoded heap addresses.

It is sized to fit under a **16 KB ROM ceiling** (`cxc apps/cxc-c.cxc --rom -o cxc-c.bin`) while keeping target output (`cout_addr`) decoupled so users on different systems can bind their own ROM routines or CxC routines.

---

## 1. Architecture & Memory Map

### 2-Pass Dynamic Inline `<data>` Layout
1. **Pass 1 (`scan_symbols`):** Scans the C source to discover all `struct` definitions/instances, top-level variables, function declarations (`0..2` parameters, including `main()`), and whether `print`/`println` is used.
2. **Pass 2 (`compile_program`):** Emits the entry jump, zero-initialized inline `<data>`, optional `_main` startup wrapper, and 65C02 machine code starting at `out_addr`:
   * **`[out_addr + 0..2]`:** `JMP _main` (`$4C lo hi`).
   * **`[out_addr + 3 .. code_start - 1]`:** Zero-initialized inline `<data>` section (`data_base = out_addr + 3`):
     * **`[data_base]` (`data_base .. data_base + 1`):** 16-bit result/return cell.
     * **`data_base + 2` onward:** 2-byte variable, function parameter, and `struct` storage slots allocated in Pass 1 (up to 256 bytes of inline data).
     * **`print_tmp .. print_tmp + 3`:** Optional 4-byte `print_u16` scratch (`V0`, `V1`, `C0`, `F0`) reserved immediately after variables when `print`/`println` is used.
   * **`_main` wrapper (when `int main()` is present):** Emits `JSR main; RTS;` (`4` bytes), backpatched when `int main()` is compiled; acts as `{ return main(); }` today and provides the hook point for future runtime setup.
   * **`[code ..]`:** Emitted 65C02 instructions (+ optional `print_u16` routine appended at tail with `out_addr`-relocated `JSR`/`JMP` targets).

### Buffers, Tables & Limits
* **Internal source buffer (`source[256]`):** Holds up to 255 characters plus NUL when `src_addr == 0`.
* **Internal output buffer (`code[1024]`):** Mirrors/stores up to 1,024 emitted bytes (`code_len < 1024`).
* **External RAM pointers (`CompilerState`):** Set `src_addr` (16-bit address of NUL-terminated C source), `out_addr` (16-bit target load/execution address), and `cout_addr` (16-bit character output routine, defaults to `$FDED` when `0`) in `CompilerState`.
* **Symbol table:** Up to 16 top-level symbols (`sym_hashes[16]`, `sym_addrs[16]`, `sym_types[16]`).
* **Function table:** Up to 8 functions (`fn_hashes[8]`, `fn_addrs[8]`, up to 2 parameters each).
* **Control-flow / call stack:** 8-entry stack (`ctrl_stk[8]`) supporting nested `if`/`else`, `while`, and nested function calls.
* **Struct metadata:** Up to 4 struct tags (`struct_tags[4]`) and 16 total members (`mbr_hashes[16]`, `mbr_offsets[16]`).
* **Print patch table:** Up to 8 `print`/`println` call sites (`print_patches[8]`).

---

## 2. Differences Between Standard C and `cxc-c`

`cxc-c` is an ultra-compact native subset designed to fit inside 16 KB of 6502 ROM. Key differences from standard C:

| Area | Standard C | `cxc-c` Behavior |
| :--- | :--- | :--- |
| **Program entry** | Requires `int main(void) { ... }` | **Supports `int main() { ... }`** via `_main: JSR main; RTS` (top-level statements also execute directly when no `main()` is declared). |
| **Functions** | Arbitrary parameters, local stack frames, recursion | **Up to 8 functions, 0–2 `int` parameters.** Parameters are mapped to static inline `<data>` slots (non-recursive). Return value is passed via `[data_base]`. |
| **Preprocessor** | `#include`, `#define`, macros | **Not supported** (`#` is skipped by the lexer). Use host-side `lib/` source libraries by copying/pasting routines as needed. |
| **Comments** | `// line` and `/* block */` | **`//` single-line comments supported.** Block `/* ... */` comments are not supported. |
| **Variables & Scope** | Block-scoped, multiple types (`char`, `int`, `long`, pointers) | **Flat global table (16 symbols max).** `int` and `struct` declarations; Pass 1 allocates 2 bytes per symbol (or `struct_size` bytes) in zero-initialized inline `<data>`. |
| **Arithmetic (`+`, `-`, `*`, `/`)** | Full expressions, precedence, parentheses, `*`, `/`, unary `-` | **Single binary `+` or `-` per expression, plus `++` / `--`.** No operator precedence, no parentheses in expressions, no unary `-`. `*` and `/` are omitted because the 6502/65C02 lacks hardware multiply/divide instructions and `cxc-c` has no inline `asm` support; multiplication and division belong in functions. |
| **Bit width** | 16/32/64-bit full-width arithmetic | **8-bit accumulator arithmetic (`LDA`/`ADC`/`SBC`/`CMP`)** stored into 2-byte variable slots (`data_base+2..`). |
| **Control flow** | `if`/`else`, `for`, `while`, `switch`, `break`, `continue` | **Nested `if` / `else`, `while`, and `return`.** Conditions support `==`, `!=`, `<`, `<=`, `>`, `>=` with immediate or variable RHS. `if`/`else` uses 8-bit relative `BRA`; `while` uses `BRA` when `< 126` bytes or `JMP` otherwise. |
| **Literals** | Decimal, `0x` hex, `'c'` char, `"str"` strings | **Decimal and `$`-prefixed hex** (e.g. `42`, `$0C00`). No `0x` prefix, no `'c'` char literals, no string literals. |
| **Zero Page** | Often used by 6502 C runtimes | **Zero-Page free.** All variables and `[data_base]` live in inline `<data>` (`out_addr + 3..`), leaving `$00..$FF` untouched. |

---

## 3. Keywords & Language Reference

### Active Keywords
* **`int`**: Declares a variable, function prototype, or function definition:
  * `int x;` / `int x = <expr>;`
  * `int fn(int a, int b);` / `int fn(int a, int b) { ... }`
  * `int main() { ... }`
* **`struct`**: Declares a structure type or instantiates a structure variable:
  * `struct Point { int x; int y; };`
  * `struct Point pt;` (`pt.x = 10;`)
* **`if` / `else`**: Conditional branch with braced `{ ... }` or single-statement body:
  * `if (a == b) { ... } else { ... }`
* **`while`**: Loop statement with braced `{ ... }` or single-statement body:
  * `while (i < n) { sum = sum + i; i++; }`
* **`return`**: Evaluates `<expr>` into `[data_base]` and emits `RTS` (`$60`):
  * `return mul(3, 4);`
* **`print` / `println`**: Built-in unsigned 16-bit decimal output (`print(expr);` / `println(expr);`):
  * Evaluates `<expr>` into `[data_base]` and emits `JSR print_u16` (`println` also emits `LDA #$8D; JSR cout_addr`).
  * **Note on `cout_addr`:** Character output defaults to `$FDED` and can be overridden via `CompilerState.cout_addr` so different systems can bind their own ROM or CxC routines.

> **Reserved/Unimplemented Keywords:** The lexer hash table (`kw_hashes`) recognizes `for`, `break`, etc., but `parse_statement()` currently lowers `int`, `struct`, `if`, `else`, `while`, `return`, `print`, and `println`.

### Assignment, Increment & Expressions
* **Assignment:** `x = <expr>;`, `s.mbr = <expr>;`
* **Increment / Decrement:** `x++;`, `x--;` (emits `INC` / `DEC` abs)
* **Expressions (`parse_expression`):** `<primary>` optionally followed by `+` or `-` and `<primary>`, where `<primary>` is `<number>`, `<var>`, `<var>.<member>`, or `<func>(arg0, arg1)`.
* **Conditions (`parse_condition`):** `<var_or_mbr> <op> <imm_or_var>`, where `<op>` is `==`, `!=`, `<`, `<=`, `>`, or `>=`.

### Example Program
```c
// Multiply two numbers via repeated addition (no hardware mul/asm)
struct Pair { int a; int b; };

int mul(int x, int y) {
    int acc = 0;
    int i = 0;
    while (i < y) {
        acc = acc + x;
        i++;
    }
    return acc;
}

int main() {
    struct Pair p;
    p.a = 6;
    p.b = 7;
    if (p.a > 5) {
        return mul(p.a, p.b);
    } else {
        return 0;
    }
}
```

---

## 4. Invocation & Entry Point

* **`export step run`:** Calls `compile_program()` on the current `CompilerState` (`src_addr`, `src_len`, `source`, `out_addr`, `cout_addr`, `data_base`) and returns `status` (`0` on success, non-zero on error). When invoked standalone (`cxc apps/cxc-c.cxc --run`) with zeroed VM RAM (`src_len == 0`, `src_addr == 0`), `compile_program()` immediately returns `status = 0`.
* **Compiling to Bytecode / ROM:**
```bash
cxc apps/cxc-c.cxc -o cxc-c.cxb
cxc apps/cxc-c.cxc --rom -o cxc-c.bin
```

---

## 5. Diagnostic Error Codes

When an error occurs, `cxc-c` prints a short `?`-prefixed diagnostic string, sets `status = 1`, and halts compilation:

| Diagnostic | Cause |
| --- | --- |
| `?CODE` | Output buffer overflow (`code_len >= 1024`) |
| `?SYM` | Symbol table full (more than 16 variables declared) |
| `?NO MEMORY` | Inline `<data>` allocation exceeded 256 bytes (`next_addr > data_base + 256`) |
| `?PRINT` | More than 8 `print`/`println` call sites (`print_np >= 8`) |
| `?EXPR` | Malformed expression or syntax error |
