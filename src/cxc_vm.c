#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cxc_vm.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#include <io.h>
static inline int cx_con_kbhit(void) {
    if (!_isatty(_fileno(stdin))) {
        int c = fgetc(stdin);
        if (c == EOF) return 0;
        ungetc(c, stdin);
        return 1;
    }
    return _kbhit();
}
static inline int cx_con_getch(void) {
    if (!_isatty(_fileno(stdin))) {
        int c = fgetc(stdin);
        return (c == EOF) ? 0 : c;
    }
    return _getch();
}
#else
#include <unistd.h>
static inline int cx_con_kbhit(void) {
    if (!isatty(fileno(stdin))) {
        int c = fgetc(stdin);
        if (c == EOF) return 0;
        ungetc(c, stdin);
        return 1;
    }
    return 0;
}
static inline int cx_con_getch(void) {
    int c = getchar();
    return (c == EOF) ? 0 : c;
}
#endif

static uint16_t vm_get_cpureg(const CxCVM *vm, int reg_id) {
    switch (reg_id) {
        case CPU_REG_A:  return vm->cpu_a;
        case CPU_REG_X:  return vm->cpu_x;
        case CPU_REG_Y:  return vm->cpu_y;
        case CPU_REG_SP: return vm->cpu_sp;
        case CPU_REG_PC: return vm->cpu_pc;
        case CPU_REG_AX: return (uint16_t)(((uint16_t)vm->cpu_a << 8) | vm->cpu_x);
        case CPU_REG_XA: return (uint16_t)(((uint16_t)vm->cpu_x << 8) | vm->cpu_a);
        case CPU_REG_AY: return (uint16_t)(((uint16_t)vm->cpu_a << 8) | vm->cpu_y);
        case CPU_REG_YA: return (uint16_t)(((uint16_t)vm->cpu_y << 8) | vm->cpu_a);
        case CPU_REG_XY: return (uint16_t)(((uint16_t)vm->cpu_x << 8) | vm->cpu_y);
        case CPU_REG_YX: return (uint16_t)(((uint16_t)vm->cpu_y << 8) | vm->cpu_x);
        default: return 0;
    }
}

static void vm_set_cpureg(CxCVM *vm, int reg_id, uint16_t val) {
    uint8_t lo = (uint8_t)(val & 0xFFu);
    uint8_t hi = (uint8_t)((val >> 8) & 0xFFu);
    switch (reg_id) {
        case CPU_REG_A:  vm->cpu_a  = lo; break;
        case CPU_REG_X:  vm->cpu_x  = lo; break;
        case CPU_REG_Y:  vm->cpu_y  = lo; break;
        case CPU_REG_SP: vm->cpu_sp = lo; break;
        case CPU_REG_PC: vm->cpu_pc = val; break;
        case CPU_REG_AX: vm->cpu_a = hi; vm->cpu_x = lo; break;
        case CPU_REG_XA: vm->cpu_x = hi; vm->cpu_a = lo; break;
        case CPU_REG_AY: vm->cpu_a = hi; vm->cpu_y = lo; break;
        case CPU_REG_YA: vm->cpu_y = hi; vm->cpu_a = lo; break;
        case CPU_REG_XY: vm->cpu_x = hi; vm->cpu_y = lo; break;
        case CPU_REG_YX: vm->cpu_y = hi; vm->cpu_x = lo; break;
        default: break;
    }
}

