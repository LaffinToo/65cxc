// =============================================================================
// cxc_target_6502.c -- Dedicated MOS 6502 & 65C02 Native Emitter for CxC
// =============================================================================
// Author: Luis Espinoza (Laffin) <laffintoo@gmail.com>
// Target: MOS 6502 / 65C02 Architecture (Apple II, Commodore 64, Bare Metal)
// Architecture: Table-driven micro-step emitter with RAM packet frame &
//               4-byte Zero-Page micro-leasing over 256-bit reservation mask
// =============================================================================

#include "cxc_target_6502.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * 65C02 Addressing Modes & 256-Element Opcode Table
 * ========================================================================= */

typedef enum {
  M65_AM_IMP = 0, /* Implied (1 byte) */
  M65_AM_ACC,     /* Accumulator A (1 byte) */
  M65_AM_IMM,     /* Immediate #val (2 bytes) */
  M65_AM_ZP,      /* Zero Page $zp (2 bytes) */
  M65_AM_ZPX,     /* Zero Page $zp,X (2 bytes) */
  M65_AM_ZPY,     /* Zero Page $zp,Y (2 bytes) */
  M65_AM_ABS,     /* Absolute $addr (3 bytes) */
  M65_AM_ABSX,    /* Absolute $addr,X (3 bytes) */
  M65_AM_ABSY,    /* Absolute $addr,Y (3 bytes) */
  M65_AM_INDX,    /* ($zp,X) (2 bytes) */
  M65_AM_INDY,    /* ($zp),Y (2 bytes) */
  M65_AM_ZPI,     /* ($zp) (2 bytes) */
  M65_AM_IND,     /* ($addr) (3 bytes) */
  M65_AM_IAX,     /* ($addr,X) (3 bytes) */
  M65_AM_REL,     /* Relative branch (2 bytes) */
  M65_AM_BITREL   /* Bit branch (3 bytes) */
} M65_AddrMode;

typedef struct {
  const char *mnemonic;
  uint8_t mode;
  uint8_t bytes;
} M65_OpInfo;

static const M65_OpInfo g_65_opcodes[256] = {
    [0x00] = {"BRK", M65_AM_IMP, 1},  [0x01] = {"ORA", M65_AM_INDX, 2},
    [0x04] = {"TSB", M65_AM_ZP, 2},   [0x05] = {"ORA", M65_AM_ZP, 2},
    [0x06] = {"ASL", M65_AM_ZP, 2},   [0x08] = {"PHP", M65_AM_IMP, 1},
    [0x09] = {"ORA", M65_AM_IMM, 2},  [0x0A] = {"ASL", M65_AM_ACC, 1},
    [0x0C] = {"TSB", M65_AM_ABS, 3},  [0x0D] = {"ORA", M65_AM_ABS, 3},
    [0x0E] = {"ASL", M65_AM_ABS, 3},  [0x10] = {"BPL", M65_AM_REL, 2},
    [0x11] = {"ORA", M65_AM_INDY, 2}, [0x12] = {"ORA", M65_AM_ZPI, 2},
    [0x14] = {"TRB", M65_AM_ZP, 2},   [0x15] = {"ORA", M65_AM_ZPX, 2},
    [0x16] = {"ASL", M65_AM_ZPX, 2},  [0x18] = {"CLC", M65_AM_IMP, 1},
    [0x19] = {"ORA", M65_AM_ABSY, 3}, [0x1A] = {"INC", M65_AM_ACC, 1},
    [0x1C] = {"TRB", M65_AM_ABS, 3},  [0x1D] = {"ORA", M65_AM_ABSX, 3},
    [0x1E] = {"ASL", M65_AM_ABSX, 3}, [0x20] = {"JSR", M65_AM_ABS, 3},
    [0x21] = {"AND", M65_AM_INDX, 2}, [0x24] = {"BIT", M65_AM_ZP, 2},
    [0x25] = {"AND", M65_AM_ZP, 2},   [0x26] = {"ROL", M65_AM_ZP, 2},
    [0x28] = {"PLP", M65_AM_IMP, 1},  [0x29] = {"AND", M65_AM_IMM, 2},
    [0x2A] = {"ROL", M65_AM_ACC, 1},  [0x2C] = {"BIT", M65_AM_ABS, 3},
    [0x2D] = {"AND", M65_AM_ABS, 3},  [0x2E] = {"ROL", M65_AM_ABS, 3},
    [0x30] = {"BMI", M65_AM_REL, 2},  [0x31] = {"AND", M65_AM_INDY, 2},
    [0x32] = {"AND", M65_AM_ZPI, 2},  [0x34] = {"BIT", M65_AM_ZPX, 2},
    [0x35] = {"AND", M65_AM_ZPX, 2},  [0x36] = {"ROL", M65_AM_ZPX, 2},
    [0x38] = {"SEC", M65_AM_IMP, 1},  [0x39] = {"AND", M65_AM_ABSY, 3},
    [0x3A] = {"DEC", M65_AM_ACC, 1},  [0x3C] = {"BIT", M65_AM_ABSX, 3},
    [0x3D] = {"AND", M65_AM_ABSX, 3}, [0x3E] = {"ROL", M65_AM_ABSX, 3},
    [0x40] = {"RTI", M65_AM_IMP, 1},  [0x41] = {"EOR", M65_AM_INDX, 2},
    [0x45] = {"EOR", M65_AM_ZP, 2},   [0x46] = {"LSR", M65_AM_ZP, 2},
    [0x48] = {"PHA", M65_AM_IMP, 1},  [0x49] = {"EOR", M65_AM_IMM, 2},
    [0x4A] = {"LSR", M65_AM_ACC, 1},  [0x4C] = {"JMP", M65_AM_ABS, 3},
    [0x4D] = {"EOR", M65_AM_ABS, 3},  [0x4E] = {"LSR", M65_AM_ABS, 3},
    [0x50] = {"BVC", M65_AM_REL, 2},  [0x51] = {"EOR", M65_AM_INDY, 2},
    [0x52] = {"EOR", M65_AM_ZPI, 2},  [0x55] = {"EOR", M65_AM_ZPX, 2},
    [0x56] = {"LSR", M65_AM_ZPX, 2},  [0x58] = {"CLI", M65_AM_IMP, 1},
    [0x59] = {"EOR", M65_AM_ABSY, 3}, [0x5A] = {"PHY", M65_AM_IMP, 1},
    [0x5D] = {"EOR", M65_AM_ABSX, 3}, [0x5E] = {"LSR", M65_AM_ABSX, 3},
    [0x60] = {"RTS", M65_AM_IMP, 1},  [0x61] = {"ADC", M65_AM_INDX, 2},
    [0x64] = {"STZ", M65_AM_ZP, 2},   [0x65] = {"ADC", M65_AM_ZP, 2},
    [0x66] = {"ROR", M65_AM_ZP, 2},   [0x68] = {"PLA", M65_AM_IMP, 1},
    [0x69] = {"ADC", M65_AM_IMM, 2},  [0x6A] = {"ROR", M65_AM_ACC, 1},
    [0x6C] = {"JMP", M65_AM_IND, 3},  [0x6D] = {"ADC", M65_AM_ABS, 3},
    [0x6E] = {"ROR", M65_AM_ABS, 3},  [0x70] = {"BVS", M65_AM_REL, 2},
    [0x71] = {"ADC", M65_AM_INDY, 2}, [0x72] = {"ADC", M65_AM_ZPI, 2},
    [0x74] = {"STZ", M65_AM_ZPX, 2},  [0x75] = {"ADC", M65_AM_ZPX, 2},
    [0x76] = {"ROR", M65_AM_ZPX, 2},  [0x78] = {"SEI", M65_AM_IMP, 1},
    [0x79] = {"ADC", M65_AM_ABSY, 3}, [0x7A] = {"PLY", M65_AM_IMP, 1},
    [0x7C] = {"JMP", M65_AM_IAX, 3},  [0x7D] = {"ADC", M65_AM_ABSX, 3},
    [0x7E] = {"ROR", M65_AM_ABSX, 3}, [0x80] = {"BRA", M65_AM_REL, 2},
    [0x81] = {"STA", M65_AM_INDX, 2}, [0x84] = {"STY", M65_AM_ZP, 2},
    [0x85] = {"STA", M65_AM_ZP, 2},   [0x86] = {"STX", M65_AM_ZP, 2},
    [0x88] = {"DEY", M65_AM_IMP, 1},  [0x89] = {"BIT", M65_AM_IMM, 2},
    [0x8A] = {"TXA", M65_AM_IMP, 1},  [0x8C] = {"STY", M65_AM_ABS, 3},
    [0x8D] = {"STA", M65_AM_ABS, 3},  [0x8E] = {"STX", M65_AM_ABS, 3},
    [0x90] = {"BCC", M65_AM_REL, 2},  [0x91] = {"STA", M65_AM_INDY, 2},
    [0x92] = {"STA", M65_AM_ZPI, 2},  [0x94] = {"STY", M65_AM_ZPX, 2},
    [0x95] = {"STA", M65_AM_ZPX, 2},  [0x96] = {"STX", M65_AM_ZPY, 2},
    [0x98] = {"TYA", M65_AM_IMP, 1},  [0x99] = {"STA", M65_AM_ABSY, 3},
    [0x9A] = {"TXS", M65_AM_IMP, 1},  [0x9C] = {"STZ", M65_AM_ABS, 3},
    [0x9D] = {"STA", M65_AM_ABSX, 3}, [0x9E] = {"STZ", M65_AM_ABSX, 3},
    [0xA0] = {"LDY", M65_AM_IMM, 2},  [0xA1] = {"LDA", M65_AM_INDX, 2},
    [0xA2] = {"LDX", M65_AM_IMM, 2},  [0xA4] = {"LDY", M65_AM_ZP, 2},
    [0xA5] = {"LDA", M65_AM_ZP, 2},   [0xA6] = {"LDX", M65_AM_ZP, 2},
    [0xA8] = {"TAY", M65_AM_IMP, 1},  [0xA9] = {"LDA", M65_AM_IMM, 2},
    [0xAA] = {"TAX", M65_AM_IMP, 1},  [0xAC] = {"LDY", M65_AM_ABS, 3},
    [0xAD] = {"LDA", M65_AM_ABS, 3},  [0xAE] = {"LDX", M65_AM_ABS, 3},
    [0xB0] = {"BCS", M65_AM_REL, 2},  [0xB1] = {"LDA", M65_AM_INDY, 2},
    [0xB2] = {"LDA", M65_AM_ZPI, 2},  [0xB4] = {"LDY", M65_AM_ZPX, 2},
    [0xB5] = {"LDA", M65_AM_ZPX, 2},  [0xB6] = {"LDX", M65_AM_ZPY, 2},
    [0xB8] = {"CLV", M65_AM_IMP, 1},  [0xB9] = {"LDA", M65_AM_ABSY, 3},
    [0xBA] = {"TSX", M65_AM_IMP, 1},  [0xBC] = {"LDY", M65_AM_ABSX, 3},
    [0xBD] = {"LDA", M65_AM_ABSX, 3}, [0xBE] = {"LDX", M65_AM_ABSY, 3},
    [0xC0] = {"CPY", M65_AM_IMM, 2},  [0xC1] = {"CMP", M65_AM_INDX, 2},
    [0xC4] = {"CPY", M65_AM_ZP, 2},   [0xC5] = {"CMP", M65_AM_ZP, 2},
    [0xC6] = {"DEC", M65_AM_ZP, 2},   [0xC8] = {"INY", M65_AM_IMP, 1},
    [0xC9] = {"CMP", M65_AM_IMM, 2},  [0xCA] = {"DEX", M65_AM_IMP, 1},
    [0xCC] = {"CPY", M65_AM_ABS, 3},  [0xCD] = {"CMP", M65_AM_ABS, 3},
    [0xCE] = {"DEC", M65_AM_ABS, 3},  [0xD0] = {"BNE", M65_AM_REL, 2},
    [0xD1] = {"CMP", M65_AM_INDY, 2}, [0xD2] = {"CMP", M65_AM_ZPI, 2},
    [0xD5] = {"CMP", M65_AM_ZPX, 2},  [0xD6] = {"DEC", M65_AM_ZPX, 2},
    [0xD8] = {"CLD", M65_AM_IMP, 1},  [0xD9] = {"CMP", M65_AM_ABSY, 3},
    [0xDA] = {"PHX", M65_AM_IMP, 1},  [0xDD] = {"CMP", M65_AM_ABSX, 3},
    [0xDE] = {"DEC", M65_AM_ABSX, 3}, [0xE0] = {"CPX", M65_AM_IMM, 2},
    [0xE1] = {"SBC", M65_AM_INDX, 2}, [0xE4] = {"CPX", M65_AM_ZP, 2},
    [0xE5] = {"SBC", M65_AM_ZP, 2},   [0xE6] = {"INC", M65_AM_ZP, 2},
    [0xE8] = {"INX", M65_AM_IMP, 1},  [0xE9] = {"SBC", M65_AM_IMM, 2},
    [0xEA] = {"NOP", M65_AM_IMP, 1},  [0xEC] = {"CPX", M65_AM_ABS, 3},
    [0xED] = {"SBC", M65_AM_ABS, 3},  [0xEE] = {"INC", M65_AM_ABS, 3},
    [0xF0] = {"BEQ", M65_AM_REL, 2},  [0xF1] = {"SBC", M65_AM_INDY, 2},
    [0xF2] = {"SBC", M65_AM_ZPI, 2},  [0xF5] = {"SBC", M65_AM_ZPX, 2},
    [0xF6] = {"INC", M65_AM_ZPX, 2},  [0xF8] = {"SED", M65_AM_IMP, 1},
    [0xF9] = {"SBC", M65_AM_ABSY, 3}, [0xFA] = {"PLX", M65_AM_IMP, 1},
    [0xFD] = {"SBC", M65_AM_ABSX, 3}, [0xFE] = {"INC", M65_AM_ABSX, 3}};

/* =========================================================================
 * Operand Tagging & Resolvers
 * ========================================================================= */

#define ARG_T_LO(idx) (0x10000 | ((idx) * 2))
#define ARG_T_HI(idx) (0x10000 | (((idx) * 2) + 1))
#define ARG_R_LO(idx) (0x20000 | ((idx) * 2))
#define ARG_R_HI(idx) (0x20000 | (((idx) * 2) + 1))
#define ARG_R_OFF(offset) (0x30000 | ((offset) & 0xFFFF))
#define ARG_IMM_LO(val) (0x40000 | ((val) & 0xFFFF))
#define ARG_IMM_HI(val) (0x50000 | ((val) & 0xFFFF))
#define ARG_LABEL(target) (0x60000 | ((target) & 0xFFFF))
#define ARG_STR_LO(s_idx) (0x70000 | ((s_idx) & 0xFFFF))
#define ARG_STR_HI(s_idx) (0x80000 | ((s_idx) & 0xFFFF))
#define ARG_ZP_PTR_LO (0x90000 | 0)
#define ARG_ZP_PTR_HI (0x90000 | 1)
#define ARG_ZP_SCR_LO (0x90000 | 2)
#define ARG_ZP_SCR_HI (0x90000 | 3)
#define ARG_TBL(f_idx, del) (0xA0000 | (((del) & 0xFF) << 8) | ((f_idx) & 0xFF))
#define ARG_LABEL_LO(target) (0xB0000 | ((target) & 0xFFFF))
#define ARG_LABEL_HI(target) (0xC0000 | ((target) & 0xFFFF))
#define ARG_RTS_TRAMP (0xD0000)

