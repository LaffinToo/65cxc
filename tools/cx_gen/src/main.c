#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cx_gen.h"

static void print_usage(const char *prog) {
    printf("=================================================================\n");
    printf("     cx_gen (genhashes) -- Compile-Time Static Header Generator  \n");
    printf("     License: MIT License | Copyright (c) 2026 Luis Espinoza     \n");
    printf("=================================================================\n");
    printf("Usage:\n");
    printf("  %s <input.defaults|config.tini> [-o <output.h>] [--prefix <PRE>]\n\n", prog);
    printf("Options:\n");
    printf("  -o <file.h>        Output C header file (default: config.h)\n");
    printf("  --prefix <PRE>     Custom enum prefix (default: KEY_)\n");
    printf("  --version          Display version and MIT License\n");
    printf("  --help, -h         Show this help screen\n");
    printf("=================================================================\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    if (strcmp(argv[1], "--version") == 0) {
        printf("cx_gen 1.0.0 (MIT License)\nCopyright (c) 2026 Luis Espinoza\n");
        return 0;
    }

    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        print_usage(argv[0]);
        return 0;
    }

    const char *input_file = NULL;
    const char *output_file = "config.h";
    const char *prefix = "KEY_";

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output_file = argv[++i];
        } else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < argc) {
            prefix = argv[++i];
        } else if (!input_file) {
            input_file = argv[i];
        }
    }

    if (!input_file) {
        fprintf(stderr, "Error: No input file specified.\n\n");
        print_usage(argv[0]);
        return 1;
    }

    if (!cx_gen_generate_header(input_file, output_file, prefix)) {
        return 1;
    }

    printf("Successfully generated '%s' from '%s'.\n", output_file, input_file);
    return 0;
}