int cxc_vm_run_ip(const CxCProgram *prog, uint8_t *ram, int entry_ip, bool verbose) {
    if (!prog || !ram) return -1;

    CxCVM vm;
    memset(&vm, 0, sizeof(vm));
    vm.cpu_sp = 0xFFu;

    /* 64KB flat simulated address space for direct memory access (*b:, *w:, *d:) */
    uint8_t *mem = (uint8_t *)calloc(65536, 1);
    if (!mem) return -1;

    /* Map string constants into simulated RAM at $E000 so *b:string works in --run */
    uint16_t str_addrs[CXC_MAX_STRINGS];
    uint16_t str_cursor = 0xE000u;
    for (int i = 0; i < prog->str_count; i++) {
        str_addrs[i] = str_cursor;
        size_t slen = strlen(prog->str_table[i]) + 1;
        if ((uint32_t)str_cursor + slen < 65536u) {
            memcpy(&mem[str_cursor], prog->str_table[i], slen);
            str_cursor += (uint16_t)slen;
        }
    }

    /* Direct RAM payload */
    uint8_t *payload = ram;

    /* Pre-populate static table data if declared in packet */
    for (int i = 0; i < prog->packet.field_count; i++) {
        const CxCPacketField *f = &prog->packet.fields[i];
        if (f->is_table && f->table_len > 0) {
            for (int t = 0; t < f->table_len; t++) {
                if (f->elem_size == 1) {
                    payload[f->offset + t] = (uint8_t)f->table_data[t];
                } else {
                    *(uint16_t *)(payload + f->offset + (t * 2)) = (uint16_t)f->table_data[t];
                }
            }
        }
    }

    vm.ip        = (entry_ip >= 0) ? entry_ip : prog->entry_ip;
    vm.halted    = false;
    vm.yielded   = false;
    vm.exit_code = 0;

    int steps = 0;
    while (!vm.halted && vm.ip >= 0 && vm.ip < prog->code_len && steps < 1000000) {
        const CxCInstr *in = &prog->code[vm.ip++];
        steps++;

        switch (in->opcode) {
            case OP_NOP:
                break;

            case OP_LOAD_IMM:
                vm.regs[in->r_dst] = in->imm_or_offset;
                break;

            case OP_LOAD_FIELD:
                if (in->r_src == 1) {
                    vm.regs[in->r_dst] = payload[in->imm_or_offset];
                } else if (in->r_src == 2) {
                    vm.regs[in->r_dst] = (uint16_t)(int16_t)(int8_t)payload[in->imm_or_offset];
                } else {
                    vm.regs[in->r_dst] = *(uint16_t *)(payload + in->imm_or_offset);
                }
                break;

            case OP_STORE_FIELD:
                if (in->r_src == 1) {
                    payload[in->imm_or_offset] = (uint8_t)(vm.regs[in->r_dst] & 0xFFu);
                } else {
                    *(uint16_t *)(payload + in->imm_or_offset) = vm.regs[in->r_dst];
                }
                break;

            case OP_LOAD_ELEM: {
                uint16_t offset = (uint16_t)(in->imm_or_offset + (vm.regs[in->r_src] * 2));
                vm.regs[in->r_dst] = *(uint16_t *)(payload + offset);
                break;
            }

            case OP_LOAD_ELEM_U8: {
                uint16_t offset = (uint16_t)(in->imm_or_offset + vm.regs[in->r_src]);
                vm.regs[in->r_dst] = (uint16_t)payload[offset];
                break;
            }

            case OP_STORE_ELEM: {
                uint16_t offset = (uint16_t)(in->imm_or_offset + (vm.regs[in->r_src] * 2));
                *(uint16_t *)(payload + offset) = vm.regs[in->r_dst];
                if (offset < 32 && (offset % 2 == 0)) {
                    vm.regs[offset / 2] = vm.regs[in->r_dst];
                }
                break;
            }

            case OP_STORE_ELEM_U8: {
                uint16_t offset = (uint16_t)(in->imm_or_offset + vm.regs[in->r_src]);
                payload[offset] = (uint8_t)vm.regs[in->r_dst];
                break;
            }

            case OP_PEEK_U8: {
                uint16_t addr = (in->r_src == CXC_ADDR_IMM)
                    ? in->imm_or_offset
                    : (uint16_t)(vm.regs[in->r_src] + in->imm_or_offset);
                uint8_t reg = in->r_dst & 0x07;
                bool is_sgn = (in->r_dst & 0x20) != 0;
                if (in->r_dst & CXC_CPUREG_XFER) {
                    vm.cpu_a = mem[addr];
                } else if (is_sgn) {
                    vm.regs[reg] = (uint16_t)(int16_t)(int8_t)mem[addr];
                } else {
                    vm.regs[reg] = (uint16_t)mem[addr];
                }
                break;
            }

            case OP_PEEK_U16: {
                uint16_t addr = (in->r_src == CXC_ADDR_IMM)
                    ? in->imm_or_offset
                    : (uint16_t)(vm.regs[in->r_src] + in->imm_or_offset);
                uint16_t lo = mem[addr];
                uint16_t hi = mem[(uint16_t)(addr + 1)];
                vm.regs[in->r_dst] = (uint16_t)(lo | (hi << 8));
                break;
            }

            case OP_POKE_U8: {
                uint16_t addr = (in->r_src == CXC_ADDR_IMM)
                    ? in->imm_or_offset
                    : (uint16_t)(vm.regs[in->r_src] + in->imm_or_offset);
                if (in->r_dst == (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A)) {
                    mem[addr] = vm.cpu_a;
                } else {
                    mem[addr] = (uint8_t)(vm.regs[in->r_dst] & 0xFFu);
                }
                break;
            }

            case OP_POKE_U16: {
                uint16_t addr = (in->r_src == CXC_ADDR_IMM)
                    ? in->imm_or_offset
                    : (uint16_t)(vm.regs[in->r_src] + in->imm_or_offset);
                mem[addr]                 = (uint8_t)(vm.regs[in->r_dst] & 0xFFu);
                mem[(uint16_t)(addr + 1)] = (uint8_t)((vm.regs[in->r_dst] >> 8) & 0xFFu);
                break;
            }

            case OP_GET_CPUREG:
                vm.regs[in->r_dst] = vm_get_cpureg(&vm, in->r_src);
                break;

            case OP_SET_CPUREG: {
                uint16_t val = 0;
                if (in->r_dst == CXC_ADDR_IMM) {
                    val = in->imm_or_offset;
                } else if (in->r_dst == CXC_CPUREG_INC) {
                    val = (uint16_t)(vm_get_cpureg(&vm, in->r_src) + in->imm_or_offset);
                } else if (in->r_dst & CXC_CPUREG_XFER) {
                    val = vm_get_cpureg(&vm, in->r_dst & 0x7Fu);
                } else {
                    val = vm.regs[in->r_dst];
                }
                vm_set_cpureg(&vm, in->r_src, val);
                break;
            }

            case OP_LOAD_STR:
                if (in->imm_or_offset < prog->str_count) {
                    vm.regs[in->r_dst] = str_addrs[in->imm_or_offset];
                } else {
                    vm.regs[in->r_dst] = in->imm_or_offset;
                }
                break;

            case OP_MOV:
                vm.regs[in->r_dst] = vm.regs[in->r_src];
                break;

            case OP_ADD:
                vm.regs[in->r_dst] += vm.regs[in->r_src];
                break;

            case OP_SUB:
                vm.regs[in->r_dst] -= vm.regs[in->r_src];
                break;

            case OP_MUL:
                vm.regs[in->r_dst] *= vm.regs[in->r_src];
                break;

            case OP_DIV:
                if (vm.regs[in->r_src] != 0) {
                    vm.regs[in->r_dst] /= vm.regs[in->r_src];
                } else {
                    vm.regs[in->r_dst] = 0;
                }
                break;

            case OP_MOD:
                if (vm.regs[in->r_src] != 0) {
                    vm.regs[in->r_dst] %= vm.regs[in->r_src];
                } else {
                    vm.regs[in->r_dst] = 0;
                }
                break;

            case OP_AND:
                vm.regs[in->r_dst] &= vm.regs[in->r_src];
                break;

            case OP_OR:
                vm.regs[in->r_dst] |= vm.regs[in->r_src];
                break;

            case OP_XOR:
                vm.regs[in->r_dst] ^= vm.regs[in->r_src];
                break;

            case OP_SHL:
                vm.regs[in->r_dst] <<= vm.regs[in->r_src];
                break;

            case OP_SHR:
                vm.regs[in->r_dst] >>= vm.regs[in->r_src];
                break;

            case OP_CMP_EQ:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] == vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_NE:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] != vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_LT:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] < vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_LE:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] <= vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_GT:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] > vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_GE:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] >= vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_LTS:
                vm.regs[in->r_dst] = ((int16_t)vm.regs[in->r_dst] < (int16_t)vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_CMP_LES:
                vm.regs[in->r_dst] = ((int16_t)vm.regs[in->r_dst] <= (int16_t)vm.regs[in->r_src]) ? 1 : 0;
                break;

            case OP_NOT:
                vm.regs[in->r_dst] = (vm.regs[in->r_dst] == 0) ? 1 : 0;
                break;

            case OP_JMP:
                vm.ip = in->imm_or_offset;
                break;

            case OP_JZ:
                if (vm.regs[in->r_dst] == 0) {
                    vm.ip = in->imm_or_offset;
                }
                break;

            case OP_JNZ:
                if (vm.regs[in->r_dst] != 0) {
                    vm.ip = in->imm_or_offset;
                }
                break;

            case OP_CALL_INTERNAL: {
                if (vm.sp < 128) {
                    vm.call_stack[vm.sp++] = vm.ip;
                    vm.ip = in->imm_or_offset;
                }
                break;
            }

            case OP_CALL_IND: {
                uint16_t target = (uint16_t)(vm.regs[in->r_dst] & 0xFFFFu);
                if (vm.sp < 128 && target < (uint16_t)prog->code_len) {
                    vm.call_stack[vm.sp++] = vm.ip;
                    vm.ip = target;
                }
                break;
            }

            case OP_CALL_SYS: {
                uint16_t coord = in->imm_or_offset;
                if (1) {
                    /* Fallback for standard built-in conio and ROM routines */
                    if (coord == 0x0010) {
                        /* clrscr */
                        printf("\033[2J\033[H");
                        fflush(stdout);
                    } else if (coord == 0x0011) {
                        /* gotoxy(x, y) */
                        printf("\033[%d;%dH", vm.regs[1], vm.regs[0]);
                        fflush(stdout);
                    } else if (coord == 0x0012 || coord == 0xD020 || coord == 0xD00C) {
                        /* io_delay / delay / sleep(ms) */
                        uint16_t ms = vm.regs[0];
#ifdef _WIN32
                        Sleep(ms);
#else
                        usleep((unsigned int)ms * 1000);
#endif
                    } else if (coord == 0x0015 || coord == 0xD000 || coord == 0xFDED) {
                        /* putc / io_putc / Rom::cout */
                        uint8_t byte_val = (in->r_src & CXC_CPUREG_XFER)
                            ? (uint8_t)(vm_get_cpureg(&vm, in->r_src & 0x7Fu) & 0xFFu)
                            : (uint8_t)(vm.regs[0] & 0xFFu);
                        putchar((char)byte_val);
                        fflush(stdout);
                    } else if (coord == 0xD004) {
                        /* io_kbhit */
                        uint8_t hit = cx_con_kbhit() ? 1 : 0;
                        vm.cpu_a = hit;
                        vm.regs[in->r_dst] = (uint16_t)hit;
                    } else if (coord == 0xD008 || coord == 0xFD0C) {
                        /* io_getc / Rom::rdkey */
                        uint8_t ch = (uint8_t)cx_con_getch();
                        vm.cpu_a = ch;
                        vm.regs[in->r_dst] = (uint16_t)ch;
                    } else if (coord == 0x0016 || coord == 0xD010) {
                        /* print string (no trailing newline) */
                        uint16_t s_arg = vm.regs[0];
                        if (s_arg >= 0xE000u) {
                            printf("%s", (const char *)&mem[s_arg]);
                        } else if (s_arg < prog->str_count) {
                            printf("%s", prog->str_table[s_arg]);
                        }
                        fflush(stdout);
                    } else if (coord == 0xD050 || coord == 0xFDDA) {
                        /* prbyte_hex / Rom::prbyte */
                        uint8_t byte_val = (in->r_src & CXC_CPUREG_XFER)
                            ? (uint8_t)(vm_get_cpureg(&vm, in->r_src & 0x7Fu) & 0xFFu)
                            : (uint8_t)(vm.regs[0] & 0xFFu);
                        printf("%02X", byte_val);
                        fflush(stdout);
                    } else if (coord == 0xD058) {
                        /* prword_hex */
                        uint16_t word_val = (in->r_src & CXC_CPUREG_XFER)
                            ? vm_get_cpureg(&vm, in->r_src & 0x7Fu)
                            : vm.regs[0];
                        printf("%04X", word_val);
                        fflush(stdout);
                    } else if (coord == 0x0017 || coord == 0xD580) {
                        /* print number (no trailing newline) */
                        printf("%u", vm.regs[0]);
                        fflush(stdout);
                    } else if (coord == 0x0018) {
                        /* println string (with newline) */
                        uint16_t s_arg = vm.regs[0];
                        if (s_arg >= 0xE000u) {
                            printf("%s\n", (const char *)&mem[s_arg]);
                        } else if (s_arg < prog->str_count) {
                            printf("%s\n", prog->str_table[s_arg]);
                        }
                        fflush(stdout);
                    } else if (coord == 0x0019) {
                        /* println number (with newline) */
                        printf("%u\n", vm.regs[0]);
                        fflush(stdout);
                    } else if (coord == 0x001A || coord == 0xFD8E) {
                        /* println() / Rom::crout */
                        putchar('\n');
                        fflush(stdout);
                    } else if (coord == 0xFF3A) {
                        /* Rom::bell */
                        putchar('\a');
                        fflush(stdout);
                    }
                }
                break;
            }

            case OP_RET:
                if (vm.sp > 0) {
                    vm.ip = vm.call_stack[--vm.sp];
                } else {
                    vm.exit_code = vm.regs[in->r_dst];
                    vm.halted    = true;
                }
                break;

            case OP_YIELD:
                vm.yielded = true;
                vm.halted  = true;
                break;

            case OP_HALT:
                vm.halted = true;
                break;

            case OP_SWAP: {
                if ((in->r_dst & 0x80) && (in->r_src & 0x80)) {
                    /* CPU reg <=> CPU reg */
                    int r1 = in->r_dst & 0x7F;
                    int r2 = in->r_src & 0x7F;
                    uint16_t v1 = vm_get_cpureg(&vm, r1);
                    uint16_t v2 = vm_get_cpureg(&vm, r2);
                    vm_set_cpureg(&vm, r1, v2);
                    vm_set_cpureg(&vm, r2, v1);
                } else if (in->r_dst & 0x80) {
                    /* CPU reg <=> Variable */
                    int r = in->r_dst & 0x7F;
                    bool is_u8 = (in->r_src == 1);
                    uint16_t off = in->imm_or_offset;
                    uint16_t reg_v = vm_get_cpureg(&vm, r);
                    uint16_t var_v = is_u8 ? payload[off] : (uint16_t)(payload[off] | (payload[off + 1] << 8));
                    vm_set_cpureg(&vm, r, var_v);
                    if (is_u8) {
                        payload[off] = (uint8_t)(reg_v & 0xFF);
                    } else {
                        payload[off]     = (uint8_t)(reg_v & 0xFF);
                        payload[off + 1] = (uint8_t)((reg_v >> 8) & 0xFF);
                    }
                } else {
                    /* Variable <=> Variable */
                    bool is_u8 = (in->r_dst == 1);
                    uint16_t off1 = (uint16_t)in->r_src;
                    uint16_t off2 = in->imm_or_offset;
                    if (is_u8) {
                        uint8_t tmp = payload[off1];
                        payload[off1] = payload[off2];
                        payload[off2] = tmp;
                    } else {
                        uint16_t v1 = (uint16_t)(payload[off1] | (payload[off1 + 1] << 8));
                        uint16_t v2 = (uint16_t)(payload[off2] | (payload[off2 + 1] << 8));
                        payload[off1]     = (uint8_t)(v2 & 0xFF);
                        payload[off1 + 1] = (uint8_t)((v2 >> 8) & 0xFF);
                        payload[off2]     = (uint8_t)(v1 & 0xFF);
                        payload[off2 + 1] = (uint8_t)((v1 >> 8) & 0xFF);
                    }
                }
                break;
            }

            default:
                break;
        }
    }

    const char *dump_path = getenv("CXC_DUMP_BIN");
    if (dump_path && *dump_path) {
        const uint8_t *payload = ram;
        uint16_t out_org = 0x0800;
        uint16_t out_ptr = 0x0800;
        CxCPacketField *f_org = cxc_packet_find_field((CxCPacketDef *)&prog->packet, "out_org");
        CxCPacketField *f_ptr = cxc_packet_find_field((CxCPacketDef *)&prog->packet, "out_ptr");
        if (f_org) out_org = *(const uint16_t *)(payload + f_org->offset);
        if (f_ptr) out_ptr = *(const uint16_t *)(payload + f_ptr->offset);
        if (out_ptr > out_org) {
            FILE *dfp = fopen(dump_path, "wb");
            if (dfp) {
                fwrite(&mem[out_org], 1, (size_t)(out_ptr - out_org), dfp);
                fclose(dfp);
                printf("[cxc vm] Emitted %u bytes of native machine code ($%04X..$%04X) to %s\n",
                       out_ptr - out_org, out_org, (uint16_t)(out_ptr - 1), dump_path);
            }
        }
    }

    free(mem);

    if (verbose) {
        printf("[cxc vm] Execution completed in %d steps (Exit Code: %d)\n", steps, vm.exit_code);
    }

    return vm.exit_code;
}

int cxc_vm_run(const CxCProgram *prog, uint8_t *ram, bool verbose) {
    return cxc_vm_run_ip(prog, ram, prog->entry_ip, verbose);
}

void cxc_vm_dump_context(const uint8_t *ram, const CxCPacketDef *pkt) {
    if (!ram) return;
    const uint8_t *payload = ram;

    printf("=================================================================\n");
    printf("                  CXC VARIABLE HEAP                      \n");
    printf("=================================================================\n");
    printf("  * Heap Size   : %u bytes (%d defined variables)\n",
           pkt ? pkt->total_size : 0, pkt ? pkt->field_count : 0);

    if (pkt && pkt->field_count > 0) {
        for (int i = 0; i < pkt->field_count; i++) {
            const CxCPacketField *f = &pkt->fields[i];
            uint16_t val = (f->elem_size == 1)
                ? (uint16_t)payload[f->offset]
                : *(const uint16_t *)(payload + f->offset);
            printf("      %-12s -> [+%02u, %uB] = %-5u (0x%04X)\n",
                   f->name, f->offset, f->elem_size, val, val);
        }
    }
    printf("=================================================================\n");
}