typedef enum { EMIT_ASM, EMIT_BIN, EMIT_LEN } EmitMode;

typedef struct {
  EmitMode mode;
  FILE *fp;
  uint8_t *bin;
  size_t sz;
  size_t cap;   /* bin capacity; writes at/past cap latch overflow */
  int overflow; /* latched write-past-cap; caller fails loudly */

  const CxCProgram *prog;
  const uint16_t *label_addrs;
  const uint16_t *str_offsets;
  const uint16_t *tbl_offsets;
  uint16_t load_addr;
  uint16_t str_base;
  uint16_t pkt_base;      /* Resident RAM CX_Context_Tier1 packet frame */
  uint16_t eval_base;     /* Resident RAM temporary evaluation frame */
  uint8_t zp_ptr;         /* 2-byte ZP indirect pointer */
  uint8_t zp_t0;          /* 2-byte ZP eval scratch t0 */
  uint8_t zp_t1;          /* 2-byte ZP eval scratch t1 */
  uint8_t used_eval_mask; /* Bitmask of t0..t7 slots actually referenced */
  int ip;
} CxCEmitter;

/* Promote Zero-Page opcodes to 16-bit Absolute opcodes when addressing RAM
 * frame */
static uint8_t promote_zp_to_abs(uint8_t op) {
  if (op == 0x64)
    return 0x9C; /* STZ zp -> STZ abs */
  if (op == 0x74)
    return 0x9E; /* STZ zp,X -> STZ abs,X */
  const M65_OpInfo *info = &g_65_opcodes[op];
  if (info->mode == M65_AM_ZP || info->mode == M65_AM_ZPX) {
    uint8_t promoted = (uint8_t)(op | 0x08u);
    if (g_65_opcodes[promoted].mnemonic != NULL) {
      return promoted;
    }
  }
  return op;
}

static uint16_t get_packet_frame_size(const CxCProgram *prog) {
  uint16_t sz = prog ? prog->packet.total_size : 0;
  if (sz & 1)
    sz++;
  return sz;
}

static uint8_t resolve_arg_byte(const CxCEmitter *e, int32_t arg,
                                uint8_t mode) {
  if (mode == M65_AM_REL) {
    if ((arg & 0xF0000) == 0x60000) {
      uint16_t target_ip = (uint16_t)(arg & 0xFFFF);
      uint16_t target_addr = (e->label_addrs && target_ip < e->prog->code_len)
                                 ? e->label_addrs[target_ip]
                                 : e->load_addr;
      uint16_t cur_pc = e->load_addr + (uint16_t)e->sz + 1;
      int16_t diff = (int16_t)(target_addr - cur_pc);
      return (uint8_t)(diff & 0xFF);
    }
    return (uint8_t)(arg & 0xFF);
  }
  if ((arg & 0xF0000) == 0x10000) {
    int sub = arg & 0x03;
    if (sub == 0)
      return e->zp_t0;
    if (sub == 1)
      return (uint8_t)(e->zp_t0 + 1);
    if (sub == 2)
      return e->zp_t1;
    if (sub == 3)
      return (uint8_t)(e->zp_t1 + 1);
  }
  if ((arg & 0xF0000) == 0x90000) {
    int sub = arg & 0xFFFF;
    if (sub == 0)
      return e->zp_ptr;
    if (sub == 1)
      return (uint8_t)(e->zp_ptr + 1);
    if (sub == 2)
      return e->zp_t0;
    if (sub == 3)
      return (uint8_t)(e->zp_t0 + 1);
  }
  if ((arg & 0xF0000) == 0x40000) {
    return (uint8_t)(arg & 0xFF);
  }
  if ((arg & 0xF0000) == 0x50000) {
    return (uint8_t)((arg >> 8) & 0xFF);
  }
  if ((arg & 0xF0000) == 0x70000) {
    int s_idx = arg & 0xFFFF;
    uint16_t s_addr = (e->str_offsets && s_idx < e->prog->str_count)
                          ? e->str_offsets[s_idx]
                          : e->str_base;
    return (uint8_t)(s_addr & 0xFF);
  }
  if ((arg & 0xF0000) == 0x80000) {
    int s_idx = arg & 0xFFFF;
    uint16_t s_addr = (e->str_offsets && s_idx < e->prog->str_count)
                          ? e->str_offsets[s_idx]
                          : e->str_base;
    return (uint8_t)((s_addr >> 8) & 0xFF);
  }
  if ((arg & 0xF0000) == 0xB0000) {
    uint16_t target_ip = (uint16_t)(arg & 0xFFFF);
    uint16_t target_addr = (e->label_addrs && target_ip < e->prog->code_len)
                               ? e->label_addrs[target_ip]
                               : e->load_addr;
    return (uint8_t)(target_addr & 0xFF);
  }
  if ((arg & 0xF0000) == 0xC0000) {
    uint16_t target_ip = (uint16_t)(arg & 0xFFFF);
    uint16_t target_addr = (e->label_addrs && target_ip < e->prog->code_len)
                               ? e->label_addrs[target_ip]
                               : e->load_addr;
    return (uint8_t)((target_addr >> 8) & 0xFF);
  }
  if ((arg & 0xF0000) == 0xA0000) {
    int f_idx = arg & 0xFF;
    int delta = (arg >> 8) & 0xFF;
    uint16_t addr = (uint16_t)((e->tbl_offsets && f_idx < CXC_MAX_PACKET_FIELDS
                                    ? e->tbl_offsets[f_idx]
                                    : 0) +
                               delta);
    return (uint8_t)(addr & 0xFF);
  }
  return (uint8_t)(arg & 0xFF);
}

static uint16_t resolve_arg_word(const CxCEmitter *e, int32_t arg) {
  if ((arg & 0xF0000) == 0x10000) {
    int sub = arg & 0x03;
    if (sub < 2)
      return e->zp_t0;
    return e->zp_t1;
  }
  if ((arg & 0xF0000) == 0x20000) {
    return (uint16_t)(e->pkt_base + (arg & 0xFFFF));
  }
  if ((arg & 0xF0000) == 0x30000) {
    return (uint16_t)(e->pkt_base + (arg & 0xFFFF));
  }
  if ((arg & 0xF0000) == 0x60000) {
    uint16_t target_ip = (uint16_t)(arg & 0xFFFF);
    return (e->label_addrs && target_ip < e->prog->code_len)
               ? e->label_addrs[target_ip]
               : e->load_addr;
  }
  if ((arg & 0xF0000) == 0xD0000) {
    return (uint16_t)(e->load_addr + 3);
  }
  if ((arg & 0xF0000) == 0xA0000) {
    int f_idx = arg & 0xFF;
    int delta = (arg >> 8) & 0xFF;
    return (uint16_t)((e->tbl_offsets && f_idx < CXC_MAX_PACKET_FIELDS
                           ? e->tbl_offsets[f_idx]
                           : 0) +
                      delta);
  }
  return (uint16_t)(arg & 0xFFFF);
}

