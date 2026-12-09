#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cxc_optimizer.h"

/* Helper: Check if an IP is a branch/call/entry target */
static bool is_ir_target(const CxCProgram *prog, int target_ip) {
    if (prog->entry_ip == target_ip) return true;
    for (int s = 0; s < prog->symbols.count; s++) {
        if (prog->symbols.symbols[s].type == SYM_FUNC &&
            prog->symbols.symbols[s].func_entry_ip == target_ip) {
            return true;
        }
    }
    for (int i = 0; i < prog->code_len; i++) {
        const CxCInstr *in = &prog->code[i];
        if (in->opcode == OP_JMP || in->opcode == OP_JZ ||
            in->opcode == OP_JNZ || in->opcode == OP_CALL_INTERNAL) {
            if ((int)in->imm_or_offset == target_ip) return true;
        }
    }
    return false;
}

/* Pass 1: Constant Folding across immediate patterns */
int cxc_opt_pass_constant_folding(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;
    int folded = 0;

    for (int i = 0; i < prog->code_len - 2; i++) {
        if (is_ir_target(prog, i + 1) || is_ir_target(prog, i + 2)) continue;
        CxCInstr *in0 = &prog->code[i];
        CxCInstr *in1 = &prog->code[i + 1];
        CxCInstr *in2 = &prog->code[i + 2];

        if (in0->opcode == OP_LOAD_IMM && in0->r_src == 0 &&
            in1->opcode == OP_LOAD_IMM && in1->r_src == 0) {
            uint8_t rA = in0->r_dst;
            uint8_t rB = in1->r_dst;
            uint16_t imm1 = in0->imm_or_offset;
            uint16_t imm2 = in1->imm_or_offset;

            if (in2->r_dst == rA && in2->r_src == rB) {
                uint16_t res = 0;
                bool can_fold = true;

                switch (in2->opcode) {
                    case OP_ADD: res = (uint16_t)(imm1 + imm2); break;
                    case OP_SUB: res = (uint16_t)(imm1 - imm2); break;
                    case OP_MUL: res = (uint16_t)(imm1 * imm2); break;
                    case OP_DIV:
                        if (imm2 != 0) res = (uint16_t)(imm1 / imm2);
                        else can_fold = false;
                        break;
                    case OP_MOD:
                        if (imm2 != 0) res = (uint16_t)(imm1 % imm2);
                        else can_fold = false;
                        break;
                    case OP_AND: res = (uint16_t)(imm1 & imm2); break;
                    case OP_OR:  res = (uint16_t)(imm1 | imm2); break;
                    case OP_XOR: res = (uint16_t)(imm1 ^ imm2); break;
                    case OP_SHL: res = (uint16_t)(imm1 << (imm2 & 0x0F)); break;
                    case OP_SHR: res = (uint16_t)(imm1 >> (imm2 & 0x0F)); break;
                    case OP_CMP_EQ: res = (imm1 == imm2) ? 1 : 0; break;
                    case OP_CMP_NE: res = (imm1 != imm2) ? 1 : 0; break;
                    case OP_CMP_LT: res = (imm1 < imm2) ? 1 : 0; break;
                    case OP_CMP_LE: res = (imm1 <= imm2) ? 1 : 0; break;
                    case OP_CMP_GT: res = (imm1 > imm2) ? 1 : 0; break;
                    case OP_CMP_GE: res = (imm1 >= imm2) ? 1 : 0; break;
                    case OP_CMP_LTS: res = ((int16_t)imm1 < (int16_t)imm2) ? 1 : 0; break;
                    case OP_CMP_LES: res = ((int16_t)imm1 <= (int16_t)imm2) ? 1 : 0; break;
                    default: can_fold = false; break;
                }

                if (can_fold) {
                    in0->imm_or_offset = res;
                    in1->opcode = OP_NOP;
                    in2->opcode = OP_NOP;
                    folded++;
                    if (stats) {
                        stats->constants_folded++;
                        stats->bytes_saved += 16;
                        stats->cycles_saved += 18;
                    }
                }
            }
        }
    }

    return folded;
}

