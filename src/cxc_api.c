/* =========================================================================
 * cxc_api.c - Embeddable Public Target Compiler API for CxC
 * ========================================================================= */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string.h>
#ifndef _MSC_VER
#include <strings.h>
#endif
#include <stdbool.h>

#include "cxc.h"
#include "cxc_parser.h"
#include "cxc_target_6502.h"

int cxc_compile_target_file(const char *input_path, const char *target_name, const char *format, const char *output_path) {
    if (!input_path || !target_name || !output_path) return 0;

    FILE *fp = fopen(input_path, "rb");
    if (!fp) {
        fprintf(stderr, "[cxc error] Cannot open source file '%s'\n", input_path);
        return 0;
    }

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(fp);
        return 0;
    }

    char *source = (char *)malloc((size_t)sz + 1);
    if (!source) {
        fclose(fp);
        return 0;
    }

    size_t r = fread(source, 1, (size_t)sz, fp);
    source[r] = '\0';
    fclose(fp);

    if (strcasecmp(target_name, "6502") != 0 && strcasecmp(target_name, "65c02") != 0) {
        fprintf(stderr, "[cxc error] Target '%s' not supported (supported: 6502, 65c02).\n", target_name);
        free(source);
        return 0;
    }

    CxCProgram *prog = (CxCProgram *)calloc(1, sizeof(CxCProgram));
    if (!prog) {
        free(source);
        return 0;
    }
    cxc_program_init(prog);
    strncpy(prog->source_path, input_path, sizeof(prog->source_path) - 1);

    if (!cxc_parse_source(prog, source)) {
        fprintf(stderr, "[cxc error] Compilation failed for '%s'.\n", input_path);
        free(source);
        free(prog);
        return 0;
    }
    free(source);

    const char *fmt = format;
    if (!fmt) {
        if (strstr(output_path, ".asm") || strstr(output_path, ".s")) fmt = "asm";
        else fmt = "bin";
    }

    int res = cxc_target_6502_emit(prog, fmt, output_path) ? 1 : 0;
    free(prog);
    return res;
}