static void format_step_asm(const CxCEmitter *e, int32_t arg,
                            const M65_OpInfo *info) {
  FILE *fp = e->fp;
  const char *mnem = info->mnemonic ? info->mnemonic : "???";

  switch (info->mode) {
  case M65_AM_IMP:
    fprintf(fp, "        %s\n", mnem);
    break;
  case M65_AM_ACC:
    fprintf(fp, "        %s     A\n", mnem);
    break;
  case M65_AM_IMM:
    if ((arg & 0xF0000) == 0x40000) {
      fprintf(fp, "        %-7s #<%d\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0x50000) {
      fprintf(fp, "        %-7s #>%d\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0x70000) {
      fprintf(fp, "        %-7s #<STR_%04X\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0x80000) {
      fprintf(fp, "        %-7s #>STR_%04X\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0xB0000) {
      fprintf(fp, "        %-7s #<L_%04X\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0xC0000) {
      fprintf(fp, "        %-7s #>L_%04X\n", mnem, arg & 0xFFFF);
    } else {
      fprintf(fp, "        %-7s #%d\n", mnem, arg & 0xFF);
    }
    break;
  case M65_AM_ZP:
    if ((arg & 0xF0000) == 0x10000) {
      int t = (arg & 0xFFFF) / 2;
      int hi = (arg & 1);
      fprintf(fp, "        %-7s t%d%s\n", mnem, t, hi ? "h" : "");
    } else if ((arg & 0xF0000) == 0x90000) {
      int sub = arg & 0xFFFF;
      const char *zname = (sub == 0)   ? "zp_ptr"
                          : (sub == 1) ? "zp_ptr_h"
                          : (sub == 2) ? "zp_scratch"
                                       : "zp_scr_h";
      fprintf(fp, "        %-7s %s\n", mnem, zname);
    } else {
      fprintf(fp, "        %-7s $%02X\n", mnem, (uint8_t)arg);
    }
    break;
  case M65_AM_INDY:
    if ((arg & 0xF0000) == 0x90000) {
      fprintf(fp, "        %-7s (zp_ptr), Y\n", mnem);
    } else {
      fprintf(fp, "        %-7s ($%02X), Y\n", mnem, (uint8_t)arg);
    }
    break;
  case M65_AM_ZPI:
    if ((arg & 0xF0000) == 0x90000) {
      fprintf(fp, "        %-7s (zp_ptr)\n", mnem);
    } else {
      fprintf(fp, "        %-7s ($%02X)\n", mnem, (uint8_t)arg);
    }
    break;
  case M65_AM_ABS:
    if ((arg & 0xF0000) == 0xA0000) {
      int f_idx = arg & 0xFF;
      int delta = (arg >> 8) & 0xFF;
      if (delta == 0) {
        fprintf(fp, "        %-7s TBL_%s\n", mnem,
                e->prog->packet.fields[f_idx].name);
      } else {
        fprintf(fp, "        %-7s TBL_%s + %d\n", mnem,
                e->prog->packet.fields[f_idx].name, delta);
      }
    } else if ((arg & 0xF0000) == 0x10000) {
      int t = (arg & 0xFFFF) / 2;
      bool is_hi = (arg & 1) != 0;
      fprintf(fp, "        %-7s t%d%s\n", mnem, t, is_hi ? "h" : "");
    } else if ((arg & 0xF0000) == 0x20000) {
      int r = (arg & 0xFFFF) / 2;
      bool is_hi = (arg & 1) != 0;
      fprintf(fp, "        %-7s r%d%s\n", mnem, r, is_hi ? "h" : "");
    } else if ((arg & 0xF0000) == 0x30000) {
      fprintf(fp, "        %-7s pkt_base + %d\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0x60000) {
      fprintf(fp, "        %-7s L_%04X\n", mnem, arg & 0xFFFF);
    } else if ((arg & 0xF0000) == 0xD0000) {
      fprintf(fp, "        %-7s rts_tramp\n", mnem);
    } else {
      fprintf(fp, "        %-7s $%04X\n", mnem, (uint16_t)arg);
    }
    break;
  case M65_AM_ABSX:
    if ((arg & 0xF0000) == 0xA0000) {
      int f_idx = arg & 0xFF;
      int delta = (arg >> 8) & 0xFF;
      if (delta == 0) {
        fprintf(fp, "        %-7s TBL_%s, X\n", mnem,
                e->prog->packet.fields[f_idx].name);
      } else {
        fprintf(fp, "        %-7s TBL_%s + %d, X\n", mnem,
                e->prog->packet.fields[f_idx].name, delta);
      }
    } else if ((arg & 0xF0000) == 0x30000) {
      fprintf(fp, "        %-7s pkt_base + %d, X\n", mnem, arg & 0xFFFF);
    } else {
      fprintf(fp, "        %-7s $%04X, X\n", mnem, (uint16_t)arg);
    }
    break;
  case M65_AM_REL:
    if ((arg & 0xF0000) == 0x60000) {
      fprintf(fp, "        %-7s L_%04X\n", mnem, arg & 0xFFFF);
    } else {
      fprintf(fp, "        %-7s *+%d\n", mnem, (int8_t)(arg & 0xFF) + 2);
    }
    break;
  default:
    fprintf(fp, "        %-7s $%02X\n", mnem, (uint8_t)arg);
    break;
  }
}

static void emit_step(CxCEmitter *e, uint8_t op, int32_t arg) {
  uint32_t tag = (uint32_t)(arg & 0xF0000);
  if (tag == 0x10000) {
    int t_idx = (arg & 0xFFFF) / 2;
    if (t_idx >= 0 && t_idx < 8) {
      e->used_eval_mask |= (uint8_t)(1u << t_idx);
    }
  }
  /* NOTE: 0x10000 (t-regs) live in ZP at zp_t0/zp_t1 -- promoting them to ABS
   * wastes 1 byte + 1 cycle per access for no benefit, and the asm listing
   * (which prints the ZP form) then understates the binary. Only genuinely
   * non-ZP tags need promotion: r-file 0x20000, packet 0x30000, tables 0xA0000.
   * Rockwell bit ops (RMB/SMB/BBR/BBS) have no ABS form and are never promoted
   * (promote_zp_to_abs rejects them via the mnemonic check). */
  if (tag == 0x20000 || tag == 0x30000 || tag == 0xA0000) {
    op = promote_zp_to_abs(op);
  }

  const M65_OpInfo *info = &g_65_opcodes[op];
  uint8_t bytes = info->bytes ? info->bytes : 1;

  if (e->mode == EMIT_LEN) {
    e->sz += bytes;
    return;
  }
  if (e->mode == EMIT_BIN) {
    if (e->cap && e->sz >= e->cap)
      e->overflow = 1;
    if (e->bin && !e->overflow)
      e->bin[e->sz] = op;
    e->sz++;
    if (bytes == 2) {
      uint8_t b8 = resolve_arg_byte(e, arg, info->mode);
      if (e->cap && e->sz >= e->cap)
        e->overflow = 1;
      if (e->bin && !e->overflow)
        e->bin[e->sz] = b8;
      e->sz++;
    } else if (bytes == 3) {
      uint16_t b16 = resolve_arg_word(e, arg);
      if (e->cap && e->sz + 1 >= e->cap)
        e->overflow = 1;
      if (e->bin && !e->overflow) {
        e->bin[e->sz] = (uint8_t)(b16 & 0xFF);
        e->bin[e->sz + 1] = (uint8_t)((b16 >> 8) & 0xFF);
      }
      e->sz += 2;
    }
    return;
  }
  if (e->mode == EMIT_ASM && e->fp) {
    format_step_asm(e, arg, info);
  }
}

/* =========================================================================
 * IR Opcode Micro-Step Routines
 * ========================================================================= */

typedef void (*IRStepHandler)(CxCEmitter *e, const CxCInstr *in);

static void ir_nop(CxCEmitter *e, const CxCInstr *in) {
  (void)in;
  emit_step(e, 0xEA, 0); // NOP
}

static void ir_load_imm(CxCEmitter *e, const CxCInstr *in) {
  if (in->r_src == 1) {
    emit_step(e, 0xA9, ARG_LABEL_LO(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA9, ARG_LABEL_HI(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  } else {
    emit_step(e, 0xA9, ARG_IMM_LO(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA9, ARG_IMM_HI(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  }
}

static void emit_zero_mem(CxCEmitter *e, int32_t arg) {
  if (e->prog->cpu_model == 1) {
    emit_step(e, 0xA9, 0);   /* LDA #$00 */
    emit_step(e, 0x85, arg); /* STA arg */
  } else {
    emit_step(e, 0x64, arg); /* STZ arg */
  }
}

static int find_field_index_by_offset(const CxCProgram *prog, uint16_t offset,
                                      int *out_delta) {
  if (!prog)
    return -1;
  for (int i = 0; i < prog->packet.field_count; i++) {
    if (prog->packet.fields[i].offset == offset) {
      if (out_delta)
        *out_delta = 0;
      return i;
    }
  }
  for (int i = 0; i < prog->packet.field_count; i++) {
    const CxCPacketField *f = &prog->packet.fields[i];
    int size = f->is_table ? (f->elem_size * f->table_len)
                           : ((f->array_len > 0) ? (f->elem_size * f->array_len)
                                                 : f->elem_size);
    if (size <= 0)
      size = 2;
    if (offset >= f->offset && offset < f->offset + size) {
      if (out_delta)
        *out_delta = (int)(offset - f->offset);
      return i;
    }
  }
  if (out_delta)
    *out_delta = 0;
  return -1;
}

static void ir_load_field(CxCEmitter *e, const CxCInstr *in) {
  int delta = 0;
  int f_idx = find_field_index_by_offset(e->prog, in->imm_or_offset, &delta);
  const CxCPacketField *f =
      (f_idx >= 0) ? &e->prog->packet.fields[f_idx] : NULL;
  bool is_tbl = (f && f->is_table);

  if (is_tbl) {
    emit_step(e, 0xA5, ARG_TBL(f_idx, delta));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    if (in->r_src == 1) {
      emit_zero_mem(e, ARG_T_HI(in->r_dst));
    } else if (in->r_src == 2) {
      emit_step(e, 0x10, 0x04);
      emit_step(e, 0xA9, 0xFF);
      emit_step(e, 0xD0, 0x02);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    } else {
      emit_step(e, 0xA5, ARG_TBL(f_idx, delta + 1));
      emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    }
  } else {
    emit_step(e, 0xA5, ARG_R_OFF(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    if (in->r_src == 1) {
      emit_zero_mem(e, ARG_T_HI(in->r_dst));
    } else if (in->r_src == 2) {
      emit_step(e, 0x10, 0x04);
      emit_step(e, 0xA9, 0xFF);
      emit_step(e, 0xD0, 0x02);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    } else {
      emit_step(e, 0xA5, ARG_R_OFF(in->imm_or_offset + 1));
      emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    }
  }
}

static void ir_store_field(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x85, ARG_R_OFF(in->imm_or_offset));
  if (in->r_src != 1) {
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    emit_step(e, 0x85, ARG_R_OFF(in->imm_or_offset + 1));
  }
}

static void ir_mov(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_add(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x18, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x65, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x65, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_sub(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xE5, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xE5, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_mul_div_mod(CxCEmitter *e, const CxCInstr *in) {
  uint16_t rom_func = (in->opcode == OP_MUL) ? 0xD500 : 0xD540;
  if (in->r_dst == 0 && in->r_src == 1) {
    emit_step(e, 0x20, rom_func);
    if (in->opcode == OP_MOD) {
      emit_step(e, 0xA5, ARG_T_LO(1));
      emit_step(e, 0x85, ARG_T_LO(0));
      emit_step(e, 0xA5, ARG_T_HI(1));
      emit_step(e, 0x85, ARG_T_HI(0));
    }
  } else {
    emit_step(e, 0xA5, ARG_T_LO(0));
    emit_step(e, 0x48, 0);
    emit_step(e, 0xA5, ARG_T_HI(0));
    emit_step(e, 0x48, 0);
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    emit_step(e, 0x85, ARG_T_LO(0));
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    emit_step(e, 0x85, ARG_T_HI(0));
    emit_step(e, 0xA5, ARG_T_LO(in->r_src));
    emit_step(e, 0x85, ARG_T_LO(1));
    emit_step(e, 0xA5, ARG_T_HI(in->r_src));
    emit_step(e, 0x85, ARG_T_HI(1));
    emit_step(e, 0x20, rom_func);
    int res_reg = (in->opcode == OP_MOD) ? 1 : 0;
    emit_step(e, 0xA5, ARG_T_LO(res_reg));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA5, ARG_T_HI(res_reg));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    emit_step(e, 0x68, 0);
    emit_step(e, 0x85, ARG_T_HI(0));
    emit_step(e, 0x68, 0);
    emit_step(e, 0x85, ARG_T_LO(0));
  }
}

static void ir_and(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x25, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x25, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_or(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x05, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x05, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_xor(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x45, ARG_T_LO(in->r_src));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x45, ARG_T_HI(in->r_src));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_not(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x05, ARG_T_HI(in->r_dst));
  emit_step(e, 0xF0, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_shl(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x06, ARG_T_LO(in->r_dst));
  emit_step(e, 0x26, ARG_T_HI(in->r_dst));
}

static void ir_shr(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x46, ARG_T_HI(in->r_dst));
  emit_step(e, 0x66, ARG_T_LO(in->r_dst));
}

static void ir_cmp_eq(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xC5, ARG_T_LO(in->r_src));
  emit_step(e, 0xD0, 0x0A);
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xC5, ARG_T_HI(in->r_src));
  emit_step(e, 0xD0, 0x04);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xD0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_ne(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xC5, ARG_T_LO(in->r_src));
  emit_step(e, 0xD0, 0x0A);
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xC5, ARG_T_HI(in->r_src));
  emit_step(e, 0xD0, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_lt(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xE5, ARG_T_LO(in->r_src));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xE5, ARG_T_HI(in->r_src));
  emit_step(e, 0x90, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_ge(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xE5, ARG_T_LO(in->r_src));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xE5, ARG_T_HI(in->r_src));
  emit_step(e, 0xB0, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_gt(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0xE5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_src));
  emit_step(e, 0xE5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x90, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_le(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0xE5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_src));
  emit_step(e, 0xE5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xB0, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_lts(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xE5, ARG_T_LO(in->r_src));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0xE5, ARG_T_HI(in->r_src));
  emit_step(e, 0x50, 0x02);
  emit_step(e, 0x49, 0x80);
  emit_step(e, 0x30, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_cmp_les(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x38, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0xE5, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA5, ARG_T_HI(in->r_src));
  emit_step(e, 0xE5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x50, 0x02);
  emit_step(e, 0x49, 0x80);
  emit_step(e, 0x10, 0x04);
  emit_step(e, 0xA9, 0x00);
  emit_step(e, (e->prog->cpu_model == 1) ? 0xF0 : 0x80, 0x02);
  emit_step(e, 0xA9, 0x01);
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_jmp(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
}

static void ir_jz(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x05, ARG_T_HI(in->r_dst));
  emit_step(e, 0xD0, 0x03);
  emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
}

static void ir_jnz(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x05, ARG_T_HI(in->r_dst));
  emit_step(e, 0xF0, 0x03);
  emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
}

static void ir_load_elem(CxCEmitter *e, const CxCInstr *in) {
  int delta = 0;
  int f_idx = find_field_index_by_offset(e->prog, in->imm_or_offset, &delta);
  const CxCPacketField *f =
      (f_idx >= 0) ? &e->prog->packet.fields[f_idx] : NULL;
  bool is_tbl = (f && f->is_table);

  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0x0A, 0);
  emit_step(e, 0xAA, 0);
  if (is_tbl) {
    emit_step(e, 0xB5, ARG_TBL(f_idx, delta));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xB5, ARG_TBL(f_idx, delta + 1));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  } else {
    emit_step(e, 0xB5, ARG_R_OFF(in->imm_or_offset));
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xB5, ARG_R_OFF(in->imm_or_offset + 1));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  }
}

static void ir_store_elem(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_src));
  emit_step(e, 0x0A, 0);
  emit_step(e, 0xAA, 0);
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x95, ARG_R_OFF(in->imm_or_offset));
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x95, ARG_R_OFF(in->imm_or_offset + 1));
}

static void ir_load_elem_u8(CxCEmitter *e, const CxCInstr *in) {
  int delta = 0;
  int f_idx = find_field_index_by_offset(e->prog, in->imm_or_offset, &delta);
  const CxCPacketField *f =
      (f_idx >= 0) ? &e->prog->packet.fields[f_idx] : NULL;
  bool is_tbl = (f && f->is_table);

  emit_step(e, 0xA6, ARG_T_LO(in->r_src));
  if (is_tbl) {
    emit_step(e, 0xB5, ARG_TBL(f_idx, delta));
  } else {
    emit_step(e, 0xB5, ARG_R_OFF(in->imm_or_offset));
  }
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_zero_mem(e, ARG_T_HI(in->r_dst));
}

static void ir_store_elem_u8(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA6, ARG_T_LO(in->r_src));
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x95, ARG_R_OFF(in->imm_or_offset));
}

/* Size-Qualified Direct Memory Access (*b:, *w:, *d:) */
static void ir_peek_u8(CxCEmitter *e, const CxCInstr *in) {
  bool direct_a = (in->r_dst == (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A));
  uint8_t dst_reg = in->r_dst & 0x07;
  bool is_sgn = (in->r_dst & 0x20) != 0;
  if (in->r_src == CXC_ADDR_IMM) {
    emit_step(e, 0xAD, in->imm_or_offset);
    if (!direct_a) {
      emit_step(e, 0x85, ARG_T_LO(dst_reg));
      if (is_sgn) {
        emit_step(e, 0x10, 0x04);
        emit_step(e, 0xA9, 0xFF);
        emit_step(e, 0xD0, 0x02);
        emit_step(e, 0xA9, 0x00);
        emit_step(e, 0x85, ARG_T_HI(dst_reg));
      } else {
        emit_zero_mem(e, ARG_T_HI(dst_reg));
      }
    }
  } else {
    /* Lease 2-byte Zero-Page indirect pointer zp_ptr */
    emit_step(e, 0xA5, ARG_T_LO(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    if (e->prog->cpu_model == 1) {
      emit_step(e, 0xA0, 0x00);          /* LDY #$00 */
      emit_step(e, 0xB1, ARG_ZP_PTR_LO); /* LDA (zp_ptr), Y */
    } else {
      emit_step(e, 0xB2, ARG_ZP_PTR_LO); /* LDA (zp_ptr) */
    }
    if (!direct_a) {
      emit_step(e, 0x85, ARG_T_LO(dst_reg));
      if (is_sgn) {
        emit_step(e, 0x10, 0x04);
        emit_step(e, 0xA9, 0xFF);
        emit_step(e, 0xD0, 0x02);
        emit_step(e, 0xA9, 0x00);
        emit_step(e, 0x85, ARG_T_HI(dst_reg));
      } else {
        emit_zero_mem(e, ARG_T_HI(dst_reg));
      }
    }
  }
}

static void ir_peek_u16(CxCEmitter *e, const CxCInstr *in) {
  if (in->r_src == CXC_ADDR_IMM) {
    emit_step(e, 0xAD, in->imm_or_offset);
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xAD, (uint16_t)(in->imm_or_offset + 1));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  } else {
    emit_step(e, 0xA5, ARG_T_LO(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    emit_step(e, 0xA0, 0x00);
    emit_step(e, 0xB1, ARG_ZP_PTR_LO);
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0xC8, 0);
    emit_step(e, 0xB1, ARG_ZP_PTR_LO);
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
  }
}

static void ir_poke_u8(CxCEmitter *e, const CxCInstr *in) {
  bool direct_a = (in->r_dst == (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A));
  if (in->r_src == CXC_ADDR_IMM) {
    if (!direct_a) {
      emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    }
    emit_step(e, 0x8D, in->imm_or_offset);
  } else {
    emit_step(e, 0xA5, ARG_T_LO(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    if (e->prog->cpu_model == 1) {
      emit_step(e, 0xA0, 0x00);          /* LDY #$00 */
      emit_step(e, 0x91, ARG_ZP_PTR_LO); /* STA (zp_ptr), Y */
    } else {
      emit_step(e, 0x92, ARG_ZP_PTR_LO); /* STA (zp_ptr) */
    }
  }
}

static void ir_poke_u16(CxCEmitter *e, const CxCInstr *in) {
  if (in->r_src == CXC_ADDR_IMM) {
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    emit_step(e, 0x8D, in->imm_or_offset);
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    emit_step(e, 0x8D, (uint16_t)(in->imm_or_offset + 1));
  } else {
    emit_step(e, 0xA5, ARG_T_LO(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(in->r_src));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    emit_step(e, 0xA0, 0x00);
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    emit_step(e, 0x91, ARG_ZP_PTR_LO);
    emit_step(e, 0xC8, 0);
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    emit_step(e, 0x91, ARG_ZP_PTR_LO);
  }
}

/* Hardware CPU Register Mapping (_A, _X, _Y, _SP, _AX, _XA, _AY, _YA, _XY, _YX)
 */
static void ir_get_cpureg(CxCEmitter *e, const CxCInstr *in) {
  switch (in->r_src) {
  case CPU_REG_A:
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_zero_mem(e, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_X:
    emit_step(e, 0x86, ARG_T_LO(in->r_dst));
    emit_zero_mem(e, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_Y:
    emit_step(e, 0x84, ARG_T_LO(in->r_dst));
    emit_zero_mem(e, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_SP:
    emit_step(e, 0xBA, 0);
    emit_step(e, 0x86, ARG_T_LO(in->r_dst));
    emit_zero_mem(e, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_AX:
    emit_step(e, 0x86, ARG_T_LO(in->r_dst));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_XA:
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0x86, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_AY:
    emit_step(e, 0x84, ARG_T_LO(in->r_dst));
    emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_YA:
    emit_step(e, 0x85, ARG_T_LO(in->r_dst));
    emit_step(e, 0x84, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_XY:
    emit_step(e, 0x84, ARG_T_LO(in->r_dst));
    emit_step(e, 0x86, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_YX:
    emit_step(e, 0x86, ARG_T_LO(in->r_dst));
    emit_step(e, 0x84, ARG_T_HI(in->r_dst));
    break;
  default:
    break;
  }
}

static void ir_set_cpureg(CxCEmitter *e, const CxCInstr *in) {
  uint8_t lo = (uint8_t)(in->imm_or_offset & 0xFFu);
  uint8_t hi = (uint8_t)((in->imm_or_offset >> 8) & 0xFFu);

  if (in->r_dst == CXC_ADDR_IMM) {
    switch (in->r_src) {
    case CPU_REG_A:
      emit_step(e, 0xA9, lo);
      break;
    case CPU_REG_X:
      emit_step(e, 0xA2, lo);
      break;
    case CPU_REG_Y:
      emit_step(e, 0xA0, lo);
      break;
    case CPU_REG_SP:
      emit_step(e, 0xA2, lo);
      emit_step(e, 0x9A, 0);
      break;
    case CPU_REG_AX:
      emit_step(e, 0xA9, hi);
      emit_step(e, 0xA2, lo);
      break;
    case CPU_REG_XA:
      emit_step(e, 0xA2, hi);
      emit_step(e, 0xA9, lo);
      break;
    case CPU_REG_AY:
      emit_step(e, 0xA9, hi);
      emit_step(e, 0xA0, lo);
      break;
    case CPU_REG_YA:
      emit_step(e, 0xA0, hi);
      emit_step(e, 0xA9, lo);
      break;
    case CPU_REG_XY:
      emit_step(e, 0xA2, hi);
      emit_step(e, 0xA0, lo);
      break;
    case CPU_REG_YX:
      emit_step(e, 0xA0, hi);
      emit_step(e, 0xA2, lo);
      break;
    default:
      break;
    }
    return;
  }

  if (in->r_dst == CXC_CPUREG_INC) {
    bool is_inc = (in->imm_or_offset == 1u);
    switch (in->r_src) {
    case CPU_REG_A:
      if (e->prog->cpu_model == 1) {
        if (is_inc) {
          emit_step(e, 0x18, 0); /* CLC */
          emit_step(e, 0x69, 1); /* ADC #1 */
        } else {
          emit_step(e, 0x38, 0); /* SEC */
          emit_step(e, 0xE9, 1); /* SBC #1 */
        }
      } else {
        emit_step(e, is_inc ? 0x1A : 0x3A, 0);
      }
      break;
    case CPU_REG_X:
      emit_step(e, is_inc ? 0xE8 : 0xCA, 0);
      break;
    case CPU_REG_Y:
      emit_step(e, is_inc ? 0xC8 : 0x88, 0);
      break;
    case CPU_REG_AX:
      if (is_inc) {
        emit_step(e, 0xE8, 0);
        emit_step(e, 0xD0, 0x01);
        if (e->prog->cpu_model == 1) {
          emit_step(e, 0x18, 0);
          emit_step(e, 0x69, 1);
        } else {
          emit_step(e, 0x1A, 0);
        }
      }
      break;
    case CPU_REG_XA:
      if (is_inc) {
        if (e->prog->cpu_model == 1) {
          emit_step(e, 0x18, 0);
          emit_step(e, 0x69, 1);
        } else {
          emit_step(e, 0x1A, 0);
        }
        emit_step(e, 0xD0, 0x01);
        emit_step(e, 0xE8, 0);
      }
      break;
    case CPU_REG_AY:
      if (is_inc) {
        emit_step(e, 0xC8, 0);
        emit_step(e, 0xD0, 0x01);
        if (e->prog->cpu_model == 1) {
          emit_step(e, 0x18, 0);
          emit_step(e, 0x69, 1);
        } else {
          emit_step(e, 0x1A, 0);
        }
      }
      break;
    case CPU_REG_YA:
      if (is_inc) {
        if (e->prog->cpu_model == 1) {
          emit_step(e, 0x18, 0);
          emit_step(e, 0x69, 1);
        } else {
          emit_step(e, 0x1A, 0);
        }
        emit_step(e, 0xD0, 0x01);
        emit_step(e, 0xC8, 0);
      }
      break;
    case CPU_REG_XY:
      if (is_inc) {
        emit_step(e, 0xC8, 0);
        emit_step(e, 0xD0, 0x01);
        emit_step(e, 0xE8, 0);
      }
      break;
    case CPU_REG_YX:
      if (is_inc) {
        emit_step(e, 0xE8, 0);
        emit_step(e, 0xD0, 0x01);
        emit_step(e, 0xC8, 0);
      }
      break;
    default:
      break;
    }
    return;
  }

  if (in->r_dst & CXC_CPUREG_XFER) {
    int s = in->r_dst & 0x7Fu;
    int d = in->r_src;
    if (d == CPU_REG_A && s == CPU_REG_X) {
      emit_step(e, 0x8A, 0);
      return;
    } /* TXA */
    if (d == CPU_REG_X && s == CPU_REG_A) {
      emit_step(e, 0xAA, 0);
      return;
    } /* TAX */
    if (d == CPU_REG_A && s == CPU_REG_Y) {
      emit_step(e, 0x98, 0);
      return;
    } /* TYA */
    if (d == CPU_REG_Y && s == CPU_REG_A) {
      emit_step(e, 0xA8, 0);
      return;
    } /* TAY */
    if (d == CPU_REG_SP && s == CPU_REG_X) {
      emit_step(e, 0x9A, 0);
      return;
    } /* TXS */
    if (d == CPU_REG_X && s == CPU_REG_SP) {
      emit_step(e, 0xBA, 0);
      return;
    } /* TSX */
    if (d == CPU_REG_X && s == CPU_REG_Y) {
      emit_step(e, 0x98, 0);
      emit_step(e, 0xAA, 0);
      return;
    }
    if (d == CPU_REG_Y && s == CPU_REG_X) {
      emit_step(e, 0x8A, 0);
      emit_step(e, 0xA8, 0);
      return;
    }
    if (d == CPU_REG_SP && s == CPU_REG_A) {
      emit_step(e, 0xAA, 0);
      emit_step(e, 0x9A, 0);
      return;
    }
    if (d == CPU_REG_A && s == CPU_REG_SP) {
      emit_step(e, 0xBA, 0);
      emit_step(e, 0x8A, 0);
      return;
    }
    return;
  }

  switch (in->r_src) {
  case CPU_REG_A:
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    break;
  case CPU_REG_X:
    emit_step(e, 0xA6, ARG_T_LO(in->r_dst));
    break;
  case CPU_REG_Y:
    emit_step(e, 0xA4, ARG_T_LO(in->r_dst));
    break;
  case CPU_REG_SP:
    emit_step(e, 0xA6, ARG_T_LO(in->r_dst));
    emit_step(e, 0x9A, 0);
    break;
  case CPU_REG_AX:
    emit_step(e, 0xA6, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_XA:
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA6, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_AY:
    emit_step(e, 0xA4, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_YA:
    emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA4, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_XY:
    emit_step(e, 0xA4, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA6, ARG_T_HI(in->r_dst));
    break;
  case CPU_REG_YX:
    emit_step(e, 0xA6, ARG_T_LO(in->r_dst));
    emit_step(e, 0xA4, ARG_T_HI(in->r_dst));
    break;
  default:
    break;
  }
}

static void ir_load_str(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA9, ARG_STR_LO(in->imm_or_offset));
  emit_step(e, 0x85, ARG_T_LO(in->r_dst));
  emit_step(e, 0xA9, ARG_STR_HI(in->imm_or_offset));
  emit_step(e, 0x85, ARG_T_HI(in->r_dst));
}

static void ir_call_internal(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0x20, ARG_LABEL(in->imm_or_offset));
}

static void ir_call_ind(CxCEmitter *e, const CxCInstr *in) {
  emit_step(e, 0xA5, ARG_T_LO(in->r_dst));
  emit_step(e, 0x85, ARG_ZP_PTR_LO);
  emit_step(e, 0xA5, ARG_T_HI(in->r_dst));
  emit_step(e, 0x85, ARG_ZP_PTR_HI);
  emit_step(e, 0x20, ARG_RTS_TRAMP);
}

static void ir_call_sys(CxCEmitter *e, const CxCInstr *in) {
  bool is_tail = (e->ip + 1 < e->prog->code_len &&
                  e->prog->code[e->ip + 1].opcode == OP_RET);
  uint16_t target = in->imm_or_offset;
  bool arg_in_cpureg = (in->r_src & CXC_CPUREG_XFER) != 0;

  if (target == 0xD014 || target == 0xD000 || target == 0xFDED) {
    if (!arg_in_cpureg) {
      emit_step(e, 0xA5, ARG_T_LO(0));
    }
    emit_step(e, 0x20, target);
  } else if (target == 0xD01C || target == 0xD004 || target == 0xD018 ||
             target == 0xD008 || target == 0xFD0C) {
    emit_step(e, 0x20, target);
    emit_step(e, 0x85, ARG_T_LO(0));
    emit_zero_mem(e, ARG_T_HI(0));
  } else if (target == 0xD010 || target == 0x0016) {
    emit_step(e, 0xA5, ARG_T_LO(0));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(0));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    emit_step(e, 0x20, 0xD010);
  } else if (target == 0xD050 || target == 0xFDDA) {
    if (!arg_in_cpureg) {
      emit_step(e, 0xA5, ARG_T_LO(0));
    }
    emit_step(e, 0x20, target);
  } else if (target == 0xD058) {
    if (!arg_in_cpureg) {
      emit_step(e, 0xA5, ARG_T_HI(0));
      emit_step(e, 0xA4, ARG_T_LO(0));
    }
    emit_step(e, 0x20, 0xD058);
  } else if (target == 0x0017) {
    emit_step(e, 0x20, 0xD580);
  } else if (target == 0x0018) {
    emit_step(e, 0xA5, ARG_T_LO(0));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_T_HI(0));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    emit_step(e, 0x20, 0xD010);
    emit_step(e, 0xA9, 0x0A);
    emit_step(e, 0x20, 0xD014);
  } else if (target == 0x0019) {
    emit_step(e, 0x20, 0xD580);
    emit_step(e, 0xA9, 0x0A);
    emit_step(e, 0x20, 0xD014);
  } else if (target == 0x001A) {
    emit_step(e, 0xA9, 0x0A);
    emit_step(e, 0x20, 0xD014);
  } else {
    emit_step(e, is_tail ? 0x4C : 0x20, target);
  }
}

static void ir_ret(CxCEmitter *e, const CxCInstr *in) {
  (void)in;
  emit_step(e, 0x60, 0); // RTS
}

static void ir_halt(CxCEmitter *e, const CxCInstr *in) {
  (void)in;
  emit_step(e, 0x00, 0); // BRK
}

static void ir_swap(CxCEmitter *e, const CxCInstr *in) {
  if ((in->r_dst & 0x80) && (in->r_src & 0x80)) {
    /* CPU reg <=> CPU reg */
    int r1 = in->r_dst & 0x7F;
    int r2 = in->r_src & 0x7F;
    if ((r1 == CPU_REG_A && r2 == CPU_REG_X) ||
        (r1 == CPU_REG_X && r2 == CPU_REG_A)) {
      if (e->prog->cpu_model == 1) {
        emit_step(e, 0x85, ARG_ZP_SCR_LO); /* STA zp_scratch */
        emit_step(e, 0x8A, 0);             /* TXA */
        emit_step(e, 0xA6, ARG_ZP_SCR_LO); /* LDX zp_scratch */
      } else {
        emit_step(e, 0x48, 0); /* PHA */
        emit_step(e, 0x8A, 0); /* TXA */
        emit_step(e, 0xFA, 0); /* PLX */
      }
    } else if ((r1 == CPU_REG_A && r2 == CPU_REG_Y) ||
               (r1 == CPU_REG_Y && r2 == CPU_REG_A)) {
      if (e->prog->cpu_model == 1) {
        emit_step(e, 0x85, ARG_ZP_SCR_LO); /* STA zp_scratch */
        emit_step(e, 0x98, 0);             /* TYA */
        emit_step(e, 0xA4, ARG_ZP_SCR_LO); /* LDY zp_scratch */
      } else {
        emit_step(e, 0x48, 0); /* PHA */
        emit_step(e, 0x98, 0); /* TYA */
        emit_step(e, 0x7A, 0); /* PLY */
      }
    } else if ((r1 == CPU_REG_X && r2 == CPU_REG_Y) ||
               (r1 == CPU_REG_Y && r2 == CPU_REG_X)) {
      if (e->prog->cpu_model == 1) {
        emit_step(e, 0x86, ARG_ZP_SCR_LO); /* STX zp_scratch */
        emit_step(e, 0x98, 0);             /* TYA */
        emit_step(e, 0xAA, 0);             /* TAX */
        emit_step(e, 0xA4, ARG_ZP_SCR_LO); /* LDY zp_scratch */
      } else {
        emit_step(e, 0xDA, 0); /* PHX */
        emit_step(e, 0x98, 0); /* TYA */
        emit_step(e, 0xAA, 0); /* TAX */
        emit_step(e, 0x7A, 0); /* PLY */
      }
    }
    return;
  }

  if (in->r_dst & 0x80) {
    /* CPU reg <=> Variable */
    int r = in->r_dst & 0x7F;
    uint16_t off = in->imm_or_offset;
    if (r == CPU_REG_A) {
      emit_step(e, 0x48, 0);              /* PHA */
      emit_step(e, 0xA5, ARG_R_OFF(off)); /* LDA pkt_base + off */
      emit_step(e, 0x85, ARG_ZP_SCR_LO);  /* STA zp_scratch */
      emit_step(e, 0x68, 0);              /* PLA */
      emit_step(e, 0x85, ARG_R_OFF(off)); /* STA pkt_base + off */
      emit_step(e, 0xA5, ARG_ZP_SCR_LO);  /* LDA zp_scratch */
    } else if (r == CPU_REG_X) {
      emit_step(e, 0x8A, 0);              /* TXA */
      emit_step(e, 0x48, 0);              /* PHA */
      emit_step(e, 0xA5, ARG_R_OFF(off)); /* LDA pkt_base + off */
      emit_step(e, 0xAA, 0);              /* TAX */
      emit_step(e, 0x68, 0);              /* PLA */
      emit_step(e, 0x85, ARG_R_OFF(off)); /* STA pkt_base + off */
    } else if (r == CPU_REG_Y) {
      emit_step(e, 0x98, 0);              /* TYA */
      emit_step(e, 0x48, 0);              /* PHA */
      emit_step(e, 0xA5, ARG_R_OFF(off)); /* LDA pkt_base + off */
      emit_step(e, 0xA8, 0);              /* TAY */
      emit_step(e, 0x68, 0);              /* PLA */
      emit_step(e, 0x85, ARG_R_OFF(off)); /* STA pkt_base + off */
    }
    return;
  }

  /* Variable <=> Variable */
  bool is_u8 = (in->r_dst == 1);
  uint16_t off1 = (uint16_t)in->r_src;
  uint16_t off2 = in->imm_or_offset;
  emit_step(e, 0xA5, ARG_R_OFF(off1)); /* LDA pkt_base + off1 */
  emit_step(e, 0xA6, ARG_R_OFF(off2)); /* LDX pkt_base + off2 */
  emit_step(e, 0x85, ARG_R_OFF(off2)); /* STA pkt_base + off2 */
  emit_step(e, 0x86, ARG_R_OFF(off1)); /* STX pkt_base + off1 */
  if (!is_u8) {
    emit_step(e, 0xA5, ARG_R_OFF(off1 + 1)); /* LDA pkt_base + off1 + 1 */
    emit_step(e, 0xA6, ARG_R_OFF(off2 + 1)); /* LDX pkt_base + off2 + 1 */
    emit_step(e, 0x85, ARG_R_OFF(off2 + 1)); /* STA pkt_base + off2 + 1 */
    emit_step(e, 0x86, ARG_R_OFF(off1 + 1)); /* STX pkt_base + off1 + 1 */
  }
}

#define OP_COUNT (OP_SWAP + 1)
static const IRStepHandler g_ir_handlers[OP_COUNT] = {
    [OP_NOP] = ir_nop,
    [OP_LOAD_IMM] = ir_load_imm,
    [OP_LOAD_FIELD] = ir_load_field,
    [OP_STORE_FIELD] = ir_store_field,
    [OP_MOV] = ir_mov,
    [OP_ADD] = ir_add,
    [OP_SUB] = ir_sub,
    [OP_MUL] = ir_mul_div_mod,
    [OP_DIV] = ir_mul_div_mod,
    [OP_MOD] = ir_mul_div_mod,
    [OP_AND] = ir_and,
    [OP_OR] = ir_or,
    [OP_XOR] = ir_xor,
    [OP_SHL] = ir_shl,
    [OP_SHR] = ir_shr,
    [OP_CMP_EQ] = ir_cmp_eq,
    [OP_CMP_NE] = ir_cmp_ne,
    [OP_CMP_LT] = ir_cmp_lt,
    [OP_CMP_LE] = ir_cmp_le,
    [OP_CMP_GT] = ir_cmp_gt,
    [OP_CMP_GE] = ir_cmp_ge,
    [OP_CMP_LTS] = ir_cmp_lts,
    [OP_CMP_LES] = ir_cmp_les,
    [OP_NOT] = ir_not,
    [OP_JMP] = ir_jmp,
    [OP_JZ] = ir_jz,
    [OP_JNZ] = ir_jnz,
    [OP_LOAD_ELEM] = ir_load_elem,
    [OP_STORE_ELEM] = ir_store_elem,
    [OP_LOAD_ELEM_U8] = ir_load_elem_u8,
    [OP_STORE_ELEM_U8] = ir_store_elem_u8,
    [OP_PEEK_U8] = ir_peek_u8,
    [OP_PEEK_U16] = ir_peek_u16,
    [OP_POKE_U8] = ir_poke_u8,
    [OP_POKE_U16] = ir_poke_u16,
    [OP_GET_CPUREG] = ir_get_cpureg,
    [OP_SET_CPUREG] = ir_set_cpureg,
    [OP_LOAD_STR] = ir_load_str,
    [OP_CALL_INTERNAL] = ir_call_internal,
    [OP_CALL_IND] = ir_call_ind,
    [OP_CALL_SYS] = ir_call_sys,
    [OP_RET] = ir_ret,
    [OP_YIELD] = ir_nop,
    [OP_HALT] = ir_halt,
    [OP_SWAP] = ir_swap};

static const CxCProgram *s_bt_prog = NULL;
static int s_bt_len = -1;
static uint8_t s_bt_map[CXC_MAX_CODE_SIZE];

static void invalidate_branch_target_cache(void) {
  s_bt_prog = NULL;
  s_bt_len = -1;
}

static bool is_branch_target_6502(const CxCProgram *prog, int target_ip) {
  if (!prog || target_ip < 0 || target_ip >= prog->code_len)
    return false;
  if (s_bt_prog != prog || s_bt_len != prog->code_len) {
    memset(s_bt_map, 0, (size_t)prog->code_len);
    if (prog->entry_ip >= 0 && prog->entry_ip < prog->code_len)
      s_bt_map[prog->entry_ip] = 1;
    for (int s = 0; s < prog->symbols.count; s++) {
      if (prog->symbols.symbols[s].type == SYM_FUNC) {
        int f_ip = prog->symbols.symbols[s].func_entry_ip;
        if (f_ip >= 0 && f_ip < prog->code_len)
          s_bt_map[f_ip] = 1;
      }
    }
    for (int i = 0; i < prog->code_len; i++) {
      const CxCInstr *in = &prog->code[i];
      if (in->opcode == OP_JMP || in->opcode == OP_JZ || in->opcode == OP_JNZ ||
          in->opcode == OP_CALL_INTERNAL ||
          (in->opcode == OP_LOAD_IMM && in->r_src == 1)) {
        if ((int)in->imm_or_offset < prog->code_len)
          s_bt_map[in->imm_or_offset] = 1;
      }
    }
    s_bt_prog = prog;
    s_bt_len = prog->code_len;
  }
  return s_bt_map[target_ip] != 0;
}

static bool is_ram_scalar_field(const CxCProgram *prog, uint16_t offset) {
  int delta = 0;
  int f_idx = find_field_index_by_offset(prog, offset, &delta);
  return (f_idx < 0 || !prog->packet.fields[f_idx].is_table);
}

/* [Bypass] 4-instruction fused comparison + conditional jump:
 *   ip+0: OP_LOAD_FIELD  (r_dst=tA, offset=off, r_src=is_u8)
 *   ip+1: OP_LOAD_IMM    (r_dst=tB, imm=val, r_src=0)
 *   ip+2: OP_CMP_EQ / NE (r_dst=tA, r_src=tB)
 *   ip+3: OP_JZ          (r_dst=tA, imm_or_offset=target_ip)
 */
static bool is_cmp_imm_jz_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 3 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1) ||
      is_branch_target_6502(prog, base_ip + 2) ||
      is_branch_target_6502(prog, base_ip + 3))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  const CxCInstr *i2 = &prog->code[base_ip + 2];
  const CxCInstr *i3 = &prog->code[base_ip + 3];
  if (i0->opcode != OP_LOAD_FIELD || (i0->r_src != 0 && i0->r_src != 1))
    return false;
  if (!is_ram_scalar_field(prog, i0->imm_or_offset))
    return false;
  if (i1->opcode != OP_LOAD_IMM || i1->r_src != 0)
    return false;
  if (i2->opcode != OP_CMP_EQ && i2->opcode != OP_CMP_NE)
    return false;
  if (i3->opcode != OP_JZ)
    return false;
  if (i2->r_dst != i0->r_dst || i2->r_src != i1->r_dst ||
      i3->r_dst != i0->r_dst)
    return false;
  return true;
}

/* [Bypass] 4-instruction in-place variable ++ / -- sequence:
 *   ip+0: OP_LOAD_FIELD  r_dst=tA, offset=off, r_src=is_u8
 *   ip+1: OP_LOAD_IMM    r_dst=tB, imm=1, r_src=0
 *   ip+2: OP_ADD / SUB   r_dst=tA, r_src=tB
 *   ip+3: OP_STORE_FIELD r_dst=tA, offset=off, r_src=is_u8
 */
static bool is_var_incdec_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 3 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1) ||
      is_branch_target_6502(prog, base_ip + 2) ||
      is_branch_target_6502(prog, base_ip + 3))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  const CxCInstr *i2 = &prog->code[base_ip + 2];
  const CxCInstr *i3 = &prog->code[base_ip + 3];
  if (i0->opcode != OP_LOAD_FIELD || (i0->r_src != 0 && i0->r_src != 1))
    return false;
  if (!is_ram_scalar_field(prog, i0->imm_or_offset))
    return false;
  if (i1->opcode != OP_LOAD_IMM || i1->r_src != 0 || i1->imm_or_offset != 1)
    return false;
  if (i2->opcode != OP_ADD && i2->opcode != OP_SUB)
    return false;
  if (i3->opcode != OP_STORE_FIELD)
    return false;
  if (i0->imm_or_offset != i3->imm_or_offset || i0->r_src != i3->r_src)
    return false;
  if (i2->r_dst != i0->r_dst || i2->r_src != i1->r_dst ||
      i3->r_dst != i0->r_dst)
    return false;
  return true;
}

/* [Bypass] 4-instruction direct var = src +/- imm sequence */
static bool is_var_addsub_imm_store_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 3 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1) ||
      is_branch_target_6502(prog, base_ip + 2) ||
      is_branch_target_6502(prog, base_ip + 3))
    return false;
  if (is_cmp_imm_jz_seq(prog, base_ip) || is_var_incdec_seq(prog, base_ip))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  const CxCInstr *i2 = &prog->code[base_ip + 2];
  const CxCInstr *i3 = &prog->code[base_ip + 3];
  if (i0->opcode != OP_LOAD_FIELD || (i0->r_src != 0 && i0->r_src != 1))
    return false;
  if (!is_ram_scalar_field(prog, i0->imm_or_offset))
    return false;
  if (i1->opcode != OP_LOAD_IMM || i1->r_src != 0)
    return false;
  if (i2->opcode != OP_ADD && i2->opcode != OP_SUB)
    return false;
  if (i3->opcode != OP_STORE_FIELD)
    return false;
  if (!is_ram_scalar_field(prog, i3->imm_or_offset))
    return false;
  if (i2->r_dst != i0->r_dst || i2->r_src != i1->r_dst ||
      i2->r_dst == i2->r_src || i3->r_dst != i0->r_dst)
    return false;
  return true;
}

static bool is_absorbed_by_4instr(const CxCProgram *prog, int ip) {
  for (int d = 0; d <= 3; d++) {
    int b = ip - d;
    if (is_cmp_imm_jz_seq(prog, b) || is_var_incdec_seq(prog, b) ||
        is_var_addsub_imm_store_seq(prog, b))
      return true;
  }
  return false;
}

/* [Bypass] 3-instruction 8-bit field vs imm8 comparison */
static bool is_u8_cmp_imm_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 2 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1) ||
      is_branch_target_6502(prog, base_ip + 2))
    return false;
  if (is_absorbed_by_4instr(prog, base_ip) ||
      is_absorbed_by_4instr(prog, base_ip + 1) ||
      is_absorbed_by_4instr(prog, base_ip + 2))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  const CxCInstr *i2 = &prog->code[base_ip + 2];
  if (i0->opcode != OP_LOAD_FIELD || i0->r_src != 1)
    return false;
  if (!is_ram_scalar_field(prog, i0->imm_or_offset))
    return false;
  if (i1->opcode != OP_LOAD_IMM || i1->r_src != 0 || i1->imm_or_offset >= 256)
    return false;
  if (i2->opcode < OP_CMP_EQ || i2->opcode > OP_CMP_GE)
    return false;
  if (i2->r_dst != i0->r_dst || i2->r_src != i1->r_dst ||
      i2->r_dst == i2->r_src)
    return false;
  return true;
}

