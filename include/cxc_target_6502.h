#ifndef CXC_TARGET_6502_H
#define CXC_TARGET_6502_H

#include <stdbool.h>
#include <stdint.h>
#include "cxc_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Direct MOS 6502 / 65C02 Code Emitter (formats: "asm", "bin") */
int cxc_target_6502_emit(const CxCProgram *prog, const char *format, const char *out_path);

#ifdef __cplusplus
}
#endif

#endif /* CXC_TARGET_6502_H */
