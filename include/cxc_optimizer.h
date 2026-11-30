#ifndef CXC_OPTIMIZER_H
#define CXC_OPTIMIZER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "cxc_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int opt_level;              /* 0 = None, 1 = Basic, 2 = Aggressive */
    int constants_folded;       /* Count of compile-time constants folded */
    int instructions_removed;   /* Count of redundant instructions removed */
    int idioms_matched;         /* Count of 65C02 idioms matched (STZ, INC, BRA) */
    int flags_optimized;        /* Count of status flag / bit checks optimized */
    int branches_collapsed;     /* Count of redundant flag comparison branches collapsed */
    int bytes_saved;            /* Estimated machine code bytes saved */
    int cycles_saved;           /* Estimated CPU cycles saved */
} CxCOptimizerStats;

/* Run multi-pass peephole optimization pipeline on CxCProgram IR */
int cxc_optimize_program(CxCProgram *prog, int opt_level, CxCOptimizerStats *stats);

/* Individual optimization passes */
int cxc_opt_pass_constant_folding(CxCProgram *prog, CxCOptimizerStats *stats);
int cxc_opt_pass_algebraic_simplification(CxCProgram *prog, CxCOptimizerStats *stats);
int cxc_opt_pass_redundant_load_store(CxCProgram *prog, CxCOptimizerStats *stats);
int cxc_opt_pass_status_flags(CxCProgram *prog, CxCOptimizerStats *stats);
int cxc_opt_pass_dead_code_elimination(CxCProgram *prog, CxCOptimizerStats *stats);
int cxc_opt_pass_compact_nops(CxCProgram *prog, CxCOptimizerStats *stats);

#ifdef __cplusplus
}
#endif

#endif /* CXC_OPTIMIZER_H */
