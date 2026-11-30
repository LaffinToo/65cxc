# CxC Memory Map & Hardware Reference Manual

This document details the 64KB memory architecture and hardware layout for the **CxC** language family on the MOS 6502/65C02 (Apple II target).

---

## 🏛️ 1. Direct Memory Addressing Model

As a High-Level Assembler targeting the MOS 6502/65C02, **CxC operates directly against the machine's physical address space**. Memory operations correspond directly to native 6502 addressing modes (`LDA/STA` absolute, zero-page, and indirect):

- **Memory Reads**: `*b:addr` (8-bit) and `*w:addr` (16-bit).
- **Memory Writes**: `*b:addr = val;` (8-bit) and `*w:addr = val;` (16-bit).

Because code executes directly on bare metal without an intermediate operating system abstraction layer, programmers have immediate access to:
1. CPU Zero-Page (`$0000 - $00FF`).
2. Text and Graphics framebuffers (`$0400 - $07FF`, `$2000 - $5FFF`).
3. Apple II Hardware MMIO registers (`$C000 - $C0FF`).
4. Monitor and system ROM routines (`$D000 - $FFFF`).

---

## 🗺️ 2. Apple II 64KB Address Space Layout

| Address Range | Allocation & Primary Usage |
| :--- | :--- |
| **`$0000 - $00FF`** | **Zero Page (ZP)**: CPU evaluation registers, indirect pointers, system work areas |
| **`$0100 - $01FF`** | **6502 Hardware Call/Return Stack** |
| **`$0200 - $02FF`** | **System Input Buffer**: Keyboard line input buffer |
| **`$0300 - $03CF`** | **System Vectors**: Break, reset, and interrupt redirection vectors |
| **`$03D0 - $03DF`** | **DOS 3.3 Warm Start / ProDOS Global Page Vectors** |
| **`$0400 - $07FF`** | **Primary Text & Lo-Res Graphics Framebuffer (Page 1)** |
| **`$0800 - $0BFF`** | **Secondary Text & Lo-Res Graphics Framebuffer (Page 2)** |
| **`$0800 - $3FFF`** | **Resident Binary RAM**: Program code (`emitcode`), variables, and heap |
| **`$2000 - $3FFF`** | **Hi-Res Graphics Screen Page 1 (HGR1)** |
| **`$4000 - $5FFF`** | **Hi-Res Graphics Screen Page 2 (HGR2) / Source Script Buffer (`srccode`)** |
| **`$6000 - $95FF`** | **Free RAM / User Heap Memory Space** |
| **`$9600 - $BFFF`** | **DOS 3.3 / ProDOS Kernel & Disk File Buffers** |
| **`$C000 - $C0FF`** | **Hardware MMIO (Softswitches, Keyboard, Speaker, Video Modes)** |
| **`$C100 - $CFFF`** | **Peripheral Card Expansion ROMs (Slots 1 through 7)** |
| **`$D000 - $FFFF`** | **Applesoft BASIC ROM & System Monitor ROM / Language Card RAM** |

---

## ⚡ 3. Hardware MMIO Reference (`$C000 - $C0FF`)

Reads and writes to hardware softswitches are performed using standard prefix pointer syntax:

```cxc
// 1. Read Keyboard: bit 7 set if key pressed
b:key = *b:$C000;
if (key >= 128) {
    // Clear keyboard strobe
    *b:$C010 = 0;
}

// 2. Click Apple II Speaker (toggles speaker diaphragm on each read or write)
*b:$C030 = 0;

// 3. Video Mode Softswitches
*b:$C050 = 0; // Select Graphics Mode
*b:$C051 = 0; // Select Text Mode
*b:$C052 = 0; // Select Full-Screen Graphics
*b:$C053 = 0; // Select Mixed Mode (4 lines of text at bottom)
*b:$C054 = 0; // Select Page 1 Display Buffer
*b:$C055 = 0; // Select Page 2 Display Buffer
*b:$C056 = 0; // Select Lo-Res Mode
*b:$C057 = 0; // Select Hi-Res Mode
```

---

## ⚠️ 4. Critical Warnings: Sensitive Memory Zones

Because native memory access bypasses protective layers, developers must observe the following precautions:

> [!WARNING]
> **Zero-Page Scratch Allocation (`$00 - $FF`)**:
> CxC requires only 3 16-bit word pairs (6 bytes total) in Zero Page for runtime scratch (`zp_ptr`, `zp_scratch0`, and `zp_scratch1`). These locations are fully configurable via the `@zp` source directive or `-zp` CLI flag (e.g., `@zp $04` or `-zp $06,$1A,$FE`). Ensure your chosen locations do not overlap with hardware registers or OS vectors on your specific platform.

> [!CAUTION]
> **Hardware Stack Corruption (`$0100 - $01FF`)**:
> Direct writes into Page 1 overwrite return addresses pushed by `JSR` and the 6502 CPU stack pointer. An inadvertent write to `$0100..$01FF` will cause an instant crash upon the next `RTS`.

> [!NOTE]
> **Interpreter & Script Overlap (`srccode` at `$4000`)**:
> When using `cxci.cxc` (the in-memory interpreter), the source script resides at `$4000`. Storing data into `$4000..$4FFF` will overwrite the script during execution.

---

## 📦 5. The In-Memory App Suite (`apps/`)

All apps operate strictly in-memory with **zero file I/O** and **zero library/import overhead**:

| Application | File | Mode | Role |
| :--- | :--- | :--- | :--- |
| **`cxc`** | `apps/cxc.cxc` | Compiler | Rapid, baseline in-memory compiler. Reads `srccode` (`$4000`) and emits native 65C02 machine code into `emitcode` (`$0800`). |
| **`cxco`** | `apps/cxco.cxc` | Compiler | Multi-pass optimizing in-memory compiler. Emits 65C02 code and executes an in-place peephole optimization pass (eliminating redundant loads, transfers, and tail-calls). |
| **`cxci`** | `apps/cxci.cxc` | Interpreter | Interactive, diagnostic in-memory interpreter. Directly executes scripts token-by-token with variable tracking, call stacks, and loop control without emitting machine code. |