/* Pass 2: Algebraic Simplification & Strength Reduction */
int cxc_opt_pass_algebraic_simplification(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;
    int simplified = 0;

    for (int i = 0; i < prog->code_len - 1; i++) {
        if (is_ir_target(prog, i + 1)) continue;
        CxCInstr *in0 = &prog->code[i];
        CxCInstr *in1 = &prog->code[i + 1];

        if (in0->opcode == OP_LOAD_IMM && in0->r_src == 0 && in1->r_src == in0->r_dst) {
            uint16_t imm = in0->imm_or_offset;

            /* Identity: x + 0 -> x, x - 0 -> x */
            if ((in1->opcode == OP_ADD || in1->opcode == OP_SUB) && imm == 0) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_NOP;
                simplified++;
                if (stats) {
                    stats->instructions_removed += 2;
                    stats->bytes_saved += 20;
                    stats->cycles_saved += 22;
                }
            }
            /* Identity: x * 1 -> x, x / 1 -> x */
            else if ((in1->opcode == OP_MUL || in1->opcode == OP_DIV) && imm == 1) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_NOP;
                simplified++;
                if (stats) {
                    stats->instructions_removed += 2;
                    stats->bytes_saved += 40;
                    stats->cycles_saved += 60;
                }
            }
            /* Strength Reduction: x * 2 -> x << 1 */
            else if (in1->opcode == OP_MUL && imm == 2) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_SHL;
                in1->r_src  = 0;
                simplified++;
                if (stats) {
                    stats->idioms_matched++;
                    stats->bytes_saved += 35;
                    stats->cycles_saved += 50;
                }
            }
            /* Strength Reduction: x * 4 -> (x << 1) << 1 */
            else if (in1->opcode == OP_MUL && imm == 4) {
                in0->opcode = OP_SHL;
                in0->r_dst  = in1->r_dst;
                in0->r_src  = 0;
                in1->opcode = OP_SHL;
                in1->r_src  = 0;
                simplified++;
                if (stats) {
                    stats->idioms_matched++;
                    stats->bytes_saved += 35;
                    stats->cycles_saved += 50;
                }
            }
            /* Strength Reduction: x / 2 -> x >> 1 */
            else if (in1->opcode == OP_DIV && imm == 2) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_SHR;
                in1->r_src  = 0;
                simplified++;
                if (stats) {
                    stats->idioms_matched++;
                    stats->bytes_saved += 35;
                    stats->cycles_saved += 50;
                }
            }
            /* Identity: x & 65535 -> x, x | 0 -> x, x ^ 0 -> x, x << 0 -> x, x >> 0 -> x */
            else if ((in1->opcode == OP_AND && imm == 65535) ||
                     ((in1->opcode == OP_OR || in1->opcode == OP_XOR ||
                       in1->opcode == OP_SHL || in1->opcode == OP_SHR) && imm == 0)) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_NOP;
                simplified++;
                if (stats) {
                    stats->instructions_removed += 2;
                    stats->bytes_saved += 20;
                    stats->cycles_saved += 20;
                }
            }
        }
    }

    return simplified;
}

/* Pass 3: Redundant Load/Store Elimination */
int cxc_opt_pass_redundant_load_store(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;
    int eliminated = 0;

    for (int i = 0; i < prog->code_len - 1; i++) {
        if (is_ir_target(prog, i + 1)) continue;
        CxCInstr *in0 = &prog->code[i];
        CxCInstr *in1 = &prog->code[i + 1];

        /* Pattern:
         *   STORE_FIELD rA, offset
         *   LOAD_FIELD  rA, offset  (Same register & offset immediately reloaded before RET/HALT/STORE)
         */
        if (in0->opcode == OP_STORE_FIELD && in1->opcode == OP_LOAD_FIELD) {
            if (in0->imm_or_offset == in1->imm_or_offset && in0->r_dst == in1->r_dst) {
                if (i + 2 < prog->code_len &&
                    (prog->code[i + 2].opcode == OP_RET || prog->code[i + 2].opcode == OP_HALT)) {
                    in1->opcode = OP_NOP;
                    eliminated++;
                    if (stats) {
                        stats->instructions_removed++;
                        stats->bytes_saved += 8;
                        stats->cycles_saved += 8;
                    }
                }
            }
        }

        /* Pattern: Double Store to same offset without read */
        if (in0->opcode == OP_STORE_FIELD && in1->opcode == OP_STORE_FIELD) {
            if (in0->imm_or_offset == in1->imm_or_offset) {
                in0->opcode = OP_NOP;
                eliminated++;
                if (stats) {
                    stats->instructions_removed++;
                    stats->bytes_saved += 8;
                    stats->cycles_saved += 8;
                }
            }
        }

        /* Pattern: (expr & 255) stored immediately into 8-bit field (r_src == 1) */
        if (i + 2 < prog->code_len && !is_ir_target(prog, i + 2)) {
            CxCInstr *in2 = &prog->code[i + 2];
            if (in0->opcode == OP_LOAD_IMM && in0->r_src == 0 && in0->imm_or_offset == 255 &&
                in1->opcode == OP_AND && in1->r_src == in0->r_dst && in1->r_dst != in0->r_dst &&
                in2->opcode == OP_STORE_FIELD && in2->r_dst == in1->r_dst && in2->r_src == 1 &&
                (i + 3 >= prog->code_len || prog->code[i + 3].opcode != OP_RET)) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_NOP;
                eliminated += 2;
                if (stats) {
                    stats->instructions_removed += 2;
                    stats->bytes_saved += 20;
                    stats->cycles_saved += 20;
                }
            }
        }
    }

    return eliminated;
}