static bool is_absorbed_by_3or4instr(const CxCProgram *prog, int ip) {
  if (is_absorbed_by_4instr(prog, ip))
    return true;
  for (int d = 0; d <= 2; d++) {
    if (is_u8_cmp_imm_seq(prog, ip - d))
      return true;
  }
  return false;
}

/* [Bypass] 2-instruction direct store to variable:
 *   ip+0: OP_LOAD_IMM / OP_LOAD_STR / OP_GET_CPUREG / OP_LOAD_FIELD (r_dst=tA)
 *   ip+1: OP_STORE_FIELD (r_dst=tA, offset=off, r_src=is_u8)
 */
static bool is_direct_store_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 1 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1))
    return false;
  if (is_absorbed_by_3or4instr(prog, base_ip) ||
      is_absorbed_by_3or4instr(prog, base_ip + 1))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  if (i1->opcode != OP_STORE_FIELD)
    return false;
  if (!is_ram_scalar_field(prog, i1->imm_or_offset))
    return false;
  if (i0->opcode == OP_LOAD_IMM || i0->opcode == OP_LOAD_STR ||
      i0->opcode == OP_GET_CPUREG) {
    return (i0->r_dst == i1->r_dst);
  }
  if (i0->opcode == OP_LOAD_FIELD && (i0->r_src == 0 || i0->r_src == 1) &&
      is_ram_scalar_field(prog, i0->imm_or_offset)) {
    return (i0->r_dst == i1->r_dst);
  }
  return false;
}

