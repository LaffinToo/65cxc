# CxC Standard Library Specification (`lib/`)

> **Category**: Standard Library Architecture & Module API  
> **Compiler Version**: CxC Core Engine 2.10.1  
> **Linker Directive**: `@library "name"` (On-demand selective linking with dead-code stripping)  

---

## 1. Architectural Philosophy

The **CxC Standard Library (`lib/`)** provides modular, zero-allocation utilities designed for constrained 6502/65C02 bare-metal systems:
- **Zero Dynamic Allocation**: All string, memory, and math functions operate in-place or across caller-provided static buffers.
- **On-Demand Selective Linking**: Linking a library via `@library "math"` parses the module during Pass 1, but Pass 2 only emits routines that are actively called or referenced via `a:func`. Unused routines consume 0 bytes of RAM and 0 instructions.
- **Direct Prefix Memory Access**: Memory and string functions manipulate buffers directly using `*b:(ptr + offset)` pointer dereferencing.

---

## 2. Core Library Modules

### 2.1 Integer Mathematics (`lib/math.cxc`)
Import via: `@library "math"`

| Function | Signature | Description |
| :--- | :--- | :--- |
| `abs` | `abs(n)` | Returns absolute value of signed integer `n` |
| `min` | `min(a, b)` | Returns the lesser of two values |
| `max` | `max(a, b)` | Returns the greater of two values |
| `clamp` | `clamp(val, low, high)` | Clamps `val` to range `[low, high]` |
| `sign` | `sign(n)` | Returns `-1` if negative, `1` if positive, `0` if zero |
| `square` | `square(n)` | Computes $n^2$ |
| `cube` | `cube(n)` | Computes $n^3$ |
| `pow` | `pow(base, exp)` | Computes integer $\text{base}^{\text{exp}}$ |
| `sqrt` | `sqrt(n)` | Computes integer square root $\lfloor\sqrt{n}\rfloor$ |

```cxc
@library "math"

w:val = clamp(reading, 10, 100);
w:sq  = square(val);
```

---

### 2.2 Memory Operations (`lib/memory.cxc`)
Import via: `@library "memory"`

| Function | Signature | Description |
| :--- | :--- | :--- |
| `memcpy` | `memcpy(dst, src, len)` | Copies `len` bytes from `src` to `dst` |
| `memset` | `memset(dst, val, len)` | Fills `len` bytes at `dst` with byte `val` |
| `memcmp` | `memcmp(s1, s2, len)` | Compares `len` bytes; returns 0 if equal, difference otherwise |
| `memmove` | `memmove(dst, src, len)`| Safe overlapping copy; handles forward and backward directions |

```cxc
@library "memory"

memset($0400, 32, 1000); // Clear text screen with space (ASCII 32)
```

---

### 2.3 String Utilities (`lib/strings.cxc`)
Import via: `@library "strings"`

Operates on standard null-terminated byte strings in memory:

| Function | Signature | Description |
| :--- | :--- | :--- |
| `strlen` | `strlen(str)` | Computes character length excluding null terminator |
| `strcmp` | `strcmp(s1, s2)` | Case-sensitive lexicographical comparison |
| `stricmp` | `stricmp(s1, s2)` | Case-insensitive comparison |
| `strcpy` | `strcpy(dst, src)` | Copies null-terminated string |
| `strcat` | `strcat(dst, src)` | Appends `src` to end of `dst` |
| `strncat` | `strncat(dst, src, n)` | Appends up to `n` characters |
| `strfind` | `strfind(str, ch)` | Returns index of character `ch` or `-1` |
| `strsub` | `strsub(dst, src, start, len)` | Extracts substring of length `len` from `start` |
| `strinsert` | `strinsert(dst, src, pos)` | Inserts string `src` at position `pos` |
| `strreplace` | `strreplace(str, old_c, new_c)` | In-place character replacement |
| `strltrim` | `strltrim(dst, src)` | Strips leading whitespace |
| `strrtrim` | `strrtrim(dst, src)` | Strips trailing whitespace |

---

## 3. Platform & Target Modules (`lib/apple/`, `lib/machines/`)

### 3.1 Platform ROM & Machine Definitions (`@machine`)
Rather than baking hardware entry points into compiler source code, platforms define their entry vectors as modules inside `lib/machines/<machine>/rom.cxc` or `lib/<machine>/rom.cxc`:

```cxc
@machine "apple2";
```

| Routine | Vector | Description |
| :--- | :--- | :--- |
| `cout` | `$FDED` | Emits character in `_A` to active output screen/driver |
| `rdkey` | `$FD0C` | Blocks and waits for keyboard key press into `_A` |
| `prbyte` | `$FDDA` | Prints hexadecimal representation of byte in `_A` |
| `bell` | `$FF3A` | Emits hardware speaker alert tone (beep) |

### 3.2 Operating System Modules (`@os`)
OS interfaces are machine-qualified to ensure clean separation between targets:
```cxc
@machine "apple2";
@os "dos33";   // Loads lib/machines/apple2/dos33.cxc or lib/apple2/sys/dos33.cxc
```

- **`dos33.cxc`**: DOS 3.3 cold/warm start hooks (`$03D0`).
- **`prodos.cxc`**: ProDOS MLI dispatch vector interface (`$BF00`).

### 3.3 Apple II Hardware AV (`lib/apple/av/`)
- **`speaker.cxc`**: Speaker clicks and pulse loops via MMIO `$C030`.
- **`text.cxc`**: Text screen switching (`$C051`), page selection (`$C054`/`$C055`), and cursor home (`$FC58`).
- **`lores.cxc`**: Lo-Res graphics initialization (`$C050`/`$C056`), color setting, and plot coordinates.
