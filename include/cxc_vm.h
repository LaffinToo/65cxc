#ifndef CXC_VM_H
#define CXC_VM_H

#include "cxc_parser.h"

typedef struct {
    uint16_t regs[16];      /* Evaluation scratch registers t0..t7 */
    uint8_t  cpu_a;         /* Simulated 6502 _A */
    uint8_t  cpu_x;         /* Simulated 6502 _X */
    uint8_t  cpu_y;         /* Simulated 6502 _Y */
    uint8_t  cpu_sp;        /* Simulated 6502 _SP */
    uint16_t cpu_pc;        /* Simulated 6502 _PC */
    int      ip;            /* Instruction pointer */
    int      call_stack[128];
    int      sp;
    bool     halted;
    bool     yielded;
    int      exit_code;
} CxCVM;

int  cxc_vm_run(const CxCProgram *prog, uint8_t *ram, bool verbose);
int  cxc_vm_run_ip(const CxCProgram *prog, uint8_t *ram, int entry_ip, bool verbose);
void cxc_vm_dump_context(const uint8_t *ram, const CxCPacketDef *pkt);

#endif /* CXC_VM_H */