/* [Bypass] 2-instruction direct pointer load from variable into PEEK_U8 /
 * PEEK_U16: ip+0: OP_LOAD_FIELD (r_dst=tA, offset=off, r_src=0) ip+1:
 * OP_PEEK_U8 / OP_PEEK_U16 (r_src=tA)
 */
static bool is_direct_peek_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 1 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1))
    return false;
  if (is_absorbed_by_3or4instr(prog, base_ip) ||
      is_absorbed_by_3or4instr(prog, base_ip + 1))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  if (i0->opcode != OP_LOAD_FIELD || i0->r_src != 0)
    return false;
  if (i1->opcode != OP_PEEK_U8 && i1->opcode != OP_PEEK_U16)
    return false;
  return (i0->r_dst == i1->r_src);
}

/* [Bypass] 2-instruction immediate ALU / shift / compare */
static bool is_imm_op_seq(const CxCProgram *prog, int base_ip) {
  if (!prog || base_ip < 0 || base_ip + 1 >= prog->code_len)
    return false;
  if (is_branch_target_6502(prog, base_ip + 1))
    return false;
  if (is_absorbed_by_3or4instr(prog, base_ip) ||
      is_absorbed_by_3or4instr(prog, base_ip + 1))
    return false;
  if (is_direct_store_seq(prog, base_ip) || is_direct_peek_seq(prog, base_ip))
    return false;
  const CxCInstr *i0 = &prog->code[base_ip];
  const CxCInstr *i1 = &prog->code[base_ip + 1];
  if (i0->opcode != OP_LOAD_IMM || i0->r_src != 0)
    return false;
  if (i1->r_src != i0->r_dst || i1->r_dst == i0->r_dst)
    return false;
  switch (i1->opcode) {
  case OP_ADD:
  case OP_SUB:
  case OP_AND:
  case OP_OR:
  case OP_XOR:
  case OP_SHL:
  case OP_SHR:
  case OP_CMP_EQ:
  case OP_CMP_NE:
  case OP_CMP_LT:
  case OP_CMP_LE:
  case OP_CMP_GT:
  case OP_CMP_GE:
    return true;
  default:
    return false;
  }
}

