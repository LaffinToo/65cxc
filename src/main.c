#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _MSC_VER
#include <strings.h>
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#define cx_isatty _isatty
#define cx_fileno _fileno
#else
#include <unistd.h>
#define cx_isatty isatty
#define cx_fileno fileno
#endif
#include "cxc.h"
#include "cxc_parser.h"
#include "cxc_optimizer.h"
#include "cxc_codegen.h"
#include "cxc_target_6502.h"
#include "cxc_vm.h"
#include "clcl.h"

static void print_usage(const char *prog) {
    printf("=================================================================\n");
    printf("     CxC -- Packet-Driven HLA Compiler & Execution Engine        \n");
    printf("     Specification: v%s | Dedicated MOS 6502/65C02 Backend       \n", CXC_VERSION);
    printf("     License: MIT License | Copyright (c) 2026 Luis Espinoza     \n");
    printf("=================================================================\n");
    printf("Usage:\n");
    printf("  %s <file.cxc> [options]\n\n", prog);
    printf("Execution & Compilation Modes:\n");
    printf("  --run                     Execute directly in bytecode VM (default)\n");
    printf("  -t, --target <cpu>        Target CPU architecture ('6502' NMOS or '65c02' CMOS, default: 65c02)\n");
    printf("  --format <fmt>            Target output format ('asm', 'bin', or 'cxb')\n");
    printf("  --disasm                  Disassemble IR bytecode\n");
    printf("  --symbols                 Dump symbol and packet field mappings\n");
    printf("  --repl, -i                Launch interactive CxC REPL\n\n");
    printf("Output & Memory Options:\n");
    printf("  -o, --out <path>          Output file path (.s, .bin, or .cxb)\n");
    printf("  --name <name>             Module name override\n");
    printf("  --org <addr>              Code origin address (default: 0x0800)\n");
    printf("  --rom                     Emit ROM image with hardware vectors ($FFFA..$FFFF)\n");
    printf("  --rom-size <8k|12k|16k>   ROM image size ceiling (default: 12k)\n");
    printf("  --high-ram                Emit High-RAM / Language Card variant ($D000, RAM vars at $0800)\n");
    printf("  --data <end|front>        Data placement policy (default: end)\n");
    printf("  -zp <addr[,t0,t1]>        Explicit 2-byte ZP scratch addresses (e.g. -zp $04, -zp $04,$1A, -zp $04,$1A,$FE)\n\n");
    printf("General Options:\n");
    printf("  --heap                    Dump variable heap context after run\n");
    printf("  --debug                   Enable verbose debug execution trace\n");
    printf("  -v, --verbose             Verbose execution and step trace\n");
    printf("  -q, --quiet               Quiet execution (suppress verbose output)\n");
    printf("  --version                 Display version and MIT License\n");
    printf("  --help                    Show this help screen\n");
    printf("=================================================================\n");
}

static char *read_entire_file(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 0) { fclose(fp); return NULL; }

    char *buf = (char *)malloc((size_t)sz + 2);
    if (!buf) { fclose(fp); return NULL; }

    size_t rb = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[rb] = '\0';
    return buf;
}

