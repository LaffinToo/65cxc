#ifndef CXC_H
#define CXC_H

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "clcl.h"

#define CXC_VERSION CXC_VERSION_STRING
#define CXC_MAX_PACKET_FIELDS 32
#define CXC_MAX_SYMBOLS       256
#define CXC_MAX_CODE_SIZE     4096
#define CXC_MAX_MODULE_NAME   64
#define CXC_DEFAULT_RAM_SIZE  65536

typedef enum {
    CXC_DATA_END    = 0, /* Code first, data packed at end (default) */
    CXC_DATA_FRONT  = 1  /* JMP over data at start */
} CxCDataMode;

typedef enum {
    CXC_MODE_RUN,        /* Execute directly in VM (default) */
    CXC_MODE_TARGET,     /* Delegate compilation/output to target extension */
    CXC_MODE_6502_PKG,   /* Compatibility alias: Compile to 65C02 package */
    CXC_MODE_6502_ASM,   /* Compatibility alias: Compile to 6502 assembly */
    CXC_MODE_DISASM,     /* Disassemble & display IR */
    CXC_MODE_SYMBOLS     /* Display symbol & packet table */
} CxCMode;

typedef struct {
    CxCMode     mode;
    const char *target_name;
    const char *format;
    const char *input_path;
    const char *output_path;
    const char *module_name;
    uint16_t    module_id;
    uint16_t    base_coord;
    uint16_t    org;
    CxCDataMode data_mode;
    uint16_t    data_addr;
    bool        verbose;
    bool        debug;
    bool        quiet;
    bool        dump_heap;
    bool        is_rom;
    bool        is_high_ram;
    uint32_t    rom_size;
    uint8_t     cpu_model;
    const char *machine;
    const char *zp_profile;
    const char *zp_reserve;
    bool        has_custom_zp;
    uint8_t     zp_ptr;
    uint8_t     zp_t0;
    uint8_t     zp_t1;
} CxCOptions;

/* =========================================================================
 * CXB Container Format (16-Byte Header)
 * ========================================================================= */
#define CXB_MAGIC        "CXB"
#define CXB_PROFILE_CXCM "cxcm"

#define CXB_FLAG_AUTORUN 0x0001
#define CXB_FLAG_ROM     0x0002

#pragma pack(push, 1)
typedef struct {
    char     magic[4];       /* "CXB\0" */
    char     profile[4];     /* Machine Profile ID (e.g. "cxcm") */
    uint16_t load_addr;      /* Destination RAM address */
    uint16_t exec_addr;      /* Execution entry point / reset PC */
    uint16_t length;         /* Payload byte length */
    uint16_t flags;          /* CXB_FLAG_* bitfield */
} CxbHeader;
#pragma pack(pop)

#endif /* CXC_H */