static void emit_ir_instruction(CxCEmitter *e, const CxCProgram *prog, int ip) {
  const CxCInstr *in = &prog->code[ip];

  /* 0. Fused 4-instruction LOAD_FIELD + LOAD_IMM + CMP_EQ/NE + JZ */
  if (is_cmp_imm_jz_seq(prog, ip) ||
      (ip >= 1 && is_cmp_imm_jz_seq(prog, ip - 1)) ||
      (ip >= 2 && is_cmp_imm_jz_seq(prog, ip - 2))) {
    return;
  }
  if (ip >= 3 && is_cmp_imm_jz_seq(prog, ip - 3)) {
    const CxCInstr *i0 = &prog->code[ip - 3];
    const CxCInstr *i1 = &prog->code[ip - 2];
    const CxCInstr *i2 = &prog->code[ip - 1];
    uint16_t off = i0->imm_or_offset;
    uint16_t imm = i1->imm_or_offset;
    bool is_u8 = (i0->r_src == 1);
    bool is_eq = (i2->opcode == OP_CMP_EQ);

    emit_step(e, 0xA5, ARG_R_OFF(off));  /* LDA pkt_base + off */
    emit_step(e, 0xC9, ARG_IMM_LO(imm)); /* CMP #<imm */
    if (is_u8) {
      /* If equal (and testing ==), skip JMP; if testing !=, branch if != */
      if (e->mode == EMIT_ASM && e->fp) {
        fprintf(e->fp, "        %-7s _skip_%04X\n", is_eq ? "BEQ" : "BNE", ip);
        fprintf(e->fp, "        JMP     L_%04X\n", in->imm_or_offset);
        fprintf(e->fp, "_skip_%04X:\n", ip);
      } else {
        emit_step(e, is_eq ? 0xF0 : 0xD0, 0x03); /* BEQ/BNE +3 */
        emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
      }
    } else if (is_eq) {
      if (e->mode == EMIT_ASM && e->fp) {
        fprintf(e->fp, "        BNE     _skip_%04X\n", ip);
        fprintf(e->fp, "        LDA     pkt_base + %d\n", off + 1);
        fprintf(e->fp, "        CMP     #>%d\n", imm);
        fprintf(e->fp, "        BNE     _skip_%04X\n", ip);
        fprintf(e->fp, "        JMP     L_%04X\n", in->imm_or_offset);
        fprintf(e->fp, "_skip_%04X:\n", ip);
      } else {
        emit_step(e, 0xD0, 0x07); /* BNE to JMP */
        emit_step(e, 0xA5, ARG_R_OFF(off + 1));
        emit_step(e, 0xC9, ARG_IMM_HI(imm));
        emit_step(e, 0xF0, 0x03); /* BEQ +3 (skip JMP) */
        emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
      }
    } else {
      if (e->mode == EMIT_ASM && e->fp) {
        fprintf(e->fp, "        BNE     _match_%04X\n", ip);
        fprintf(e->fp, "        LDA     pkt_base + %d\n", off + 1);
        fprintf(e->fp, "        CMP     #>%d\n", imm);
        fprintf(e->fp, "        BEQ     _skip_%04X\n", ip);
        fprintf(e->fp, "_match_%04X:\n", ip);
        fprintf(e->fp, "        JMP     L_%04X\n", in->imm_or_offset);
        fprintf(e->fp, "_skip_%04X:\n", ip);
      } else {
        emit_step(e, 0xD0, 0x0A); /* BNE +10 (skip high check & JMP) */
        emit_step(e, 0xA5, ARG_R_OFF(off + 1));
        emit_step(e, 0xC9, ARG_IMM_HI(imm));
        emit_step(e, 0xD0, 0x03); /* BNE +3 (skip JMP) */
        emit_step(e, 0x4C, ARG_LABEL(in->imm_or_offset));
      }
    }
    return;
  }

  /* 1. Skip instructions absorbed into a 4-instruction in-place var ++/-- */
  if (is_var_incdec_seq(prog, ip) ||
      (ip >= 1 && is_var_incdec_seq(prog, ip - 1)) ||
      (ip >= 2 && is_var_incdec_seq(prog, ip - 2))) {
    return;
  }

  /* Emit the fused in-place INC/DEC at ip+3 of var ++/-- */
  if (ip >= 3 && is_var_incdec_seq(prog, ip - 3)) {
    bool is_sub = (prog->code[ip - 1].opcode == OP_SUB);
    uint16_t off = in->imm_or_offset;
    if (in->r_src == 1) {
      /* 1-byte variable: INC / DEC pkt_base + off */
      emit_step(e, is_sub ? 0xC6 : 0xE6, ARG_R_OFF(off));
    } else if (!is_sub) {
      /* 2-byte variable increment: INC lo / BNE +3 / INC hi */
      if (e->mode == EMIT_ASM && e->fp) {
        fprintf(e->fp, "        INC     pkt_base + %d\n", off);
        fprintf(e->fp, "        BNE     _inc_done_%04X\n", ip);
        fprintf(e->fp, "        INC     pkt_base + %d\n", off + 1);
        fprintf(e->fp, "_inc_done_%04X:\n", ip);
      } else {
        emit_step(e, 0xE6, ARG_R_OFF(off));
        emit_step(e, 0xD0, 0x03);
        emit_step(e, 0xE6, ARG_R_OFF(off + 1));
      }
    } else {
      /* 2-byte variable decrement: LDA lo / BNE +3 / DEC hi / DEC lo */
      if (e->mode == EMIT_ASM && e->fp) {
        fprintf(e->fp, "        LDA     pkt_base + %d\n", off);
        fprintf(e->fp, "        BNE     _dec_no_borrow_%04X\n", ip);
        fprintf(e->fp, "        DEC     pkt_base + %d\n", off + 1);
        fprintf(e->fp, "_dec_no_borrow_%04X:\n", ip);
        fprintf(e->fp, "        DEC     pkt_base + %d\n", off);
      } else {
        emit_step(e, 0xA5, ARG_R_OFF(off));
        emit_step(e, 0xD0, 0x03);
        emit_step(e, 0xC6, ARG_R_OFF(off + 1));
        emit_step(e, 0xC6, ARG_R_OFF(off));
      }
    }
    return;
  }

  /* 1b. Skip / emit 4-instruction direct var = src +/- imm */
  if (is_var_addsub_imm_store_seq(prog, ip) ||
      (ip >= 1 && is_var_addsub_imm_store_seq(prog, ip - 1)) ||
      (ip >= 2 && is_var_addsub_imm_store_seq(prog, ip - 2))) {
    return;
  }
  if (ip >= 3 && is_var_addsub_imm_store_seq(prog, ip - 3)) {
    const CxCInstr *i0 = &prog->code[ip - 3];
    const CxCInstr *i1 = &prog->code[ip - 2];
    const CxCInstr *i2 = &prog->code[ip - 1];
    uint16_t src_off = i0->imm_or_offset;
    uint16_t dst_off = in->imm_or_offset;
    uint16_t imm = i1->imm_or_offset;
    bool src_u8 = (i0->r_src == 1);
    bool dst_u8 = (in->r_src == 1);
    bool is_add = (i2->opcode == OP_ADD);

    emit_step(e, is_add ? 0x18 : 0x38, 0); /* CLC / SEC */
    emit_step(e, 0xA5, ARG_R_OFF(src_off));
    emit_step(e, is_add ? 0x69 : 0xE9, ARG_IMM_LO(imm));
    emit_step(e, 0x85, ARG_R_OFF(dst_off));
    if (!dst_u8) {
      if (src_u8) {
        emit_step(e, 0xA9, 0x00);
      } else {
        emit_step(e, 0xA5, ARG_R_OFF(src_off + 1));
      }
      emit_step(e, is_add ? 0x69 : 0xE9, ARG_IMM_HI(imm));
      emit_step(e, 0x85, ARG_R_OFF(dst_off + 1));
    }
    return;
  }

  /* 1c. Skip / emit 3-instruction 8-bit field vs imm8 comparison */
  if (is_u8_cmp_imm_seq(prog, ip) ||
      (ip >= 1 && is_u8_cmp_imm_seq(prog, ip - 1))) {
    return;
  }
  if (ip >= 2 && is_u8_cmp_imm_seq(prog, ip - 2)) {
    const CxCInstr *i0 = &prog->code[ip - 2];
    const CxCInstr *i1 = &prog->code[ip - 1];
    uint16_t off = i0->imm_or_offset;
    uint16_t imm = i1->imm_or_offset;
    uint8_t dst = i0->r_dst;
    uint8_t branch_true = (e->prog->cpu_model == 1) ? 0xF0 : 0x80;
    uint8_t branch_false = (e->prog->cpu_model == 1) ? 0xD0 : 0x80;

    if (in->opcode == OP_CMP_GT || in->opcode == OP_CMP_LE) {
      emit_step(e, 0xA9, ARG_IMM_LO(imm));
      emit_step(e, 0xC5, ARG_R_OFF(off));
      emit_step(e, (in->opcode == OP_CMP_GT) ? 0x90 : 0xB0, 0x04);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, branch_true, 0x02);
      emit_step(e, 0xA9, 0x01);
    } else if (in->opcode == OP_CMP_EQ) {
      emit_step(e, 0xA5, ARG_R_OFF(off));
      emit_step(e, 0xC9, ARG_IMM_LO(imm));
      emit_step(e, 0xD0, 0x04);
      emit_step(e, 0xA9, 0x01);
      emit_step(e, branch_false, 0x02);
      emit_step(e, 0xA9, 0x00);
    } else {
      uint8_t br = 0xD0; /* NE */
      if (in->opcode == OP_CMP_LT)
        br = 0x90; /* BCC */
      else if (in->opcode == OP_CMP_GE)
        br = 0xB0; /* BCS */
      emit_step(e, 0xA5, ARG_R_OFF(off));
      emit_step(e, 0xC9, ARG_IMM_LO(imm));
      emit_step(e, br, 0x04);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, branch_true, 0x02);
      emit_step(e, 0xA9, 0x01);
    }
    emit_step(e, 0x85, ARG_T_LO(dst));
    emit_zero_mem(e, ARG_T_HI(dst));
    return;
  }

  /* 2. Skip instructions absorbed into a 2-instruction direct store or direct
   * peek */
  if (is_direct_store_seq(prog, ip) || is_direct_peek_seq(prog, ip)) {
    return;
  }

  /* Emit the fused direct store at ip+1 */
  if (ip >= 1 && is_direct_store_seq(prog, ip - 1)) {
    const CxCInstr *prev = &prog->code[ip - 1];
    uint16_t off = in->imm_or_offset;
    bool is_u8 = (in->r_src == 1);

    if (prev->opcode == OP_LOAD_IMM) {
      if (prev->r_src == 1) {
        emit_step(e, 0xA9, ARG_LABEL_LO(prev->imm_or_offset));
        emit_step(e, 0x85, ARG_R_OFF(off));
        if (!is_u8) {
          emit_step(e, 0xA9, ARG_LABEL_HI(prev->imm_or_offset));
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        }
        return;
      }
      uint8_t lo = (uint8_t)(prev->imm_or_offset & 0xFFu);
      uint8_t hi = (uint8_t)((prev->imm_or_offset >> 8) & 0xFFu);
      if (lo == 0) {
        emit_zero_mem(e, ARG_R_OFF(off)); /* STZ or LDA #0; STA */
      } else {
        emit_step(e, 0xA9, ARG_IMM_LO(prev->imm_or_offset));
        emit_step(e, 0x85, ARG_R_OFF(off));
      }
      if (!is_u8) {
        if (hi == 0) {
          emit_zero_mem(e, ARG_R_OFF(off + 1)); /* STZ or LDA #0; STA */
        } else if (hi == lo) {
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        } else {
          emit_step(e, 0xA9, ARG_IMM_HI(prev->imm_or_offset));
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        }
      }
      return;
    }

    if (prev->opcode == OP_LOAD_STR) {
      emit_step(e, 0xA9, ARG_STR_LO(prev->imm_or_offset));
      emit_step(e, 0x85, ARG_R_OFF(off));
      if (!is_u8) {
        emit_step(e, 0xA9, ARG_STR_HI(prev->imm_or_offset));
        emit_step(e, 0x85, ARG_R_OFF(off + 1));
      }
      return;
    }

    if (prev->opcode == OP_LOAD_FIELD) {
      emit_step(e, 0xA5, ARG_R_OFF(prev->imm_or_offset));
      emit_step(e, 0x85, ARG_R_OFF(off));
      if (!is_u8) {
        if (prev->r_src == 1) {
          emit_zero_mem(e, ARG_R_OFF(off + 1));
        } else {
          emit_step(e, 0xA5, ARG_R_OFF(prev->imm_or_offset + 1));
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        }
      }
      return;
    }

    if (prev->opcode == OP_GET_CPUREG) {
      switch (prev->r_src) {
      case CPU_REG_A:
        emit_step(e, 0x85, ARG_R_OFF(off));
        if (!is_u8)
          emit_zero_mem(e, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_X:
        emit_step(e, 0x86, ARG_R_OFF(off));
        if (!is_u8)
          emit_zero_mem(e, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_Y:
        emit_step(e, 0x84, ARG_R_OFF(off));
        if (!is_u8)
          emit_zero_mem(e, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_SP:
        emit_step(e, 0xBA, 0);
        emit_step(e, 0x86, ARG_R_OFF(off));
        if (!is_u8)
          emit_zero_mem(e, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_AX:
        emit_step(e, 0x86, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_XA:
        emit_step(e, 0x85, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x86, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_AY:
        emit_step(e, 0x84, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x85, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_YA:
        emit_step(e, 0x85, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x84, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_XY:
        emit_step(e, 0x84, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x86, ARG_R_OFF(off + 1));
        break;
      case CPU_REG_YX:
        emit_step(e, 0x86, ARG_R_OFF(off));
        if (!is_u8)
          emit_step(e, 0x84, ARG_R_OFF(off + 1));
        break;
      default:
        break;
      }
      return;
    }
  }

  /* Emit the fused direct pointer peek at ip+1 */
  if (ip >= 1 && is_direct_peek_seq(prog, ip - 1)) {
    const CxCInstr *prev = &prog->code[ip - 1];
    uint16_t off = prev->imm_or_offset;
    emit_step(e, 0xA5, ARG_R_OFF(off));
    emit_step(e, 0x85, ARG_ZP_PTR_LO);
    emit_step(e, 0xA5, ARG_R_OFF(off + 1));
    emit_step(e, 0x85, ARG_ZP_PTR_HI);
    if (in->opcode == OP_PEEK_U8) {
      if (e->prog->cpu_model == 1) {
        emit_step(e, 0xA0, 0x00);          /* LDY #$00 */
        emit_step(e, 0xB1, ARG_ZP_PTR_LO); /* LDA (zp_ptr), Y */
      } else {
        emit_step(e, 0xB2, ARG_ZP_PTR_LO); /* LDA (zp_ptr) */
      }
      if (in->r_dst != CXC_CPUREG_XFER) {
        emit_step(e, 0x85, ARG_T_LO(in->r_dst));
        emit_zero_mem(e, ARG_T_HI(in->r_dst));
      }
    } else {
      emit_step(e, 0xA0, 0x00);
      emit_step(e, 0xB1, ARG_ZP_PTR_LO);
      emit_step(e, 0x85, ARG_T_LO(in->r_dst));
      emit_step(e, 0xC8, 0);
      emit_step(e, 0xB1, ARG_ZP_PTR_LO);
      emit_step(e, 0x85, ARG_T_HI(in->r_dst));
    }
    return;
  }

  /* 3. Skip / emit 2-instruction immediate ALU / shift / compare */
  if (is_imm_op_seq(prog, ip)) {
    return;
  }
  if (ip >= 1 && is_imm_op_seq(prog, ip - 1)) {
    const CxCInstr *prev = &prog->code[ip - 1];
    uint16_t val = prev->imm_or_offset;
    uint8_t dst = in->r_dst;
    uint8_t branch_true = (e->prog->cpu_model == 1) ? 0xF0 : 0x80;
    uint8_t branch_false = (e->prog->cpu_model == 1) ? 0xD0 : 0x80;

    switch (in->opcode) {
    case OP_AND: {
      uint8_t lo = (uint8_t)(val & 0xFFu);
      uint8_t hi = (uint8_t)((val >> 8) & 0xFFu);
      if (lo == 0) {
        emit_zero_mem(e, ARG_T_LO(dst));
      } else if (lo != 0xFF) {
        emit_step(e, 0xA5, ARG_T_LO(dst));
        emit_step(e, 0x29, ARG_IMM_LO(val));
        emit_step(e, 0x85, ARG_T_LO(dst));
      }
      if (hi == 0) {
        emit_zero_mem(e, ARG_T_HI(dst));
      } else if (hi != 0xFF) {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        emit_step(e, 0x29, ARG_IMM_HI(val));
        emit_step(e, 0x85, ARG_T_HI(dst));
      }
      return;
    }
    case OP_OR:
      if ((val & 0xFFu) != 0) {
        emit_step(e, 0xA5, ARG_T_LO(dst));
        emit_step(e, 0x09, ARG_IMM_LO(val));
        emit_step(e, 0x85, ARG_T_LO(dst));
      }
      if (((val >> 8) & 0xFFu) != 0) {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        emit_step(e, 0x09, ARG_IMM_HI(val));
        emit_step(e, 0x85, ARG_T_HI(dst));
      }
      return;
    case OP_XOR:
      if ((val & 0xFFu) != 0) {
        emit_step(e, 0xA5, ARG_T_LO(dst));
        emit_step(e, 0x49, ARG_IMM_LO(val));
        emit_step(e, 0x85, ARG_T_LO(dst));
      }
      if (((val >> 8) & 0xFFu) != 0) {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        emit_step(e, 0x49, ARG_IMM_HI(val));
        emit_step(e, 0x85, ARG_T_HI(dst));
      }
      return;
    case OP_ADD:
      emit_step(e, 0x18, 0); /* CLC */
      emit_step(e, 0xA5, ARG_T_LO(dst));
      emit_step(e, 0x69, ARG_IMM_LO(val));
      emit_step(e, 0x85, ARG_T_LO(dst));
      if ((val >> 8) == 0) {
        emit_step(e, 0x90, 0x02); /* BCC +2 */
        emit_step(e, 0xE6, ARG_T_HI(dst));
      } else {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        emit_step(e, 0x69, ARG_IMM_HI(val));
        emit_step(e, 0x85, ARG_T_HI(dst));
      }
      return;
    case OP_SUB:
      emit_step(e, 0x38, 0); /* SEC */
      emit_step(e, 0xA5, ARG_T_LO(dst));
      emit_step(e, 0xE9, ARG_IMM_LO(val));
      emit_step(e, 0x85, ARG_T_LO(dst));
      if ((val >> 8) == 0) {
        emit_step(e, 0xB0, 0x02); /* BCS +2 */
        emit_step(e, 0xC6, ARG_T_HI(dst));
      } else {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        emit_step(e, 0xE9, ARG_IMM_HI(val));
        emit_step(e, 0x85, ARG_T_HI(dst));
      }
      return;
    case OP_SHR: {
      uint8_t n = (uint8_t)(val & 0x0Fu);
      if (n == 0)
        return;
      if (n >= 8) {
        emit_step(e, 0xA5, ARG_T_HI(dst));
        for (uint8_t k = 8; k < n; k++)
          emit_step(e, 0x4A, 0); /* LSR A */
        emit_step(e, 0x85, ARG_T_LO(dst));
        emit_zero_mem(e, ARG_T_HI(dst));
      } else if (n <= 3) {
        for (uint8_t k = 0; k < n; k++) {
          emit_step(e, 0x46, ARG_T_HI(dst));
          emit_step(e, 0x66, ARG_T_LO(dst));
        }
      } else {
        emit_step(e, 0xA2, n); /* LDX #n */
        emit_step(e, 0x46, ARG_T_HI(dst));
        emit_step(e, 0x66, ARG_T_LO(dst));
        emit_step(e, 0xCA, 0);    /* DEX */
        emit_step(e, 0xD0, 0xF9); /* BNE -7 */
      }
      return;
    }
    case OP_SHL: {
      uint8_t n = (uint8_t)(val & 0x0Fu);
      if (n == 0)
        return;
      if (n >= 8) {
        emit_step(e, 0xA5, ARG_T_LO(dst));
        for (uint8_t k = 8; k < n; k++)
          emit_step(e, 0x0A, 0); /* ASL A */
        emit_step(e, 0x85, ARG_T_HI(dst));
        emit_zero_mem(e, ARG_T_LO(dst));
      } else if (n <= 3) {
        for (uint8_t k = 0; k < n; k++) {
          emit_step(e, 0x06, ARG_T_LO(dst));
          emit_step(e, 0x26, ARG_T_HI(dst));
        }
      } else {
        emit_step(e, 0xA2, n); /* LDX #n */
        emit_step(e, 0x06, ARG_T_LO(dst));
        emit_step(e, 0x26, ARG_T_HI(dst));
        emit_step(e, 0xCA, 0);    /* DEX */
        emit_step(e, 0xD0, 0xF9); /* BNE -7 */
      }
      return;
    }
    case OP_CMP_EQ:
      emit_step(e, 0xA5, ARG_T_LO(dst));
      emit_step(e, 0xC9, ARG_IMM_LO(val));
      emit_step(e, 0xD0, 0x0A);
      emit_step(e, 0xA5, ARG_T_HI(dst));
      emit_step(e, 0xC9, ARG_IMM_HI(val));
      emit_step(e, 0xD0, 0x04);
      emit_step(e, 0xA9, 0x01);
      emit_step(e, branch_false, 0x02);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, 0x85, ARG_T_LO(dst));
      emit_zero_mem(e, ARG_T_HI(dst));
      return;
    case OP_CMP_NE:
      emit_step(e, 0xA5, ARG_T_LO(dst));
      emit_step(e, 0xC9, ARG_IMM_LO(val));
      emit_step(e, 0xD0, 0x0A);
      emit_step(e, 0xA5, ARG_T_HI(dst));
      emit_step(e, 0xC9, ARG_IMM_HI(val));
      emit_step(e, 0xD0, 0x04);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, branch_true, 0x02);
      emit_step(e, 0xA9, 0x01);
      emit_step(e, 0x85, ARG_T_LO(dst));
      emit_zero_mem(e, ARG_T_HI(dst));
      return;
    case OP_CMP_LT:
    case OP_CMP_GE:
      emit_step(e, 0x38, 0);
      emit_step(e, 0xA5, ARG_T_LO(dst));
      emit_step(e, 0xE9, ARG_IMM_LO(val));
      emit_step(e, 0xA5, ARG_T_HI(dst));
      emit_step(e, 0xE9, ARG_IMM_HI(val));
      emit_step(e, (in->opcode == OP_CMP_LT) ? 0x90 : 0xB0, 0x04);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, branch_true, 0x02);
      emit_step(e, 0xA9, 0x01);
      emit_step(e, 0x85, ARG_T_LO(dst));
      emit_zero_mem(e, ARG_T_HI(dst));
      return;
    case OP_CMP_GT:
    case OP_CMP_LE:
      emit_step(e, 0x38, 0);
      emit_step(e, 0xA9, ARG_IMM_LO(val));
      emit_step(e, 0xE5, ARG_T_LO(dst));
      emit_step(e, 0xA9, ARG_IMM_HI(val));
      emit_step(e, 0xE5, ARG_T_HI(dst));
      emit_step(e, (in->opcode == OP_CMP_GT) ? 0x90 : 0xB0, 0x04);
      emit_step(e, 0xA9, 0x00);
      emit_step(e, branch_true, 0x02);
      emit_step(e, 0xA9, 0x01);
      emit_step(e, 0x85, ARG_T_LO(dst));
      emit_zero_mem(e, ARG_T_HI(dst));
      return;
    default:
      break;
    }
  }

  if (in->opcode < OP_COUNT && g_ir_handlers[in->opcode]) {
    g_ir_handlers[in->opcode](e, in);
  } else {
    emit_step(e, 0xEA, 0);
  }
}

static uint16_t get_6502_instr_len(const CxCInstr *in, const CxCProgram *prog,
                                   int ip) {
  (void)in;
  CxCEmitter e;
  memset(&e, 0, sizeof(e));
  e.mode = EMIT_LEN;
  e.prog = prog;
  e.ip = ip;
  e.pkt_base = 0x0800;
  e.eval_base = 0x0820;

  emit_ir_instruction(&e, prog, ip);
  return (uint16_t)e.sz;
}

static uint8_t get_used_eval_mask(const CxCProgram *prog) {
  if (!prog)
    return 0;
  CxCEmitter e;
  memset(&e, 0, sizeof(e));
  e.mode = EMIT_LEN;
  e.prog = prog;
  e.pkt_base = 0x0800;
  e.eval_base = 0x0820;
  for (int ip = 0; ip < prog->code_len; ip++) {
    e.ip = ip;
    emit_ir_instruction(&e, prog, ip);
  }
  return e.used_eval_mask;
}

static uint16_t get_eval_frame_size(uint8_t eval_mask) {
  (void)eval_mask;
  return 0; /* Zero global RAM: evaluation scratch is micro-leased on ZP */
}

static uint16_t get_table_init_len(const CxCProgram *prog) {
  (void)prog;
  return 0;
}

static void emit_asm_string_constant(FILE *fp, const char *s) {
  bool has_special = false;
  for (const char *p = s; *p; p++) {
    if ((unsigned char)*p < 32 || (unsigned char)*p > 126 || *p == '"' ||
        *p == '\\') {
      has_special = true;
      break;
    }
  }
  if (!has_special) {
    fprintf(fp, "        .asciiz \"%s\"\n", s);
    return;
  }
  fprintf(fp, "        .byte ");
  for (size_t j = 0; s[j]; j++) {
    if (j > 0)
      fprintf(fp, ", ");
    fprintf(fp, "$%02X", (unsigned char)s[j]);
  }
  if (s[0])
    fprintf(fp, ", $00\n");
  else
    fprintf(fp, "$00\n");
}

static int emit_6502_assembly(const CxCProgram *prog,
                              const char *output_asm_path,
                              const char *target_inc) {
  if (!prog || !output_asm_path)
    return 0;

  FILE *fp = fopen(output_asm_path, "w");
  if (!fp)
    return 0;

  uint16_t load_addr = prog->org ? prog->org : 0x0800u;
  uint8_t data_mode = prog->data_mode;

  if (!target_inc) {
    if (strstr(prog->module_name, "Apple") ||
        strstr(prog->module_name, "Loader0800")) {
      target_inc = "targets/target_apple2.inc";
    } else {
      target_inc = "targets/target_6502.inc";
    }
  }

  uint8_t zp_ptr = prog ? prog->zp_ptr : 0x00;
  uint8_t zp_t0 = prog ? prog->zp_t0 : 0x02;
  uint8_t zp_t1 = prog ? prog->zp_t1 : 0x04;

  uint16_t pkt_size = get_packet_frame_size(prog);
  uint8_t eval_mask = get_used_eval_mask(prog);
  uint16_t eval_size = get_eval_frame_size(eval_mask);

  const char *cpu_str = (prog->cpu_model == 1) ? "6502" : "65C02";
  fprintf(fp, "; "
              "================================================================"
              "=============\n");
  fprintf(fp, "; %s.s -- MOS %s Assembly generated by CxC v%s\n",
          prog->module_name, cpu_str, CXC_VERSION);
  fprintf(fp, "; Target: MOS %s (%s)\n", cpu_str, target_inc);
  fprintf(fp, "; "
              "================================================================"
              "=============\n\n");

  fprintf(fp, "        .setcpu \"%s\"\n", cpu_str);
  fprintf(fp, "        .org    $%04X\n\n", load_addr);

  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp, "; Zero-Page Evaluation Scratchpad & Pointer Locations\n");
  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp, "zp_ptr     = $%02X\n", zp_ptr);
  fprintf(fp, "zp_ptr_h   = $%02X\n", (uint8_t)(zp_ptr + 1));
  fprintf(fp, "t0         = $%02X\n", zp_t0);
  fprintf(fp, "t0h        = $%02X\n", (uint8_t)(zp_t0 + 1));
  fprintf(fp, "t1         = $%02X\n", zp_t1);
  fprintf(fp, "t1h        = $%02X\n\n", (uint8_t)(zp_t1 + 1));

  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp, "; Resident Variable Heap (%u bytes)\n", pkt_size);
  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  for (int i = 0; i < prog->packet.field_count; i++) {
    const CxCPacketField *f = &prog->packet.fields[i];
    fprintf(fp, "; var %-12s = pkt_base + %-3u (%u byte%s)\n", f->name,
            f->offset, f->elem_size, f->elem_size == 1 ? "" : "s");
  }
  fprintf(fp, "\n");
  fprintf(fp, "\n");

  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp, "; Application Entry Point\n");
  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp, "        .export _start\n");
  fprintf(fp, "_start:\n");
  const char *entry_func = "main";
  for (int i = 0; i < prog->symbols.count; i++) {
    if (prog->symbols.symbols[i].type == SYM_FUNC &&
        (prog->symbols.symbols[i].is_exported ||
         prog->symbols.symbols[i].func_entry_ip == prog->entry_ip)) {
      entry_func = prog->symbols.symbols[i].name;
      break;
    }
  }

  if (data_mode == CXC_DATA_FRONT) {
    fprintf(fp, "        JMP     %s\n", entry_func);
    fprintf(fp, "rts_tramp:\n");
    fprintf(fp, "        LDA     zp_ptr\n        BNE     @rts_ok\n        DEC     zp_ptr_h\n@rts_ok:\n        DEC     zp_ptr\n        LDA     zp_ptr_h\n        PHA\n        LDA     zp_ptr\n        PHA\n        RTS\n\n");
    if (prog->str_count > 0) {
      fprintf(fp, "; --- String Constants Table (Front-Packed) ---\n");
      for (int i = 0; i < prog->str_count; i++) {
        fprintf(fp, "STR_%04X:\n", i);
        emit_asm_string_constant(fp, prog->str_table[i]);
      }
      fprintf(fp, "\n");
    }
    {
      bool has_tables = false;
      for (int i = 0; i < prog->packet.field_count; i++) {
        if (prog->packet.fields[i].is_table &&
            prog->packet.fields[i].table_len > 0) {
          has_tables = true;
          break;
        }
      }
      if (has_tables) {
        fprintf(fp, "\n; "
                    "----------------------------------------------------------"
                    "-------------------\n");
        fprintf(fp, "; Packet Table Constants\n");
        fprintf(fp, "; "
                    "----------------------------------------------------------"
                    "-------------------\n");
        for (int i = 0; i < prog->packet.field_count; i++) {
          const CxCPacketField *f = &prog->packet.fields[i];
          if (f->is_table && f->table_len > 0) {
            fprintf(fp, "TBL_%s:\n", f->name);
            if (f->elem_size == 1) {
              fprintf(fp, "        .byte ");
              for (int t = 0; t < f->table_len; t++) {
                fprintf(fp, "%s$%02X", (t > 0) ? ", " : "",
                        (uint8_t)(f->table_data[t] & 0xFF));
              }
              fprintf(fp, "\n");
            } else {
              fprintf(fp, "        .word ");
              for (int t = 0; t < f->table_len; t++) {
                int32_t rv = f->table_data[t];
                if ((uint32_t)rv & CXC_TBL_FUNC_TAG) {
                  fprintf(fp, "%sL_%04X", (t > 0) ? ", " : "",
                          (uint16_t)((uint32_t)rv & 0xFFFFu));
                } else {
                  fprintf(fp, "%s$%04X", (t > 0) ? ", " : "",
                          (uint16_t)(rv & 0xFFFFu));
                }
              }
              fprintf(fp, "\n");
            }
          }
        }
        fprintf(fp, "\n");
      }
    }
  } else {
    /* CXC_DATA_END (default) */
    fprintf(fp, "        JMP     %s\n", entry_func);
    fprintf(fp, "rts_tramp:\n");
    fprintf(fp, "        LDA     zp_ptr\n        BNE     @rts_ok\n        DEC     zp_ptr_h\n@rts_ok:\n        DEC     zp_ptr\n        LDA     zp_ptr_h\n        PHA\n        LDA     zp_ptr\n        PHA\n        RTS\n\n");
  }

  CxCEmitter emit;
  memset(&emit, 0, sizeof(emit));
  emit.mode = EMIT_ASM;
  emit.fp = fp;
  emit.prog = prog;
  emit.load_addr = load_addr;
  emit.zp_ptr = zp_ptr;
  emit.zp_t0 = zp_t0;
  emit.zp_t1 = zp_t1;

  /* Emit Code Sequence via Jump Table */
  for (int ip = 0; ip < prog->code_len; ip++) {
    emit.ip = ip;
    bool is_fn_entry = false;

    /* Print step function label if a function starts at this IP */
    for (int s = 0; s < prog->symbols.count; s++) {
      if (prog->symbols.symbols[s].type == SYM_FUNC &&
          prog->symbols.symbols[s].func_entry_ip == ip) {
        fprintf(fp, "\n; --- Step Function: %s ---\n%s:\n",
                prog->symbols.symbols[s].name, prog->symbols.symbols[s].name);
        is_fn_entry = true;
      }
    }

    if (is_fn_entry || get_6502_instr_len(&prog->code[ip], prog, ip) > 0) {
      fprintf(fp, "L_%04X:\n", ip);
    }

    emit_ir_instruction(&emit, prog, ip);
  }

  /* Emit String Table Constants at end of file (for END and LEGACY modes) */
  if (prog->str_count > 0 && data_mode == CXC_DATA_END) {
    fprintf(fp, "\n; "
                "--------------------------------------------------------------"
                "---------------\n");
    fprintf(fp, "; String Constants Table\n");
    fprintf(fp, "; "
                "--------------------------------------------------------------"
                "---------------\n");
    for (int i = 0; i < prog->str_count; i++) {
      fprintf(fp, "STR_%04X:\n", i);
      emit_asm_string_constant(fp, prog->str_table[i]);
    }
  }

  /* Emit Resident Packet & Evaluation Frame in RAM (BSS) */
  fprintf(fp, "\n; "
              "----------------------------------------------------------------"
              "-------------\n");
  fprintf(fp,
          "; Resident CX_Context_Tier1 Packet Frame (%u bytes) & Eval Scratch "
          "(%u bytes)\n",
          pkt_size, eval_size);
  fprintf(fp, "; "
              "----------------------------------------------------------------"
              "-------------\n");
  if (pkt_size > 0) {
    fprintf(fp, "pkt_base:\n");
    fprintf(fp, "        .res    %u\n", pkt_size);
  }
  /* Zero global RAM allocated for evaluation temporaries */

  fclose(fp);
  return 1;
}