/* Pass 4: Status Flag Check & Condition Optimization */
int cxc_opt_pass_status_flags(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;
    int optimized = 0;

    for (int i = 0; i < prog->code_len - 2; i++) {
        if (is_ir_target(prog, i + 1) || is_ir_target(prog, i + 2)) continue;
        CxCInstr *in0 = &prog->code[i];
        CxCInstr *in1 = &prog->code[i + 1];
        CxCInstr *in2 = &prog->code[i + 2];

        /* Redundant comparison against zero before branch */
        if (in0->opcode == OP_LOAD_IMM && in0->r_src == 0 && in0->imm_or_offset == 0) {
            uint8_t zero_reg = in0->r_dst;
            if (in1->opcode == OP_CMP_NE && in1->r_src == zero_reg) {
                uint8_t flag_reg = in1->r_dst;
                if ((in2->opcode == OP_JNZ || in2->opcode == OP_JZ) && in2->r_dst == flag_reg) {
                    in0->opcode = OP_NOP;
                    in1->opcode = OP_NOP;
                    optimized += 2;
                    if (stats) {
                        stats->flags_optimized++;
                        stats->branches_collapsed++;
                        stats->bytes_saved += 4;
                        stats->cycles_saved += 6;
                    }
                }
            }
        }
    }

    /* Inversion followed by conditional jump: NOT rA + JZ/JNZ -> JNZ/JZ */
    for (int i = 0; i < prog->code_len - 1; i++) {
        if (is_ir_target(prog, i + 1)) continue;
        CxCInstr *in0 = &prog->code[i];
        CxCInstr *in1 = &prog->code[i + 1];

        if (in0->opcode == OP_NOT) {
            if (in1->opcode == OP_JZ && in1->r_dst == in0->r_dst) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_JNZ;
                optimized++;
                if (stats) {
                    stats->branches_collapsed++;
                    stats->bytes_saved += 2;
                    stats->cycles_saved += 2;
                }
            } else if (in1->opcode == OP_JNZ && in1->r_dst == in0->r_dst) {
                in0->opcode = OP_NOP;
                in1->opcode = OP_JZ;
                optimized++;
                if (stats) {
                    stats->branches_collapsed++;
                    stats->bytes_saved += 2;
                    stats->cycles_saved += 2;
                }
            }
        }
    }

    return optimized;
}