static void run_repl(void) {
    printf("=================================================================\n");
    printf("     CxC Interactive REPL v%s                                    \n", CXC_VERSION);
    printf("     Type CxC statements (e.g. '*b:count = 42', '_A = 7')        \n");
    printf("     Type 'dump' to inspect packet frame, 'exit' to quit.         \n");
    printf("=================================================================\n");

    static uint8_t ram[65536];
    memset(ram, 0, sizeof(ram));

    CxCPacketDef pkt;
    cxc_packet_init(&pkt, "REPL_State");

    char line[512];
    while (1) {
        printf("cxc> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;

        /* Strip newline */
        char *nl = strpbrk(line, "\r\n");
        if (nl) *nl = '\0';

        if (strcmp(line, "exit") == 0 || strcmp(line, "quit") == 0) break;
        if (strcmp(line, "dump") == 0) {
            cxc_vm_dump_context(ram, &pkt);
            continue;
        }
        if (strlen(line) == 0) continue;

        static CxCProgram prog;
        cxc_program_init(&prog);
        if (cxc_parse_source(&prog, line)) {
            cxc_vm_run(&prog, ram, false);
            cxc_vm_dump_context(ram, &prog.packet);
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    CxCOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.mode       = CXC_MODE_RUN;
    opts.module_id  = 0x00A0;
    opts.base_coord = 0x0100;
    opts.org        = 0x0800;
    opts.data_mode  = CXC_DATA_END;
    opts.data_addr  = 0x0000;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("cxc %s (MIT License)\nCopyright (c) 2026 Luis Espinoza\n", CXC_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--targets") == 0 || strcmp(argv[i], "--list-targets") == 0) {
            printf("Available Target:\n  * 6502 (MOS 6502 / 65C02 HLA Architecture)\nSupported Formats:\n  * asm   - Cycle-accurate assembly (.s)\n  * bin   - Flat binary machine code (.bin)\n");
            return 0;
        } else if (strcmp(argv[i], "--repl") == 0 || strcmp(argv[i], "-i") == 0) {
            run_repl();
            return 0;
        } else if (strcmp(argv[i], "--run") == 0) {
            opts.mode = CXC_MODE_RUN;
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--target") == 0) && i + 1 < argc) {
            opts.mode = CXC_MODE_TARGET;
            opts.target_name = argv[++i];
            if (strcasecmp(opts.target_name, "6502") == 0 || strcasecmp(opts.target_name, "nmos") == 0) {
                opts.cpu_model = 1;
            } else if (strcasecmp(opts.target_name, "65c02") == 0 || strcasecmp(opts.target_name, "cmos") == 0) {
                opts.cpu_model = 0;
            } else {
                fprintf(stderr, "Error: Unknown target/CPU '%s'. Supported: '6502' (NMOS) or '65c02' (CMOS).\n", opts.target_name);
                return 1;
            }
        } else if ((strcmp(argv[i], "--zp-profile") == 0 || strcmp(argv[i], "--machine") == 0) && i + 1 < argc) {
            opts.zp_profile = argv[++i];
        } else if (strcmp(argv[i], "--zp-reserve") == 0 && i + 1 < argc) {
            opts.zp_reserve = argv[++i];
        } else if (strcmp(argv[i], "-zp") == 0 && i + 1 < argc) {
            const char *zp_arg = argv[++i];
            char parts[3][32];
            int nparts = 0;
            const char *cur = zp_arg;
            while (*cur && nparts < 3) {
                const char *comma = strchr(cur, ',');
                size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
                if (len >= sizeof(parts[nparts])) len = sizeof(parts[nparts]) - 1;
                memcpy(parts[nparts], cur, len);
                parts[nparts][len] = '\0';
                nparts++;
                if (!comma) break;
                cur = comma + 1;
            }

            if (nparts == 0 || strlen(parts[0]) == 0) {
                fprintf(stderr, "Error: -zp requires at least one address (e.g. -zp $04 or -zp $04,$1A or -zp $04,$1A,$FE)\n");
                return 1;
            }

            int a1 = 0, a2 = 0, a3 = 0;
            char *p1 = parts[0]; while (*p1 == ' ' || *p1 == '\t') p1++;
            a1 = (p1[0] == '$') ? (int)strtol(p1 + 1, NULL, 16) :
                 ((p1[0] == '0' && (p1[1] == 'x' || p1[1] == 'X')) ? (int)strtol(p1 + 2, NULL, 16) : (int)strtol(p1, NULL, 0));

            if (nparts == 1) {
                /* Define 1: auto-increment next two by 2 */
                a2 = a1 + 2;
                a3 = a2 + 2;
            } else if (nparts == 2) {
                /* Define 2: auto-increment last one by 2 */
                char *p2 = parts[1]; while (*p2 == ' ' || *p2 == '\t') p2++;
                a2 = (p2[0] == '$') ? (int)strtol(p2 + 1, NULL, 16) :
                     ((p2[0] == '0' && (p2[1] == 'x' || p2[1] == 'X')) ? (int)strtol(p2 + 2, NULL, 16) : (int)strtol(p2, NULL, 0));
                a3 = a2 + 2;
            } else {
                /* Define 3: all explicit */
                char *p2 = parts[1]; while (*p2 == ' ' || *p2 == '\t') p2++;
                char *p3 = parts[2]; while (*p3 == ' ' || *p3 == '\t') p3++;
                a2 = (p2[0] == '$') ? (int)strtol(p2 + 1, NULL, 16) :
                     ((p2[0] == '0' && (p2[1] == 'x' || p2[1] == 'X')) ? (int)strtol(p2 + 2, NULL, 16) : (int)strtol(p2, NULL, 0));
                a3 = (p3[0] == '$') ? (int)strtol(p3 + 1, NULL, 16) :
                     ((p3[0] == '0' && (p3[1] == 'x' || p3[1] == 'X')) ? (int)strtol(p3 + 2, NULL, 16) : (int)strtol(p3, NULL, 0));
            }

            if (a1 < 0 || a1 > 0xFE || a2 < 0 || a2 > 0xFE || a3 < 0 || a3 > 0xFE) {
                fprintf(stderr, "Error: -zp addresses ($%02X, $%02X, $%02X) must each be <= $FE (each requires 2 bytes within Zero-Page)\n", a1, a2, a3);
                return 1;
            }
            if (abs(a1 - a2) < 2 || abs(a1 - a3) < 2 || abs(a2 - a3) < 2) {
                fprintf(stderr, "Error: -zp addresses ($%02X, $%02X, $%02X) overlap; each slot requires 2 non-overlapping bytes\n", a1, a2, a3);
                return 1;
            }
            opts.has_custom_zp = true;
            opts.zp_ptr = (uint8_t)a1;
            opts.zp_t0  = (uint8_t)a2;
            opts.zp_t1  = (uint8_t)a3;
        } else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
            opts.format = argv[++i];
            opts.mode = CXC_MODE_TARGET;
            if (strcasecmp(opts.format, "asm") != 0 && strcasecmp(opts.format, "s") != 0 &&
                strcasecmp(opts.format, "bin") != 0 && strcasecmp(opts.format, "cxb") != 0) {
                fprintf(stderr, "Error: Unknown format '%s'. Supported formats are 'asm', 'bin', and 'cxb'.\n", opts.format);
                return 1;
            }

        } else if (strcmp(argv[i], "--disasm") == 0) {
            opts.mode = CXC_MODE_DISASM;
        } else if (strcmp(argv[i], "--symbols") == 0) {
            opts.mode = CXC_MODE_SYMBOLS;
        } else if (strcmp(argv[i], "--6502-asm") == 0 || strcmp(argv[i], "--target=6502-asm") == 0) {
            opts.mode = CXC_MODE_6502_ASM;
        } else if (strcmp(argv[i], "--6502") == 0 || strcmp(argv[i], "--target=6502") == 0 || strcmp(argv[i], "-m6502") == 0) {
            opts.mode = CXC_MODE_6502_PKG;
        } else if (strcmp(argv[i], "--heap") == 0 || strcmp(argv[i], "--dump-heap") == 0) {
            opts.dump_heap = true;
        } else if (strcmp(argv[i], "--debug") == 0) {
            opts.debug = true;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            opts.verbose = true;
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            opts.quiet = true;
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--out") == 0) && i + 1 < argc) {
            opts.output_path = argv[++i];
            if (opts.mode == CXC_MODE_RUN) {
                if (strstr(opts.output_path, ".cxb") ||
                    strstr(opts.output_path, ".bin") ||
                    strstr(opts.output_path, ".rom") ||
                    strstr(opts.output_path, ".s")   || strstr(opts.output_path, ".asm")) {
                    opts.mode = CXC_MODE_TARGET;
                    if (!opts.target_name) opts.target_name = "6502";
                }
            }
        } else if (strcmp(argv[i], "--rom") == 0) {
            opts.is_rom = true;
            if (!opts.rom_size) opts.rom_size = 12288u;
            if (!opts.target_name) { opts.mode = CXC_MODE_TARGET; opts.target_name = "6502"; }
        } else if (strcmp(argv[i], "--rom-size") == 0 && i + 1 < argc) {
            const char *rs = argv[++i];
            opts.is_rom = true;
            if (strcasecmp(rs, "8k") == 0) opts.rom_size = 8192u;
            else if (strcasecmp(rs, "12k") == 0) opts.rom_size = 12288u;
            else if (strcasecmp(rs, "16k") == 0) opts.rom_size = 16384u;
            else opts.rom_size = (uint32_t)strtoul(rs, NULL, 0);
            if (!opts.target_name) { opts.mode = CXC_MODE_TARGET; opts.target_name = "6502"; }
        } else if (strcmp(argv[i], "--high-ram") == 0 || strcmp(argv[i], "--hiram") == 0) {
            opts.is_high_ram = true;
            if (opts.org == 0x0800) opts.org = 0xD000u;
            if (!opts.target_name) { opts.mode = CXC_MODE_TARGET; opts.target_name = "6502"; }
        } else if (strcmp(argv[i], "--org") == 0 && i + 1 < argc) {
            const char *arg = argv[++i];
            if (arg[0] == '$') {
                opts.org = (uint16_t)strtoul(arg + 1, NULL, 16);
            } else if (arg[0] == '0' && (arg[1] == 'x' || arg[1] == 'X')) {
                opts.org = (uint16_t)strtoul(arg + 2, NULL, 16);
            } else {
                opts.org = (uint16_t)strtoul(arg, NULL, 0);
            }
        } else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            const char *mode = argv[++i];
            if (strcasecmp(mode, "front") == 0 || strcasecmp(mode, "start") == 0) {
                opts.data_mode = CXC_DATA_FRONT;
            } else if (strcasecmp(mode, "end") == 0 || strcasecmp(mode, "back") == 0) {
                opts.data_mode = CXC_DATA_END;
            } else {
                fprintf(stderr, "Error: Unknown data placement '%s'. Supported: 'end' (default), 'front'.\n", mode);
                return 1;
            }
        } else if (strcmp(argv[i], "--data-addr") == 0 && i + 1 < argc) {
            const char *arg = argv[++i];
            if (arg[0] == '$') {
                opts.data_addr = (uint16_t)strtoul(arg + 1, NULL, 16);
            } else if (arg[0] == '0' && (arg[1] == 'x' || arg[1] == 'X')) {
                opts.data_addr = (uint16_t)strtoul(arg + 2, NULL, 16);
            } else {
                opts.data_addr = (uint16_t)strtoul(arg, NULL, 0);
            }
        } else if ((strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--out-h") == 0) && i + 1 < argc) {
            
        } else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            opts.module_name = argv[++i];
        } else if (strcmp(argv[i], "--id") == 0 && i + 1 < argc) {
            opts.module_id = (uint16_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "--coord") == 0 && i + 1 < argc) {
            opts.base_coord = (uint16_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "--cpu") == 0 && i + 1 < argc) {
            const char *c = argv[++i];
            if (strcmp(c, "6502") == 0) opts.cpu_model = 1;
            else opts.cpu_model = 0;
        } else if (strcmp(argv[i], "--machine") == 0 && i + 1 < argc) {
            opts.machine = argv[++i];
        } else if (argv[i][0] != '-') {
            opts.input_path = argv[i];
        }
    }

    if (!opts.input_path) {
        fprintf(stderr, "Error: No input file specified.\n\n");
        print_usage(argv[0]);
        return 1;
    }

    char *source = read_entire_file(opts.input_path);
    if (!source) {
        fprintf(stderr, "Error: Cannot open source file '%s'\n", opts.input_path);
        return 1;
    }

    static CxCProgram prog;
    cxc_program_init(&prog);
    prog.org         = opts.org;
    prog.data_mode   = (uint8_t)opts.data_mode;
    prog.data_addr   = opts.data_addr;
    prog.is_rom      = opts.is_rom;
    prog.is_high_ram = opts.is_high_ram;
    prog.rom_size    = opts.rom_size;
    prog.cpu_model   = (uint8_t)opts.cpu_model;
    if (opts.machine) {
        snprintf(prog.machine, sizeof(prog.machine), "%s", opts.machine);
    }
    if (opts.has_custom_zp) {
        prog.has_custom_zp = true;
        prog.zp_ptr = opts.zp_ptr;
        prog.zp_t0  = opts.zp_t0;
        prog.zp_t1  = opts.zp_t1;
    }
    strncpy(prog.source_path, opts.input_path, sizeof(prog.source_path) - 1);
    if (!cxc_parse_source(&prog, source)) {
        fprintf(stderr, "Compilation failed.\n");
        free(source);
        return 1;
    }
    free(source);

    cxc_optimize_program(&prog, 2, NULL);

    if (opts.module_name) {
        strncpy(prog.module_name, opts.module_name, sizeof(prog.module_name) - 1);
    }

    if (opts.mode == CXC_MODE_DISASM) {
        cxc_disasm_program(&prog);
        return 0;
    }

    if (opts.mode == CXC_MODE_SYMBOLS) {
        cxc_dump_symbols(&prog);
        return 0;
    }

    /* Direct 6502 Target Emission */
    if (opts.mode == CXC_MODE_TARGET || opts.mode == CXC_MODE_6502_ASM || opts.mode == CXC_MODE_6502_PKG) {
        const char *fmt = opts.format;
        if (!fmt) {
            if (opts.mode == CXC_MODE_6502_ASM) {
                fmt = "asm";

            } else if (opts.output_path && strstr(opts.output_path, ".cxb")) {
                fmt = "cxb";
            } else if (opts.output_path && (strstr(opts.output_path, ".asm") || strstr(opts.output_path, ".s"))) {
                fmt = "asm";
            } else {
                fmt = "bin";
            }
        }
        char default_out[128];
        if (strcasecmp(fmt, "asm") == 0 || strcasecmp(fmt, "s") == 0) {
            snprintf(default_out, sizeof(default_out), "%s.s", prog.module_name);
        } else if (strcasecmp(fmt, "cxb") == 0) {
            snprintf(default_out, sizeof(default_out), "%s.cxb", prog.module_name);
        } else {
            snprintf(default_out, sizeof(default_out), "%s.bin", prog.module_name);
        }
        const char *out_path = opts.output_path ? opts.output_path : default_out;

        if (cxc_target_6502_emit(&prog, fmt, out_path)) {
            printf("[cxc] Generated 6502 target output (%s):\n", fmt);
            printf("  * Output : %s\n", out_path);
            return 0;
        } else {
            fprintf(stderr, "Error: Target output emission failed for '%s'.\n", fmt);
            return 1;
        }
    }



    /* Default: CXC_MODE_RUN (Standard 64KB RAM) */
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD dwMode = 0;
        if (GetConsoleMode(hOut, &dwMode)) {
            SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#endif
    uint8_t ram[65536];
    memset(ram, 0, sizeof(ram));

    int res = cxc_vm_run(&prog, ram, opts.verbose || opts.debug);
    if (opts.dump_heap || opts.debug) {
        cxc_vm_dump_context(ram, &prog.packet);
    }

    return res;
}