static uint16_t resolve_table_word(const CxCProgram *prog,
                                   const uint16_t *label_addrs,
                                   int32_t raw_val) {
  if ((uint32_t)raw_val & CXC_TBL_FUNC_TAG) {
    uint16_t ip = (uint16_t)((uint32_t)raw_val & 0xFFFFu);
    if (label_addrs && prog && ip < prog->code_len) {
      return label_addrs[ip];
    }
    return prog ? (prog->org ? prog->org : 0x0800u) : 0x0800u;
  }
  return (uint16_t)(raw_val & 0xFFFFu);
}

static int emit_6502_binary(const CxCProgram *prog, const char *output_path,
                            uint16_t load_addr, const char *target_inc,
                            bool is_cxb) {
  if (!prog || !output_path)
    return 0;
  invalidate_branch_target_cache();

  (void)target_inc;
  uint8_t zp_ptr = prog ? prog->zp_ptr : 0x00;
  uint8_t zp_t0 = prog ? prog->zp_t0 : 0x02;
  uint8_t zp_t1 = prog ? prog->zp_t1 : 0x04;

  uint8_t bin[65536];
  size_t sz = 0;

  uint16_t label_addrs[CXC_MAX_CODE_SIZE];
  memset(label_addrs, 0, sizeof(label_addrs));

  uint16_t str_offsets[CXC_MAX_STRINGS];
  memset(str_offsets, 0, sizeof(str_offsets));

  uint8_t data_mode = prog->data_mode;
  uint16_t data_addr = prog->data_addr;

  //    uint16_t instr_lens[CXC_MAX_CODE_SIZE];
  //    memset(instr_lens, 0, sizeof(instr_lens));

  uint16_t tbl_offsets[CXC_MAX_PACKET_FIELDS];
  memset(tbl_offsets, 0, sizeof(tbl_offsets));

  /* Pass 1: Compute Layout, String Offsets, Table Offsets, Label Addresses, and
   * RAM Packet Frame */
  uint16_t tramp_len = 18 + get_table_init_len(prog);
  uint32_t cur_addr = (uint32_t)load_addr + tramp_len;

  uint16_t code_base = 0;
  uint16_t str_base = 0;

  if (data_mode == CXC_DATA_FRONT) {
    str_base = cur_addr;
    for (int i = 0; i < prog->str_count; i++) {
      str_offsets[i] = cur_addr;
      cur_addr += (uint16_t)(strlen(prog->str_table[i]) + 1);
    }
    for (int i = 0; i < prog->packet.field_count; i++) {
      const CxCPacketField *f = &prog->packet.fields[i];
      if (f->is_table && f->table_len > 0) {
        tbl_offsets[i] = cur_addr;
        cur_addr += (uint16_t)(f->table_len * f->elem_size);
      }
    }
    code_base = cur_addr;
  } else {
    code_base = cur_addr;
  }

  cur_addr = code_base;
  for (int ip = 0; ip < prog->code_len; ip++) {
    label_addrs[ip] = cur_addr;
    uint16_t ilen = get_6502_instr_len(&prog->code[ip], prog, ip);
    //        instr_lens[ip] = ilen;
    cur_addr += ilen;
  }

  if (data_mode == CXC_DATA_END) {
    str_base = cur_addr;
    for (int i = 0; i < prog->str_count; i++) {
      str_offsets[i] = cur_addr;
      cur_addr += (uint16_t)(strlen(prog->str_table[i]) + 1);
    }
    for (int i = 0; i < prog->packet.field_count; i++) {
      const CxCPacketField *f = &prog->packet.fields[i];
      if (f->is_table && f->table_len > 0) {
        tbl_offsets[i] = cur_addr;
        cur_addr += (uint16_t)(f->table_len * f->elem_size);
      }
    }
  }

  /* Resident CX_Context_Tier1 Packet Frame in RAM (BSS) */
  uint16_t pkt_size = get_packet_frame_size(prog);
  uint16_t pkt_base =
      prog->is_rom ? (data_addr ? data_addr : 0x0600u) : cur_addr;
  uint16_t eval_base = zp_t0;
  uint16_t bss_size = pkt_size;

  /* Pass-1 image size in 32 bits: the old uint16_t cur_addr wrapped past 64KB
   * and the writes below walked off the 64KB stack bin[] (the -o segfault). */
  uint32_t need = cur_addr - (uint32_t)load_addr;
  if (need > 65536u) {
    fprintf(stderr,
            "[cxc 6502 error] Binary image (%u bytes) exceeds 64KB buffer!\n",
            need);
    return 0;
  }
  if (!prog->is_rom && (uint32_t)load_addr + need > 0x10000u) {
    fprintf(
        stderr,
        "[cxc 6502 error] Binary footprint ($%04X..$%04X, %u bytes) exceeds "
        "64KB address space!\n",
        load_addr, (uint16_t)(load_addr + need - 1), need);
    return 0;
  }

  /* Pass 2: Emit Code Sequence via Jump Table */
  /* Header Trampoline (18 bytes):
   *   load_addr + 0: JMP entry_addr (3B)
   *   load_addr + 3: rts_tramp (15B: dec zp_ptr, push hi/lo, RTS) */
  uint16_t entry_addr = (prog->entry_ip < prog->code_len)
                            ? label_addrs[prog->entry_ip]
                            : code_base;
  bin[sz++] = 0x4C;
  bin[sz++] = (uint8_t)(entry_addr & 0xFF);
  bin[sz++] = (uint8_t)((entry_addr >> 8) & 0xFF);

  bin[sz++] = 0xA5; bin[sz++] = zp_ptr;
  bin[sz++] = 0xD0; bin[sz++] = 0x02;
  bin[sz++] = 0xC6; bin[sz++] = (uint8_t)(zp_ptr + 1);
  bin[sz++] = 0xC6; bin[sz++] = zp_ptr;
  bin[sz++] = 0xA5; bin[sz++] = (uint8_t)(zp_ptr + 1);
  bin[sz++] = 0x48;
  bin[sz++] = 0xA5; bin[sz++] = zp_ptr;
  bin[sz++] = 0x48;
  bin[sz++] = 0x60;

  if (data_mode == CXC_DATA_FRONT) {
    for (int i = 0; i < prog->str_count; i++) {
      const char *s = prog->str_table[i];
      size_t slen = strlen(s) + 1;
      memcpy(&bin[sz], s, slen);
      sz += slen;
    }
    for (int i = 0; i < prog->packet.field_count; i++) {
      const CxCPacketField *f = &prog->packet.fields[i];
      if (f->is_table && f->table_len > 0) {
        for (int t = 0; t < f->table_len; t++) {
          if (f->elem_size == 1) {
            bin[sz++] = (uint8_t)(f->table_data[t] & 0xFF);
          } else {
            uint16_t wval =
                resolve_table_word(prog, label_addrs, f->table_data[t]);
            bin[sz++] = (uint8_t)(wval & 0xFF);
            bin[sz++] = (uint8_t)((wval >> 8) & 0xFF);
          }
        }
      }
    }
  }

  CxCEmitter emit;
  memset(&emit, 0, sizeof(emit));
  emit.mode = EMIT_BIN;
  emit.bin = bin;
  emit.sz = sz;
  emit.cap = sizeof(bin);
  emit.prog = prog;
  emit.label_addrs = label_addrs;
  emit.str_offsets = str_offsets;
  emit.load_addr = load_addr;
  emit.str_base = str_base;
  emit.pkt_base = pkt_base;
  emit.eval_base = eval_base;
  emit.zp_ptr = zp_ptr;
  emit.zp_t0 = zp_t0;
  emit.zp_t1 = zp_t1;
  emit.tbl_offsets = tbl_offsets;

  for (int ip = 0; ip < prog->code_len; ip++) {
    emit.ip = ip;
    emit_ir_instruction(&emit, prog, ip);
  }
  sz = emit.sz;

  /* Append String and Table Data for END and LEGACY modes */
  if (data_mode == CXC_DATA_END) {
    for (int i = 0; i < prog->str_count; i++) {
      const char *s = prog->str_table[i];
      size_t slen = strlen(s) + 1;
      memcpy(&bin[sz], s, slen);
      sz += slen;
    }
    for (int i = 0; i < prog->packet.field_count; i++) {
      const CxCPacketField *f = &prog->packet.fields[i];
      if (f->is_table && f->table_len > 0) {
        for (int t = 0; t < f->table_len; t++) {
          if (f->elem_size == 1) {
            bin[sz++] = (uint8_t)(f->table_data[t] & 0xFF);
          } else {
            uint16_t wval =
                resolve_table_word(prog, label_addrs, f->table_data[t]);
            bin[sz++] = (uint8_t)(wval & 0xFF);
            bin[sz++] = (uint8_t)((wval >> 8) & 0xFF);
          }
        }
      }
    }
  }

  if (emit.overflow || sz > sizeof(bin)) {
    fprintf(
        stderr,
        "[cxc 6502 error] Pass-2 emission (%zu bytes) overran Pass-1 layout "
        "(%u bytes): length mismatch, image discarded.\n",
        sz, need);
    return 0;
  }

  FILE *fp = fopen(output_path, "wb");
  if (!fp)
    return 0;

  if (is_cxb) {
    CxbHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, "CXB\0", 4);
    const char *prof =
        (prog->machine[0] && strcmp(prog->machine, "apple2") != 0)
            ? prog->machine
            : "cxcm";
    size_t plen = strlen(prof);
    if (plen > 4)
      plen = 4;
    memcpy(hdr.profile, prof, plen);
    hdr.load_addr = load_addr;
    hdr.exec_addr = entry_addr;
    hdr.length = prog->is_rom
                     ? (uint16_t)(prog->rom_size ? prog->rom_size : 12288u)
                     : (uint16_t)sz;
    hdr.flags = prog->is_rom ? CXB_FLAG_ROM : CXB_FLAG_AUTORUN;

    if (fwrite(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
      fclose(fp);
      return 0;
    }
  }

  const char *variant_str =
      prog->is_rom
          ? "ROM Image"
          : (prog->is_high_ram ? "High-RAM / Language Card" : "Standard RAM");
  if (is_cxb) {
    const char *prof =
        (prog->machine[0] && strcmp(prog->machine, "apple2") != 0)
            ? prog->machine
            : "cxcm";
    printf("  * Footprint: %zu bytes code/const ($%04X..$%04X) | CXB Container "
           "[profile: %s, exec: $%04X]\n",
           sz, load_addr, (uint16_t)(load_addr + (sz ? sz - 1 : 0)), prof,
           entry_addr);
  } else {
    printf("  * Footprint: %zu bytes code/const ($%04X..$%04X) | %u bytes RAM "
           "heap ($%04X) | Variant: %s\n",
           sz, load_addr, (uint16_t)(load_addr + (sz ? sz - 1 : 0)), bss_size,
           pkt_base, variant_str);
  }

  if (prog->is_rom) {
    uint32_t rom_sz = prog->rom_size ? prog->rom_size : 12288u;
    if (sz + 6 > rom_sz) {
      fprintf(stderr,
              "[cxc 6502 error] Binary footprint (%zu bytes + 6B vectors) "
              "exceeds ROM ceiling (%u bytes)!\n",
              sz, rom_sz);
      fclose(fp);
      return 0;
    }
    uint8_t *rom_buf = (uint8_t *)malloc(rom_sz);
    if (!rom_buf) {
      fclose(fp);
      return 0;
    }
    memset(rom_buf, 0xFF, rom_sz);
    memcpy(rom_buf, bin, sz);

    /* 6502 Hardware Vectors at top of ROM ($FFFA..$FFFF): NMI, RESET, IRQ/BRK
     */
    rom_buf[rom_sz - 6] = (uint8_t)(load_addr & 0xFF);
    rom_buf[rom_sz - 5] = (uint8_t)((load_addr >> 8) & 0xFF);
    rom_buf[rom_sz - 4] = (uint8_t)(load_addr & 0xFF);
    rom_buf[rom_sz - 3] = (uint8_t)((load_addr >> 8) & 0xFF);
    rom_buf[rom_sz - 2] = (uint8_t)(load_addr & 0xFF);
    rom_buf[rom_sz - 1] = (uint8_t)((load_addr >> 8) & 0xFF);

    size_t written = fwrite(rom_buf, 1, rom_sz, fp);
    free(rom_buf);
    fclose(fp);
    return (written == rom_sz) ? 1 : 0;
  }

  if (prog->is_high_ram && (uint32_t)load_addr + sz + bss_size > 0xFFFAu) {
    fprintf(stderr,
            "[cxc 6502 error] High-RAM footprint ($%04X..$%04X) exceeds $FFFA "
            "vector ceiling!\n",
            load_addr, (uint16_t)(load_addr + sz + bss_size));
    fclose(fp);
    return 0;
  }

  /* Raw flat binary machine code */
  if (fwrite(bin, 1, sz, fp) != sz) {
    fclose(fp);
    return 0;
  }

  fclose(fp);
  return 1;
}

int cxc_target_6502_emit(const CxCProgram *prog, const char *format,
                         const char *out_path) {
  const char *target_inc = NULL;
  if (!prog || !format || !out_path)
    return 0;

  uint32_t rom_sz = prog->rom_size ? prog->rom_size : 12288u;
  uint16_t load_addr = prog->org ? prog->org : 0x0800u;
  if (prog->is_rom && prog->org == 0x0800u) {
    load_addr = (uint16_t)(0x10000u - rom_sz);
  } else if (prog->is_high_ram && prog->org == 0x0800u) {
    load_addr = 0xD000u;
  }

  if (strcasecmp(format, "asm") == 0 || strcasecmp(format, "s") == 0) {
    return emit_6502_assembly(prog, out_path, target_inc);
  }
  if (strcasecmp(format, "bin") == 0) {
    return emit_6502_binary(prog, out_path, load_addr, target_inc, false);
  }
  if (strcasecmp(format, "cxb") == 0) {
    return emit_6502_binary(prog, out_path, load_addr, target_inc, true);
  }
  return 0;
}
