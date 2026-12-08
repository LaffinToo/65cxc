#ifndef CXC_PARSER_H
#define CXC_PARSER_H

#include "cxc.h"
#include "cxc_lexer.h"
#include "cxc_packet.h"
#include "cxc_symbols.h"

typedef enum {
    OP_NOP = 0,
    OP_LOAD_IMM,       /* rX = imm16 */
    OP_LOAD_FIELD,     /* rX = packet[offset] */
    OP_STORE_FIELD,    /* packet[offset] = rX */
    OP_MOV,            /* rX = rY */
    OP_ADD,            /* rX += rY */
    OP_SUB,            /* rX -= rY */
    OP_MUL,            /* rX *= rY */
    OP_DIV,            /* rX /= rY */
    OP_MOD,            /* rX %= rY */
    OP_AND,            /* rX &= rY */
    OP_OR,             /* rX |= rY */
    OP_XOR,            /* rX ^= rY */
    OP_SHL,            /* rX <<= rY */
    OP_SHR,            /* rX >>= rY */
    OP_CMP_EQ,         /* rX = (rX == rY) */
    OP_CMP_NE,         /* rX = (rX != rY) */
    OP_CMP_LT,         /* rX = (rX < rY) unsigned */
    OP_CMP_LE,         /* rX = (rX <= rY) unsigned */
    OP_CMP_GT,         /* rX = (rX > rY) unsigned */
    OP_CMP_GE,         /* rX = (rX >= rY) unsigned */
    OP_CMP_LTS,        /* rX = (rX <s rY) signed */
    OP_CMP_LES,        /* rX = (rX <=s rY) signed */
    OP_NOT,            /* rX = !rX */
    OP_JMP,            /* IP = target */
    OP_JZ,             /* if (!rX) IP = target */
    OP_JNZ,            /* if (rX) IP = target */
    OP_LOAD_ELEM,      /* r_dst = packet[imm_or_offset + (r_src * 2)] */
    OP_STORE_ELEM,     /* packet[imm_or_offset + (r_src * 2)] = r_dst */
    OP_LOAD_ELEM_U8,   /* r_dst = (uint8_t)packet[imm_or_offset + r_src] */
    OP_STORE_ELEM_U8,  /* packet[imm_or_offset + r_src] = (uint8_t)r_dst */
    OP_PEEK_U8,        /* r_dst = mem8[(r_src == 0xFF ? 0 : r_src) + imm_or_offset] */
    OP_PEEK_U16,       /* r_dst = mem16[(r_src == 0xFF ? 0 : r_src) + imm_or_offset] */
    OP_POKE_U8,        /* mem8[(r_src == 0xFF ? 0 : r_src) + imm_or_offset] = (uint8_t)r_dst */
    OP_POKE_U16,       /* mem16[(r_src == 0xFF ? 0 : r_src) + imm_or_offset] = r_dst */
    OP_GET_CPUREG,     /* r_dst = cpu_reg[r_src] */
    OP_SET_CPUREG,     /* cpu_reg[r_src] = (r_dst == 0xFF ? imm : r_dst) */
    OP_LOAD_STR,       /* r_dst = str_table[imm_or_offset] */
    OP_CALL_INTERNAL,  /* Call function at IP */
    OP_CALL_IND,       /* Call function at IP held in r_dst */
    OP_CALL_SYS,     /* Call external System Coord */
    OP_RET,            /* return rX */
    OP_YIELD,          /* yield cooperative */
    OP_HALT,           /* halt execution */
    OP_SWAP            /* swap registers / variables / cpu regs */
} CxCOpcode;

typedef enum {
    CPU_REG_NONE = -1,
    CPU_REG_A = 0,     /* 8-bit Accumulator (_A) */
    CPU_REG_X,         /* 8-bit X Index (_X) */
    CPU_REG_Y,         /* 8-bit Y Index (_Y) */
    CPU_REG_SP,        /* 8-bit Stack Pointer (_SP) */
    CPU_REG_PC,        /* 16-bit Program Counter (_PC) */
    CPU_REG_AX,        /* 16-bit Composite: A=hi, X=lo (_AX) */
    CPU_REG_XA,        /* 16-bit Composite: X=hi, A=lo (_XA) */
    CPU_REG_AY,        /* 16-bit Composite: A=hi, Y=lo (_AY) */
    CPU_REG_YA,        /* 16-bit Composite: Y=hi, A=lo (_YA) */
    CPU_REG_XY,        /* 16-bit Composite: X=hi, Y=lo (_XY) */
    CPU_REG_YX         /* 16-bit Composite: Y=hi, X=lo (_YX) */
} CxCCpuReg;