/* Pass 5: Dead Code & Redundant Jump Elimination */
int cxc_opt_pass_dead_code_elimination(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;
    int eliminated = 0;

    for (int i = 0; i < prog->code_len; i++) {
        CxCInstr *in = &prog->code[i];

        /* JMP to immediately next instruction */
        if (in->opcode == OP_JMP) {
            int next_valid = i + 1;
            while (next_valid < prog->code_len && prog->code[next_valid].opcode == OP_NOP) {
                next_valid++;
            }
            if ((int)in->imm_or_offset == next_valid) {
                in->opcode = OP_NOP;
                eliminated++;
                if (stats) {
                    stats->instructions_removed++;
                    stats->bytes_saved += 3;
                    stats->cycles_saved += 3;
                }
            }
        }
    }

    /* Uncalled Function & Reachability Analysis */
    if (prog->entry_ip < prog->code_len) {
        bool reachable[CXC_MAX_CODE_SIZE];
        memset(reachable, 0, sizeof(reachable));

        int queue[CXC_MAX_CODE_SIZE];
        int q_head = 0, q_tail = 0;

        queue[q_tail++] = prog->entry_ip;
        reachable[prog->entry_ip] = true;

        for (int s = 0; s < prog->symbols.count; s++) {
            if (prog->symbols.symbols[s].type == SYM_FUNC &&
                (prog->symbols.symbols[s].is_exported || prog->symbols.symbols[s].is_referenced)) {
                int f_ip = prog->symbols.symbols[s].func_entry_ip;
                if (f_ip >= 0 && f_ip < prog->code_len && !reachable[f_ip]) {
                    queue[q_tail++] = f_ip;
                    reachable[f_ip] = true;
                }
            }
        }

        for (int f = 0; f < prog->packet.field_count; f++) {
            const CxCPacketField *pf = &prog->packet.fields[f];
            if (pf->is_table && pf->table_len > 0) {
                for (int t = 0; t < pf->table_len; t++) {
                    uint32_t rv = (uint32_t)pf->table_data[t];
                    if (rv & CXC_TBL_FUNC_TAG) {
                        int f_ip = (int)(rv & 0xFFFFu);
                        if (f_ip >= 0 && f_ip < prog->code_len && !reachable[f_ip]) {
                            queue[q_tail++] = f_ip;
                            reachable[f_ip] = true;
                        }
                    }
                }
            }
        }

        for (int i = 0; i < prog->code_len; i++) {
            if (prog->code[i].opcode == OP_LOAD_IMM && prog->code[i].r_src == 1) {
                int f_ip = (int)prog->code[i].imm_or_offset;
                if (f_ip >= 0 && f_ip < prog->code_len && !reachable[f_ip]) {
                    queue[q_tail++] = f_ip;
                    reachable[f_ip] = true;
                }
            }
        }

        while (q_head < q_tail) {
            int ip = queue[q_head++];
            if (ip < 0 || ip >= prog->code_len) continue;

            CxCInstr *in = &prog->code[ip];
            if (in->opcode == OP_NOP) {
                if (ip + 1 < prog->code_len && !reachable[ip + 1]) {
                    reachable[ip + 1] = true;
                    queue[q_tail++] = ip + 1;
                }
                continue;
            }

            if (in->opcode == OP_RET || in->opcode == OP_HALT) {
                continue;
            } else if (in->opcode == OP_JMP) {
                int target = in->imm_or_offset;
                if (target >= 0 && target < prog->code_len && !reachable[target]) {
                    reachable[target] = true;
                    queue[q_tail++] = target;
                }
            } else if (in->opcode == OP_JZ || in->opcode == OP_JNZ) {
                int target = in->imm_or_offset;
                if (target >= 0 && target < prog->code_len && !reachable[target]) {
                    reachable[target] = true;
                    queue[q_tail++] = target;
                }
                if (ip + 1 < prog->code_len && !reachable[ip + 1]) {
                    reachable[ip + 1] = true;
                    queue[q_tail++] = ip + 1;
                }
            } else if (in->opcode == OP_CALL_INTERNAL) {
                int callee = in->imm_or_offset;
                if (callee >= 0 && callee < prog->code_len && !reachable[callee]) {
                    reachable[callee] = true;
                    queue[q_tail++] = callee;
                }
                if (ip + 1 < prog->code_len && !reachable[ip + 1]) {
                    reachable[ip + 1] = true;
                    queue[q_tail++] = ip + 1;
                }
            } else {
                if (ip + 1 < prog->code_len && !reachable[ip + 1]) {
                    reachable[ip + 1] = true;
                    queue[q_tail++] = ip + 1;
                }
            }
        }

        for (int i = 0; i < prog->code_len; i++) {
            if (!reachable[i] && prog->code[i].opcode != OP_NOP) {
                prog->code[i].opcode = OP_NOP;
                eliminated++;
                if (stats) {
                    stats->instructions_removed++;
                    stats->bytes_saved += 3;
                    stats->cycles_saved += 3;
                }
            }
        }
    }

    return eliminated;
}

