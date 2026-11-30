#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cxc_codegen.h"

static const char *op_name(CxCOpcode op) {
    switch (op) {
        case OP_NOP: return "NOP";
        case OP_LOAD_IMM: return "LOAD_IMM";
        case OP_LOAD_FIELD: return "LOAD_FIELD";
        case OP_STORE_FIELD: return "STORE_FIELD";
        case OP_MOV: return "MOV";
        case OP_ADD: return "ADD";
        case OP_SUB: return "SUB";
        case OP_MUL: return "MUL";
        case OP_DIV: return "DIV";
        case OP_MOD: return "MOD";
        case OP_AND: return "AND";
        case OP_OR: return "OR";
        case OP_XOR: return "XOR";
        case OP_SHL: return "SHL";
        case OP_SHR: return "SHR";
        case OP_CMP_EQ: return "CMP_EQ";
        case OP_CMP_NE: return "CMP_NE";
        case OP_CMP_LT: return "CMP_LT";
        case OP_CMP_LE: return "CMP_LE";
        case OP_CMP_GT: return "CMP_GT";
        case OP_CMP_GE: return "CMP_GE";
        case OP_CMP_LTS: return "CMP_LTS";
        case OP_CMP_LES: return "CMP_LES";
        case OP_NOT: return "NOT";
        case OP_JMP: return "JMP";
        case OP_JZ: return "JZ";
        case OP_JNZ: return "JNZ";
        case OP_LOAD_ELEM: return "LOAD_ELEM";
        case OP_STORE_ELEM: return "STORE_ELEM";
        case OP_LOAD_ELEM_U8: return "LOAD_EL_U8";
        case OP_STORE_ELEM_U8: return "STORE_EL_U8";
        case OP_PEEK_U8: return "PEEK_U8";
        case OP_PEEK_U16: return "PEEK_U16";
        case OP_POKE_U8: return "POKE_U8";
        case OP_POKE_U16: return "POKE_U16";
        case OP_GET_CPUREG: return "GET_CPUREG";
        case OP_SET_CPUREG: return "SET_CPUREG";
        case OP_LOAD_STR: return "LOAD_STR";
        case OP_CALL_INTERNAL: return "CALL_INT";
        case OP_CALL_SYS: return "CALL_CX";
        case OP_RET: return "RET";
        case OP_YIELD: return "YIELD";
        case OP_HALT: return "HALT";
        case OP_SWAP: return "SWAP";
        default: return "UNKNOWN";
    }
}

void cxc_disasm_program(const CxCProgram *prog) {
    if (!prog) return;

    printf("=================================================================\n");
    printf("         CXC INTERMEDIATE REPRESENTATION DISASSEMBLY             \n");
    printf("         Module: %s  |  Code Length: %d instructions            \n", prog->module_name, prog->code_len);
    printf("=================================================================\n");
    printf("  IP   | OPCODE       | DST | SRC | IMM / TARGET OFFSET | LINE   \n");
    printf("-------+--------------+-----+-----+---------------------+--------\n");

    for (int i = 0; i < prog->code_len; i++) {
        const CxCInstr *in = &prog->code[i];
        printf(" %04d  | %-12s | t%-2d | t%-2d | %-19u | L%-5d\n",
               i, op_name(in->opcode), in->r_dst, in->r_src, in->imm_or_offset, in->line);
    }
    printf("=================================================================\n");
}

void cxc_dump_symbols(const CxCProgram *prog) {
    if (!prog) return;

    printf("=================================================================\n");
    printf("                     CXC SYMBOL TABLE                            \n");
    printf("  Module: %-20s | Imports: %d\n", prog->module_name, prog->import_count);
    for (int im = 0; im < prog->import_count; im++) {
        printf("    * Imported Module: %-15s (from '%s')\n", prog->imports[im].name, prog->imports[im].filepath);
    }
    printf("=================================================================\n");
    printf("  INDEX | SYMBOL NAME          | HASH       | TYPE     | VISIBILITY | OFFSET / IP\n");
    printf("--------+----------------------+------------+----------+------------+------------\n");

    for (int i = 0; i < prog->symbols.count; i++) {
        const CxCSymbol *s = &prog->symbols.symbols[i];
        const char *type_str = "VAR";
        if (s->type == SYM_CPUREG) type_str = "CPUREG";
        else if (s->type == SYM_FIELD) type_str = "FIELD";
        else if (s->type == SYM_FUNC) type_str = (s->is_step ? "STEP" : "FUNC");
        else if (s->type == SYM_EXTERN_SYS) type_str = "EXTERN";

        const char *vis_str = s->is_exported ? "EXPORT" : "PRIVATE";
        if (s->type == SYM_CPUREG) vis_str = "PREDEFINED";
        else if (s->type == SYM_FIELD) vis_str = "PACKET";
        if (s->type == SYM_EXTERN_SYS) vis_str = "EXTERN";

        if (s->type == SYM_FUNC) {
            printf("  %03d   | %-20s | 0x%08X | %-8s | %-10s | IP %04d\n",
                   i, s->name, s->hash, type_str, vis_str, s->func_entry_ip);
        } else {
            printf("  %03d   | %-20s | 0x%08X | %-8s | %-10s | +%02u\n",
                   i, s->name, s->hash, type_str, vis_str, s->offset);
        }
    }
    printf("=================================================================\n");
}