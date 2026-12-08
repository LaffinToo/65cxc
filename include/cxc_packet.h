#ifndef CXC_PACKET_H
#define CXC_PACKET_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "cxc.h"

#define CXC_DEFAULT_PACKET_SIZE 0

typedef enum {
    FIELD_TYPE_U16,
    FIELD_TYPE_U8_LOW,
    FIELD_TYPE_U8_HIGH,
    FIELD_TYPE_I16,
    FIELD_TYPE_I8
} CxCFieldType;

typedef struct {
    char     name[32];
    uint16_t offset;
    uint8_t  elem_size;
} CxCPacketMember;

typedef struct {
    char            name[32];
    uint16_t        stride;
    int             member_count;
    CxCPacketMember members[16];
} CxCPacketType;

typedef struct {
    char         name[32];
    uint16_t     offset;      /* Byte offset inside packet payload (0, 2, 4...) */
    CxCFieldType type;

    int          array_len;   /* 0 for scalar, >0 for array length */
    bool         is_signed;   /* True if signed (sb: or sw:) */
    bool         is_table;    /* True if initialized table */
    uint8_t      elem_size;   /* 1 for table8, 2 for table16 */
    int          table_len;   /* Number of table elements */
    int32_t      table_data[256]; /* Initial values */
    char         packet_type_name[32]; /* Name of packet layout type if packet-typed */
    uint16_t     stride;               /* Stride of one element in bytes */
} CxCPacketField;

typedef struct {
    char           name[32];
    uint16_t       total_size;
    int            field_count;
    CxCPacketField fields[CXC_MAX_PACKET_FIELDS];
} CxCPacketDef;

void            cxc_packet_init(CxCPacketDef *pkt, const char *name);
int             cxc_packet_add_field(CxCPacketDef *pkt, const char *name, CxCFieldType type);
int             cxc_packet_add_array(CxCPacketDef *pkt, const char *name, int start_offset, int array_len, CxCFieldType type);
int             cxc_packet_add_table(CxCPacketDef *pkt, const char *name, int start_offset, int count, uint8_t elem_size, const int32_t *data);
CxCPacketField *cxc_packet_find_field(CxCPacketDef *pkt, const char *name);

#endif /* CXC_PACKET_H */