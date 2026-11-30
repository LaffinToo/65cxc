#ifndef CXC_CODEGEN_H
#define CXC_CODEGEN_H

#include "cxc_parser.h"

void cxc_disasm_program(const CxCProgram *prog);
void cxc_dump_symbols(const CxCProgram *prog);

#endif /* CXC_CODEGEN_H */