#define CXC_ADDR_IMM    0xFFu
#define CXC_CPUREG_INC  0xFEu
#define CXC_CPUREG_XFER 0x80u
#define CXC_TBL_FUNC_TAG 0x40000000u
#define CXC_MAX_STRINGS 256
#define CXC_MAX_IMPORTS 16
#define CXC_MAX_FIXUPS  128

typedef struct {
    char           name[64];
    char           filepath[256];
    CxCSymbolTable symbols;
    CxCPacketDef   packet;
    bool           is_loaded;
} CxCImportedModule;


typedef struct {
    CxCOpcode opcode;
    uint8_t   r_dst;       /* Destination register index (0..7) */
    uint8_t   r_src;       /* Source register index (0..7, or CXC_ADDR_IMM) */
    uint16_t  imm_or_offset; /* Immediate value, field offset, or target IP */
    int       line;        /* Source line for debugging */
} CxCInstr;

#define CXC_MAX_LIBRARIES 8

struct CxCProgram_s;

typedef struct {
    char                 name[64];
    char                 filepath[256];
    struct CxCProgram_s *prog;
} CxCLibrary;

typedef struct CxCProgram_s {
    char              module_name[64];
    char              source_path[256];
    CxCPacketDef      packet;
    CxCSymbolTable    symbols;
    CxCInstr          code[CXC_MAX_CODE_SIZE];
    int               code_len;
    int               entry_ip;
    char              str_table[CXC_MAX_STRINGS][256];
    int               str_count;
    CxCImportedModule imports[CXC_MAX_IMPORTS];
    int               import_count;
    CxCLibrary        libraries[CXC_MAX_LIBRARIES];
    int               library_count;
    uint16_t          org;             /* Code origin (default: 0x0800) */
    uint8_t           data_mode;       /* Data placement mode: 0=End (default), 1=Front */
    uint16_t          data_addr;       /* External data address for Mode 2 */
    bool              has_custom_zp;   /* Explicit user-provided -zp addresses */
    uint8_t           zp_ptr;          /* Custom 2-byte indirect pointer base ($00..$FE) */
    uint8_t           zp_t0;           /* Custom 2-byte eval scratch t0 base ($00..$FE) */
    uint8_t           zp_t1;           /* Custom 2-byte eval scratch t1 base ($00..$FE) */
    bool              is_rom;          /* Target ROM image mode */
    bool              is_high_ram;     /* Target High-RAM / Language Card mode */
    uint32_t          rom_size;        /* ROM ceiling in bytes (8192, 12288, 16384) */
    uint8_t           cpu_model;       /* CPU target: 0=65C02 (default), 1=6502 (NMOS) */
    char              machine[32];     /* Target machine name: "apple2", "c64", etc. */
    int               packet_type_count;
    CxCPacketType     packet_types[16];
} CxCProgram;

#define CXC_MAX_LOOP_DEPTH 16
#define CXC_MAX_BREAKS     32
#define MAX_TABLE_FIXUPS   64

typedef struct {
    char table_name[32];
    int  element_index;
    char func_name[32];
} TableFwdFixup;

typedef struct {
    int break_ips[CXC_MAX_BREAKS];
    int break_count;
} CxCLoopContext;

typedef struct {
    CxCLexer        lexer;
    CxCToken        current;
    CxCToken        previous;
    CxCProgram     *prog;
    int             pass;        /* 1 = Symbol & layout resolution, 2 = Direct code & table emit */
    bool            had_error;
    bool            last_expr_signed;
    TableFwdFixup   table_fixups[MAX_TABLE_FIXUPS];
    int             table_fixup_count;
    CxCLoopContext  loops[CXC_MAX_LOOP_DEPTH];
    int             loop_depth;
} CxCParser;

void                 cxc_program_init(CxCProgram *prog);
const CxCPacketType *cxc_program_find_packet_type(const CxCProgram *prog, const char *name);
CxCPacketType       *cxc_program_add_packet_type(CxCProgram *prog, const char *name);
int                  cxc_parse_source(CxCProgram *prog, const char *source);
int  cxc_parse_file(CxCProgram *prog, const char *filepath);

/* Hardware CPU Register Mapping (_A, _X, _Y, _SP, _AX, _XA, _AY, _YA, _XY, _YX) */
int         cxc_resolve_cpu_reg(const char *name);
const char *cxc_cpu_reg_name(int reg_id);

#endif /* CXC_PARSER_H */