/* Pass 6: NOP Compaction and Jump Target Adjustment */
int cxc_opt_pass_compact_nops(CxCProgram *prog, CxCOptimizerStats *stats) {
    if (!prog) return 0;

    int remap[CXC_MAX_CODE_SIZE];
    int new_len = 0;

    for (int i = 0; i < prog->code_len; i++) {
        if (prog->code[i].opcode != OP_NOP) {
            remap[i] = new_len++;
        } else {
            remap[i] = -1;
        }
    }

    if (new_len == prog->code_len) {
        return 0;
    }

    for (int i = 0; i < prog->code_len; i++) {
        if (remap[i] == -1) {
            int target = i + 1;
            while (target < prog->code_len && remap[target] == -1) {
                target++;
            }
            remap[i] = (target < prog->code_len) ? remap[target] : new_len;
        }
    }

    int write_idx = 0;
    for (int i = 0; i < prog->code_len; i++) {
        if (prog->code[i].opcode != OP_NOP) {
            CxCInstr in = prog->code[i];
            if (in.opcode == OP_JMP || in.opcode == OP_JZ || in.opcode == OP_JNZ || in.opcode == OP_CALL_INTERNAL ||
                (in.opcode == OP_LOAD_IMM && in.r_src == 1)) {
                if (in.imm_or_offset < prog->code_len) {
                    in.imm_or_offset = (uint16_t)remap[in.imm_or_offset];
                }
            }
            prog->code[write_idx++] = in;
        }
    }

    if (prog->entry_ip < prog->code_len) {
        prog->entry_ip = (uint16_t)remap[prog->entry_ip];
    }

    for (int f = 0; f < prog->packet.field_count; f++) {
        CxCPacketField *pf = &prog->packet.fields[f];
        if (pf->is_table && pf->table_len > 0) {
            for (int t = 0; t < pf->table_len; t++) {
                uint32_t rv = (uint32_t)pf->table_data[t];
                if (rv & CXC_TBL_FUNC_TAG) {
                    uint16_t old_ip = (uint16_t)(rv & 0xFFFFu);
                    if (old_ip < prog->code_len) {
                        pf->table_data[t] = (int32_t)((uint32_t)remap[old_ip] | CXC_TBL_FUNC_TAG);
                    }
                }
            }
        }
    }

    for (int s = 0; s < prog->symbols.count; s++) {
        CxCSymbol *sym = &prog->symbols.symbols[s];
        if (sym->type == SYM_FUNC) {
            if (sym->offset < prog->code_len) {
                sym->offset = (uint16_t)remap[sym->offset];
            }
            if (sym->func_entry_ip >= 0 && sym->func_entry_ip < prog->code_len) {
                sym->func_entry_ip = (uint16_t)remap[sym->func_entry_ip];
            }
        }
    }

    int removed = prog->code_len - write_idx;
    prog->code_len = (uint16_t)write_idx;

    if (stats) {
        stats->instructions_removed += removed;
    }

    return removed;
}

/* Master Pipeline Runner */
int cxc_optimize_program(CxCProgram *prog, int opt_level, CxCOptimizerStats *stats) {
    if (!prog || opt_level <= 0) return 0;

    if (stats) {
        memset(stats, 0, sizeof(*stats));
        stats->opt_level = opt_level;
    }

    int total_changes = 0;

    total_changes += cxc_opt_pass_constant_folding(prog, stats);
    total_changes += cxc_opt_pass_algebraic_simplification(prog, stats);
    total_changes += cxc_opt_pass_redundant_load_store(prog, stats);
    total_changes += cxc_opt_pass_status_flags(prog, stats);
    total_changes += cxc_opt_pass_dead_code_elimination(prog, stats);

    if (opt_level >= 2 && total_changes > 0) {
        cxc_opt_pass_constant_folding(prog, stats);
        cxc_opt_pass_algebraic_simplification(prog, stats);
        cxc_opt_pass_redundant_load_store(prog, stats);
        cxc_opt_pass_status_flags(prog, stats);
        cxc_opt_pass_dead_code_elimination(prog, stats);
    }

    cxc_opt_pass_compact_nops(prog, stats);

    return total_changes;
}
