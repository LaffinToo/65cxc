#include "cxc_parser.h"
#include "cxc.h"
#include "cxc_target_6502.h"
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#define F_OK 0
#define PATH_DELIM ";"
#else
#include <unistd.h>
#define PATH_DELIM ":"
#endif

#define CXC_MAX_SHARED_PATHS 16
/* =========================================================================
 * Hardware CPU Register Mapping (_A, _X, _Y, _SP, _AX, _XA, _AY, _YA, _XY, _YX)
 * ========================================================================= */

static const char *s_cpu_reg_names[] = {
    "_A", "_X", "_Y", "_SP", "_PC", "_AX", "_XA", "_AY", "_YA", "_XY", "_YX"};

int cxc_resolve_cpu_reg(const char *name) {
  if (!name || name[0] != '_')
    return CPU_REG_NONE;
  for (int i = 0; i <= CPU_REG_YX; i++) {
    if (strcmp(name, s_cpu_reg_names[i]) == 0)
      return i;
  }
  return CPU_REG_NONE;
}

const char *cxc_cpu_reg_name(int reg_id) {
  if (reg_id >= 0 && reg_id <= CPU_REG_YX)
    return s_cpu_reg_names[reg_id];
  return "_?";
}

const CxCPacketType *cxc_program_find_packet_type(const CxCProgram *prog,
                                                  const char *name) {
  if (!prog || !name)
    return NULL;
  for (int i = 0; i < prog->packet_type_count; i++) {
    if (strcmp(prog->packet_types[i].name, name) == 0) {
      return &prog->packet_types[i];
    }
  }
  return NULL;
}

CxCPacketType *cxc_program_add_packet_type(CxCProgram *prog, const char *name) {
  if (!prog || !name)
    return NULL;
  for (int i = 0; i < prog->packet_type_count; i++) {
    if (strcmp(prog->packet_types[i].name, name) == 0) {
      return &prog->packet_types[i];
    }
  }
  if (prog->packet_type_count >= 16)
    return NULL;
  CxCPacketType *pt = &prog->packet_types[prog->packet_type_count++];
  memset(pt, 0, sizeof(*pt));
  strncpy(pt->name, name, sizeof(pt->name) - 1);
  return pt;
}

void cxc_program_init(CxCProgram *prog) {
  memset(prog, 0, sizeof(*prog));
  strcpy(prog->module_name, "Main");
  strcpy(prog->machine, "apple2");
  prog->cpu_model = 0;
  prog->packet_type_count = 0;
  cxc_packet_init(&prog->packet, "State");
  cxc_symbols_init(&prog->symbols);
  prog->code_len = 0;
  prog->entry_ip = 0;
  prog->import_count = 0;
  prog->str_count = 0;
  prog->org = 0x0800;
  prog->data_mode = 0;
  prog->data_addr = 0x0000;
  prog->has_custom_zp = false;
  prog->zp_ptr = 0x00;
  prog->zp_t0 = 0x02;
  prog->zp_t1 = 0x04;
}

static void error_at(CxCParser *parser, CxCToken *tok, const char *msg) {
  if (parser->pass == 2) {
    fprintf(stderr, "[cxc error] Line %d, Col %d: %s (at '%.*s')\n", tok->line,
            tok->col, msg, (int)tok->length, tok->start);
  }
  parser->had_error = true;
}

static void advance(CxCParser *parser) {
  parser->previous = parser->current;
  parser->current = cxc_lexer_next(&parser->lexer);
}

static bool check(CxCParser *parser, CxCTokenType type) {
  return parser->current.type == type;
}

static bool match(CxCParser *parser, CxCTokenType type) {
  if (!check(parser, type))
    return false;
  advance(parser);
  return true;
}

static void consume(CxCParser *parser, CxCTokenType type, const char *msg) {
  if (parser->current.type == type) {
    advance(parser);
    return;
  }
  error_at(parser, &parser->current, msg);
}

static int emit_instr(CxCProgram *prog, CxCOpcode op, uint8_t dst, uint8_t src,
                      uint16_t imm, int line) {
  if (prog->code_len >= CXC_MAX_CODE_SIZE)
    return -1;
  int ip = prog->code_len++;
  CxCInstr *in = &prog->code[ip];
  in->opcode = op;
  in->r_dst = dst;
  in->r_src = src;
  in->imm_or_offset = imm;
  in->line = line;
  return ip;
}

static bool is_assign_op(CxCTokenType t) {
  return t == TOK_ASSIGN || t == TOK_PLUS_ASSIGN || t == TOK_MINUS_ASSIGN ||
         t == TOK_MUL_ASSIGN || t == TOK_DIV_ASSIGN || t == TOK_MOD_ASSIGN ||
         t == TOK_AND_ASSIGN || t == TOK_OR_ASSIGN || t == TOK_XOR_ASSIGN ||
         t == TOK_SHL_ASSIGN || t == TOK_SHR_ASSIGN;
}

static CxCOpcode assign_op_to_ir(CxCTokenType t) {
  switch (t) {
  case TOK_PLUS_ASSIGN:
    return OP_ADD;
  case TOK_MINUS_ASSIGN:
    return OP_SUB;
  case TOK_MUL_ASSIGN:
    return OP_MUL;
  case TOK_DIV_ASSIGN:
    return OP_DIV;
  case TOK_MOD_ASSIGN:
    return OP_MOD;
  case TOK_AND_ASSIGN:
    return OP_AND;
  case TOK_OR_ASSIGN:
    return OP_OR;
  case TOK_XOR_ASSIGN:
    return OP_XOR;
  case TOK_SHL_ASSIGN:
    return OP_SHL;
  case TOK_SHR_ASSIGN:
    return OP_SHR;
  default:
    return OP_NOP;
  }
}

/* Parse optional size qualifier after '*': *b:, *w:, *sb:, *sw:, *d: */
static bool parse_ptr_size_qualifier(CxCParser *parser, bool *out_signed) {
  bool is_u8 = false;
  if (out_signed)
    *out_signed = false;
  if (check(parser, TOK_IDENT)) {
    const char *s = parser->current.str_val;
    if (strcmp(s, "b") == 0 || strcmp(s, "sb") == 0 || strcmp(s, "w") == 0 ||
        strcmp(s, "sw") == 0 || strcmp(s, "d") == 0) {
      is_u8 = (strcmp(s, "b") == 0 || strcmp(s, "sb") == 0);
      if (out_signed) {
        *out_signed = (strcmp(s, "sb") == 0 || strcmp(s, "sw") == 0);
      }
      advance(parser);
      consume(
          parser, TOK_COLON,
          "Expected ':' after pointer size qualifier (*b:, *w:, *sb:, *sw:)");
    }
  }
  return is_u8;
}

static void add_table_fixup(CxCParser *parser, const char *table_name,
                            int element_idx, const char *func_name) {
  if (parser->table_fixup_count < MAX_TABLE_FIXUPS && table_name && func_name) {
    TableFwdFixup *fix = &parser->table_fixups[parser->table_fixup_count++];
    strncpy(fix->table_name, table_name, sizeof(fix->table_name) - 1);
    fix->table_name[sizeof(fix->table_name) - 1] = '\0';
    fix->element_index = element_idx;
    strncpy(fix->func_name, func_name, sizeof(fix->func_name) - 1);
    fix->func_name[sizeof(fix->func_name) - 1] = '\0';
  }
}

static void apply_table_fixups_for_func(CxCParser *parser,
                                        const char *func_name,
                                        int func_entry_ip) {
  if (!parser || !func_name)
    return;
  for (int i = 0; i < parser->table_fixup_count; i++) {
    TableFwdFixup *fix = &parser->table_fixups[i];
    if (strcmp(fix->func_name, func_name) == 0) {
      CxCPacketField *f =
          cxc_packet_find_field(&parser->prog->packet, fix->table_name);
      if (f && fix->element_index >= 0 && fix->element_index < f->table_len) {
        f->table_data[fix->element_index] =
            (int32_t)((uint32_t)func_entry_ip | CXC_TBL_FUNC_TAG);
      }
    }
  }
}

/* Resolve variable or packet field offset, creating field if new */
static uint16_t resolve_or_create_var_offset(CxCParser *parser,
                                             const char *name, bool decl_u8,
                                             bool is_signed,
                                             CxCPacketField **out_field) {
  CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, name);
  if (f) {
    if (out_field)
      *out_field = f;
    return f->offset;
  }
  CxCSymbol *sym = cxc_symbols_find(&parser->prog->symbols, name);
  if (sym && (sym->type == SYM_FIELD) && sym->is_param) {
    if (out_field)
      *out_field = NULL;
    return sym->offset;
  }

  CxCFieldType ftype = decl_u8 ? (is_signed ? FIELD_TYPE_I8 : FIELD_TYPE_U8_LOW)
                               : (is_signed ? FIELD_TYPE_I16 : FIELD_TYPE_U16);
  if (!cxc_packet_add_field(&parser->prog->packet, name, ftype)) {
    error_at(parser, &parser->current, "too many globals (packet full)");
    if (out_field)
      *out_field = NULL;
    return 0;
  }
  f = cxc_packet_find_field(&parser->prog->packet, name);
  if (f) {
    f->is_signed = is_signed;
    int sidx =
        cxc_symbols_add(&parser->prog->symbols, name, SYM_FIELD, f->offset);
    if (sidx >= 0) {
      parser->prog->symbols.symbols[sidx].is_signed = is_signed;
    } else {
      error_at(parser, &parser->current, "too many symbols");
    }
  }
  if (out_field)
    *out_field = f;
  return f ? f->offset : 0;
}

/* Resolve member offset and element size for a packet type */
static bool resolve_packet_member(const CxCPacketType *pt, const char *m_name,
                                  int *out_offset, uint8_t *out_sz) {
  if (out_offset)
    *out_offset = 0;
  if (out_sz)
    *out_sz = 1;
  if (!pt || !m_name)
    return false;
  for (int m = 0; m < pt->member_count; m++) {
    if (strcmp(pt->members[m].name, m_name) == 0) {
      if (out_offset)
        *out_offset = pt->members[m].offset;
      if (out_sz)
        *out_sz = pt->members[m].elem_size;
      return true;
    }
  }
  return false;
}

/* Forward declarations */
static void parse_statement(CxCParser *parser);
static void parse_block(CxCParser *parser);
static void parse_expression(CxCParser *parser, uint8_t target_reg);
static void parse_assignment(CxCParser *parser, bool decl_u8, bool is_signed,
                             bool is_explicit_decl);
static void parse_at_directive(CxCParser *parser);
static void parse_table_decl(CxCParser *parser);
static void parse_packet_instance(CxCParser *parser, const char *type_name);
static void parse_packet_def(CxCParser *parser);
static void load_library(CxCParser *parser, const char *lib_name);
static void cxc_link_libraries(CxCParser *parser);
static int cxc_add_string(CxCProgram *prog, const char *str);
static bool parse_func_call_tail(CxCParser *parser, const char *name,
                                 uint8_t target_reg);
static bool resolve_shared_path(const char *module_name, char *out_path,
                                size_t out_sz);

static void skip_conditional_block(CxCParser *parser, bool skip_to_ifend_only) {
  int depth = 0;
  while (!check(parser, TOK_EOF)) {
    if (match(parser, TOK_AT)) {
      if (check(parser, TOK_IDENT)) {
        const char *id = parser->current.str_val;
        if (strcmp(id, "ifcpu") == 0 || strcmp(id, "ifncpu") == 0 ||
            strcmp(id, "ifmachine") == 0 || strcmp(id, "ifnmachine") == 0) {
          depth++;
          advance(parser);
        } else if (strcmp(id, "ifend") == 0 || strcmp(id, "endif") == 0) {
          advance(parser);
          match(parser, TOK_SEMICOLON);
          if (depth == 0) {
            return;
          }
          depth--;
        } else if (strcmp(id, "else") == 0) {
          advance(parser);
          match(parser, TOK_SEMICOLON);
          if (depth == 0 && !skip_to_ifend_only) {
            return;
          }
        } else {
          advance(parser);
        }
      } else if (match(parser, TOK_ELSE)) {
        if (depth == 0 && !skip_to_ifend_only) {
          return;
        }
      } else {
        advance(parser);
      }
    } else {
      advance(parser);
    }
  }
}

static void parse_at_directive(CxCParser *parser) {
  advance(parser); /* consume '@' */
  if (check(parser, TOK_IDENT)) {
    char dir[32];
    strncpy(dir, parser->current.str_val, sizeof(dir) - 1);
    dir[sizeof(dir) - 1] = '\0';
    advance(parser);

    if (strcmp(dir, "library") == 0) {
      char lib_name[64] = {0};
      if (match(parser, TOK_STRING)) {
        strncpy(lib_name, parser->previous.str_val, sizeof(lib_name) - 1);
      } else {
        error_at(parser, &parser->current,
                 "Expected quoted library name after @library (e.g. @library "
                 "\"name\")");
      }
      match(parser, TOK_SEMICOLON);
      if (lib_name[0]) {
        load_library(parser, lib_name);
      }
      return;
    }

    if (strcmp(dir, "cpu") == 0) {
      char val[32] = {0};
      if (match(parser, TOK_STRING) || match(parser, TOK_IDENT)) {
        strncpy(val, parser->previous.str_val, sizeof(val) - 1);
      } else if (match(parser, TOK_INT)) {
        snprintf(val, sizeof(val), "%d", (int)parser->previous.int_val);
      }
      if (strcmp(val, "6502") == 0) {
        parser->prog->cpu_model = 1;
      } else {
        parser->prog->cpu_model = 0;
      }
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (strcmp(dir, "machine") == 0) {
      char m_name[64] = {0};
      if (match(parser, TOK_STRING) || match(parser, TOK_IDENT)) {
        strncpy(parser->prog->machine, parser->previous.str_val,
                sizeof(parser->prog->machine) - 1);
        parser->prog->machine[sizeof(parser->prog->machine) - 1] = '\0';
        strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
      }
      match(parser, TOK_SEMICOLON);

      /* Machine ROM resolution:
       * 1. machines/<machine>/rom.cxc
       * 2. <machine>/rom.cxc
       * 3. machines/<machine>.cxc
       * 4. <machine>.cxc */
      if (m_name[0]) {
        char cand[128];
        char resolved[256];

        const char *patterns[] = {"machines/%s/rom", "%s/rom", "machines/%s",
                                  "%s"};
        for (size_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
          snprintf(cand, sizeof(cand), patterns[i], m_name);
          if (resolve_shared_path(cand, resolved, sizeof(resolved))) {
            load_library(parser, cand);
            break;
          }
        }
      }
      return;
    }

    if (strcmp(dir, "os") == 0) {
      char os_name[64] = {0};
      if (match(parser, TOK_STRING) || match(parser, TOK_IDENT)) {
        strncpy(os_name, parser->previous.str_val, sizeof(os_name) - 1);
      }
      match(parser, TOK_SEMICOLON);

      /* Machine-qualified OS resolution:
       * 1. machines/<machine>/<os>.cxc
       * 2. <machine>/<os>.cxc
       * 3. <machine>/sys/<os>.cxc
       * 4. <machine>-<os>.cxc
       * 5. machines/<machine>-<os>.cxc
       * (Guards against cross-platform collisions like dos33 under c64) */
      if (os_name[0]) {
        char resolved[256];
        bool loaded = false;
        const char *m = parser->prog->machine[0] ? parser->prog->machine : NULL;

        if (m) {
          char p1[128], p2[128], p3[128], p4[128], p5[128];
          snprintf(p1, sizeof(p1), "machines/%s/%s", m, os_name);
          snprintf(p2, sizeof(p2), "%s/%s", m, os_name);
          snprintf(p3, sizeof(p3), "%s/sys/%s", m, os_name);
          snprintf(p4, sizeof(p4), "%s-%s", m, os_name);
          snprintf(p5, sizeof(p5), "machines/%s-%s", m, os_name);

          const char *m_patterns[] = {p1, p2, p3, p4, p5};
          for (size_t i = 0; i < sizeof(m_patterns) / sizeof(m_patterns[0]);
               i++) {
            if (resolve_shared_path(m_patterns[i], resolved,
                                    sizeof(resolved))) {
              load_library(parser, m_patterns[i]);
              loaded = true;
              break;
            }
          }
        }

        if (!loaded) {
          char err_msg[256];
          if (m) {
            snprintf(err_msg, sizeof(err_msg),
                     "Cannot resolve OS definitions for '%s' on machine '%s'",
                     os_name, m);
          } else {
            snprintf(err_msg, sizeof(err_msg),
                     "Cannot resolve OS definitions for '%s' (no @machine set)",
                     os_name);
          }
          error_at(parser, &parser->previous, err_msg);
        }
      }
      return;
    }

    if (strcmp(dir, "ifcpu") == 0 || strcmp(dir, "ifncpu") == 0) {
      bool is_not = (strcmp(dir, "ifncpu") == 0);
      char val[32] = {0};
      if (match(parser, TOK_STRING) || match(parser, TOK_IDENT)) {
        strncpy(val, parser->previous.str_val, sizeof(val) - 1);
      } else if (match(parser, TOK_INT)) {
        snprintf(val, sizeof(val), "%d", (int)parser->previous.int_val);
      }
      bool matches = false;
      if (strcmp(val, "6502") == 0 && parser->prog->cpu_model == 1)
        matches = true;
      else if ((strcmp(val, "65c02") == 0 || strcmp(val, "65C02") == 0) &&
               parser->prog->cpu_model == 0)
        matches = true;

      bool cond = is_not ? !matches : matches;
      if (!cond) {
        skip_conditional_block(parser, false);
      }
      return;
    }

    if (strcmp(dir, "ifmachine") == 0 || strcmp(dir, "ifnmachine") == 0) {
      bool is_not = (strcmp(dir, "ifnmachine") == 0);
      char val[32] = {0};
      if (match(parser, TOK_STRING) || match(parser, TOK_IDENT)) {
        strncpy(val, parser->previous.str_val, sizeof(val) - 1);
      }
      bool matches = (strcmp(parser->prog->machine, val) == 0);
      bool cond = is_not ? !matches : matches;
      if (!cond) {
        skip_conditional_block(parser, false);
      }
      return;
    }

    if (strcmp(dir, "zp") == 0) {
      int addrs[3] = {0};
      int count = 0;
      while (count < 3) {
        if (match(parser, TOK_INT)) {
          addrs[count++] = (int)parser->previous.int_val;
        } else {
          error_at(parser, &parser->current,
                   "Expected integer/hex Zero-Page address after @zp");
          break;
        }
        if (!match(parser, TOK_COMMA))
          break;
      }
      match(parser, TOK_SEMICOLON);

      if (count > 0 && !parser->prog->has_custom_zp) {
        int a1 = addrs[0];
        int a2 = (count >= 2) ? addrs[1] : (a1 + 2);
        int a3 = (count >= 3) ? addrs[2] : (a2 + 2);
        if (a1 <= 0xFE && a2 <= 0xFE && a3 <= 0xFE) {
          parser->prog->zp_ptr = (uint8_t)a1;
          parser->prog->zp_t0 = (uint8_t)a2;
          parser->prog->zp_t1 = (uint8_t)a3;
        }
      }
      return;
    }

    if (strcmp(dir, "org") == 0) {
      if (match(parser, TOK_INT)) {
        parser->prog->org = (uint16_t)parser->previous.int_val;
      }
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (strcmp(dir, "else") == 0) {
      match(parser, TOK_SEMICOLON);
      skip_conditional_block(parser, true);
      return;
    }

    if (strcmp(dir, "ifend") == 0 || strcmp(dir, "endif") == 0) {
      match(parser, TOK_SEMICOLON);
      return;
    }

    error_at(parser, &parser->previous, "Unknown '@' compiler directive");
    return;
  }

  if (match(parser, TOK_ELSE)) {
    skip_conditional_block(parser, true);
    return;
  }

  error_at(parser, &parser->current, "Expected directive name after '@'");
}

static int parse_table_elements(CxCParser *parser, const char *tbl_name,
                                int32_t table_data[256]) {
  int count = 0;
  while (!check(parser, TOK_RBRACKET) && !check(parser, TOK_EOF)) {
    bool has_brace = match(parser, TOK_LBRACE);
    while ((has_brace ? !check(parser, TOK_RBRACE)
                      : !check(parser, TOK_RBRACKET)) &&
           !check(parser, TOK_EOF)) {
      int sign = 1;
      if (match(parser, TOK_MINUS))
        sign = -1;
      if (match(parser, TOK_INT)) {
        if (count < 256) {
          table_data[count++] = sign * (int32_t)parser->previous.int_val;
        }
      } else if (match(parser, TOK_STRING)) {
        int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
        if (count < 256) {
          table_data[count++] = str_idx;
        }
      } else if (match(parser, TOK_IDENT)) {
        char id[32];
        strncpy(id, parser->previous.str_val, sizeof(id) - 1);
        id[sizeof(id) - 1] = '\0';
        if (strcmp(id, "a") == 0 && match(parser, TOK_COLON)) {
          consume(parser, TOK_IDENT, "Expected identifier after 'a:'");
          char target[32];
          strncpy(target, parser->previous.str_val, sizeof(target) - 1);
          target[sizeof(target) - 1] = '\0';
          if (cxc_resolve_cpu_reg(target) >= 0) {
            error_at(parser, &parser->previous,
                     "Cannot take address of CPU register");
          } else {
            CxCSymbol *sym = cxc_symbols_find(&parser->prog->symbols, target);
            int32_t val = 0;
            if (sym && sym->type == SYM_FUNC) {
              sym->is_referenced = true;
              if (sym->func_entry_ip >= 0) {
                val = (int32_t)((uint32_t)sym->func_entry_ip | CXC_TBL_FUNC_TAG);
              } else {
                add_table_fixup(parser, tbl_name, count, target);
              }
            } else {
              CxCPacketField *f =
                  cxc_packet_find_field(&parser->prog->packet, target);
              if (f) {
                val = (int32_t)f->offset;
              } else if (sym && sym->type == SYM_FIELD) {
                val = (int32_t)sym->offset;
              } else {
                add_table_fixup(parser, tbl_name, count, target);
              }
            }
            if (count < 256) {
              table_data[count++] = val;
            }
          }
        } else {
          error_at(parser, &parser->previous,
                   "Expected integer, string, or 'a:identifier' in table "
                   "initializer");
        }
      } else {
        error_at(parser, &parser->current,
                 "Expected table item in table initializer");
        advance(parser);
      }
      match(parser, TOK_COMMA);
    }
    if (has_brace) {
      consume(parser, TOK_RBRACE, "Expected '}' after table record");
      match(parser, TOK_COMMA);
    }
  }
  return count;
}

static void parse_table_decl(CxCParser *parser) {
  bool is_table8 = false;
  const CxCPacketType *pt = NULL;

  if (check(parser, TOK_IDENT) &&
      strcmp(parser->current.str_val, "table") == 0) {
    advance(parser);
  }
  if (match(parser, TOK_COLON)) {
    /* table:b or table:w or table:Point */
  }
  if (check(parser, TOK_IDENT)) {
    if (strcmp(parser->current.str_val, "b") == 0) {
      is_table8 = true;
      advance(parser);
    } else if (strcmp(parser->current.str_val, "w") == 0) {
      advance(parser);
    } else {
      pt = cxc_program_find_packet_type(parser->prog, parser->current.str_val);
      if (pt) {
        advance(parser);
      }
    }
  }

  consume(parser, TOK_IDENT, "Expected table name");
  char tbl_name[32];
  strncpy(tbl_name, parser->previous.str_val, sizeof(tbl_name) - 1);
  tbl_name[sizeof(tbl_name) - 1] = '\0';

  int array_len = 0;
  if (match(parser, TOK_LBRACKET)) {
    if (!check(parser, TOK_RBRACKET)) {
      consume(parser, TOK_INT, "Expected table element count in []");
      array_len = (int)parser->previous.int_val;
    }
    consume(parser, TOK_RBRACKET, "Expected ']' after table element count");
  }

  consume(parser, TOK_ASSIGN, "Expected '=' before table data");
  consume(parser, TOK_LBRACKET, "Expected '[' to begin table data");

  int32_t table_data[256];
  int count = parse_table_elements(parser, tbl_name, table_data);
  consume(parser, TOK_RBRACKET, "Expected ']' after table data");
  match(parser, TOK_SEMICOLON);

  uint8_t elem_sz = is_table8 ? 1 : (pt ? 1 : 2);
  int total_elems = (array_len > 0 && array_len > count) ? array_len : count;
  uint16_t offset = parser->prog->packet.total_size;

  cxc_packet_add_table(&parser->prog->packet, tbl_name, offset, total_elems,
                       elem_sz, table_data);
  CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, tbl_name);
  if (f) {
    if (pt) {
      strncpy(f->packet_type_name, pt->name, sizeof(f->packet_type_name) - 1);
      f->stride = pt->stride;
    } else {
      f->stride = elem_sz;
    }
  }
  cxc_symbols_add(&parser->prog->symbols, tbl_name, SYM_FIELD, offset);
}

static void parse_packet_instance(CxCParser *parser, const char *type_name) {
  const CxCPacketType *pt =
      cxc_program_find_packet_type(parser->prog, type_name);
  consume(parser, TOK_IDENT, "Expected instance name");
  char inst_name[32];
  strncpy(inst_name, parser->previous.str_val, sizeof(inst_name) - 1);
  inst_name[sizeof(inst_name) - 1] = '\0';

  int array_len = 0;
  if (match(parser, TOK_LBRACKET)) {
    consume(parser, TOK_INT, "Expected array length");
    array_len = (int)parser->previous.int_val;
    consume(parser, TOK_RBRACKET, "Expected ']'");
  }

  uint16_t stride = pt ? pt->stride : 2;
  int count = (array_len > 0) ? array_len : 1;
  uint16_t total_bytes = (uint16_t)(stride * count);
  uint16_t offset = parser->prog->packet.total_size;

  if (array_len > 0) {
    cxc_packet_add_array(&parser->prog->packet, inst_name, offset, array_len,
                         FIELD_TYPE_U8_LOW);
  } else {
    cxc_packet_add_field(&parser->prog->packet, inst_name, FIELD_TYPE_U8_LOW);
  }

  CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, inst_name);
  if (f) {
    f->offset = offset;
    f->stride = stride;
    f->elem_size = stride;
    if (pt)
      strncpy(f->packet_type_name, pt->name, sizeof(f->packet_type_name) - 1);
  }
  cxc_symbols_add(&parser->prog->symbols, inst_name, SYM_FIELD, offset);
  parser->prog->packet.total_size += total_bytes;
  match(parser, TOK_SEMICOLON);
}

static int cxc_add_string(CxCProgram *prog, const char *str) {
  for (int i = 0; i < prog->str_count; i++) {
    if (strcmp(prog->str_table[i], str) == 0)
      return i;
  }
  if (prog->str_count < CXC_MAX_STRINGS) {
    int idx = prog->str_count++;
    strncpy(prog->str_table[idx], str, sizeof(prog->str_table[idx]) - 1);
    prog->str_table[idx][sizeof(prog->str_table[idx]) - 1] = '\0';
    return idx;
  }
  return 0;
}

static char *cxc_read_file_text(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (sz < 0) {
    fclose(f);
    return NULL;
  }
  char *buf = (char *)malloc(sz + 1);
  if (!buf) {
    fclose(f);
    return NULL;
  }
  size_t rd = fread(buf, 1, sz, f);
  buf[rd] = '\0';
  fclose(f);
  return buf;
}

static bool resolve_shared_path(const char *module_name, char *out_path,
                                size_t out_sz) {
  // 1. Direct path check first
  if (access(module_name, F_OK) == 0) {
    if ((size_t)snprintf(out_path, out_sz, "%s", module_name) < out_sz) {
      return true;
    }
  }
  if (strstr(module_name, ".cxc") == NULL) {
    char direct_ext[512];
    if ((size_t)snprintf(direct_ext, sizeof(direct_ext), "%s.cxc",
                         module_name) < sizeof(direct_ext)) {
      if (access(direct_ext, F_OK) == 0) {
        if ((size_t)snprintf(out_path, out_sz, "%s", direct_ext) < out_sz) {
          return true;
        }
      }
    }
  }

  // 2. Extract environment string safely into a mutable buffer
  const char *env_val = getenv("CXC_SHARED");
  char *env_copy = NULL;
  if (env_val && strlen(env_val) > 0) {
    env_copy = strdup(env_val);
  }

  // 3. Populate our static path array
  char *paths[CXC_MAX_SHARED_PATHS];
  int path_count = 0;

  if (env_copy) {
    char *saveptr = NULL;
#if defined(__TINYC__) && defined(_WIN32)
    char *strtok_s(char *str, const char *delim, char **context);
#endif
#ifdef _WIN32
    char *token = strtok_s(env_copy, PATH_DELIM, &saveptr);
#else
    char *token = strtok_r(env_copy, PATH_DELIM, &saveptr);
#endif

    while (token != NULL && path_count < CXC_MAX_SHARED_PATHS) {
      // Trim leading/trailing spaces if any exist in token
      while (*token == ' ')
        token++;
      size_t t_len = strlen(token);
      while (t_len > 0 && token[t_len - 1] == ' ') {
        token[t_len - 1] = '\0';
        t_len--;
      }

      if (t_len > 0) {
        paths[path_count++] = token;
      }

#ifdef _WIN32
      token = strtok_s(NULL, PATH_DELIM, &saveptr);
#else
      token = strtok_r(NULL, PATH_DELIM, &saveptr);
#endif
    }
  }

  // Fallback Rule: If env missing, empty, or zero usable items found, default
  // to "./lib"
  char *fallback_path = "./lib";
  if (path_count == 0) {
    paths[0] = fallback_path;
    path_count = 1;
  }

  // 4. Iterate over collected items to resolve the file location
  bool resolved = false;
  for (int i = 0; i < path_count; i++) {
    char base_root[512] = {0};
    char *curr_path = paths[i];

    // Handle Unix/Windows home directory expansion safely
    if (curr_path[0] == '~') {
      const char *home = getenv("HOME");
      if (!home)
        home = getenv("USERPROFILE");

      if (home) {
        snprintf(base_root, sizeof(base_root), "%s%s", home, curr_path + 1);
      } else {
        snprintf(base_root, sizeof(base_root), "%s", curr_path);
      }
    } else {
      snprintf(base_root, sizeof(base_root), "%s", curr_path);
    }

    // Drop trailing separator slashes to prevent double slashes later
    size_t br_len = strlen(base_root);
    if (br_len > 0 &&
        (base_root[br_len - 1] == '/' || base_root[br_len - 1] == '\\')) {
      base_root[br_len - 1] = '\0';
    }

    char test_path[512];

    // Match Scenario A: Raw path match
    snprintf(test_path, sizeof(test_path), "%s/%s", base_root, module_name);
    if (access(test_path, F_OK) == 0) {
      if ((size_t)snprintf(out_path, out_sz, "%s", test_path) < out_sz) {
        resolved = true;
        break;
      }
    }

    // Match Scenario B: Auto-append missing extension check
    if (strstr(module_name, ".cxc") == NULL) {
      snprintf(test_path, sizeof(test_path), "%s/%s.cxc", base_root,
               module_name);
      if (access(test_path, F_OK) == 0) {
        if ((size_t)snprintf(out_path, out_sz, "%s", test_path) < out_sz) {
          resolved = true;
          break;
        }
      }
    }
  }

  // 5. Cleanup the buffer allocations safely
  if (env_copy) {
    free(env_copy);
  }

  return resolved;
}

void resolve_import_path(const char *current_source, const char *import_path,
                         char *out_path, size_t out_sz) {
  // Check our centralized environment resolver first
  if (resolve_shared_path(import_path, out_path, out_sz)) {
    return;
  }

  // Fallback to local source folder resolution path
  char dir[512] = {0};
  if (current_source && *current_source) {
    const char *last_slash = strrchr(current_source, '/');
    if (!last_slash)
      last_slash = strrchr(current_source, '\\');
    if (last_slash) {
      size_t dlen = (size_t)(last_slash - current_source);
      if (dlen < sizeof(dir)) {
        strncpy(dir, current_source, dlen);
        dir[dlen] = '\0';
      }
    }
  }

  if (strlen(dir) > 0) {
    snprintf(out_path, out_sz, "%s/%s", dir, import_path);
  } else {
    snprintf(out_path, out_sz, "%s", import_path);
  }
}

static void load_library(CxCParser *parser, const char *lib_name) {
  char resolved[256];
  if (!resolve_shared_path(lib_name, resolved, sizeof(resolved))) {
    char err_msg[300];
    snprintf(err_msg, sizeof(err_msg), "Cannot resolve library '%s'", lib_name);
    error_at(parser, &parser->previous, err_msg);
    return;
  }

  /* Check if already loaded */
  for (int i = 0; i < parser->prog->library_count; i++) {
    if (strcmp(parser->prog->libraries[i].name, lib_name) == 0 ||
        strcmp(parser->prog->libraries[i].filepath, resolved) == 0) {
      return;
    }
  }

  if (parser->prog->library_count >= CXC_MAX_LIBRARIES) {
    error_at(parser, &parser->previous, "Maximum library count exceeded");
    return;
  }

  char *src = cxc_read_file_text(resolved);
  if (!src) {
    char err_msg[300];
    snprintf(err_msg, sizeof(err_msg), "Failed reading library file '%s'",
             resolved);
    error_at(parser, &parser->previous, err_msg);
    return;
  }

  CxCProgram *lib_prog = (CxCProgram *)calloc(1, sizeof(CxCProgram));
  if (!lib_prog) {
    free(src);
    error_at(parser, &parser->previous, "Out of memory allocating library");
    return;
  }
  cxc_program_init(lib_prog);
  snprintf(lib_prog->source_path, sizeof(lib_prog->source_path), "%s",
           resolved);
  if (!cxc_parse_source(lib_prog, src)) {
    char err_msg[300];
    snprintf(err_msg, sizeof(err_msg), "Failed parsing library '%s'", resolved);
    error_at(parser, &parser->previous, err_msg);
    free(src);
    free(lib_prog);
    return;
  }
  free(src);

  int lib_idx = parser->prog->library_count++;
  CxCLibrary *lib = &parser->prog->libraries[lib_idx];
  snprintf(lib->name, sizeof(lib->name), "%s", lib_name);
  snprintf(lib->filepath, sizeof(lib->filepath), "%s", resolved);
  lib->prog = lib_prog;

  /* Register library functions in symbol table */
  for (int s = 0; s < lib_prog->symbols.count; s++) {
    CxCSymbol *ls = &lib_prog->symbols.symbols[s];
    if (ls->type == SYM_FUNC && ls->func_entry_ip >= 0) {
      int idx = cxc_symbols_add(&parser->prog->symbols, ls->name, SYM_FUNC, 0);
      if (idx >= 0) {
        CxCSymbol *sym = &parser->prog->symbols.symbols[idx];
        sym->is_library = true;
        sym->is_referenced = false;
        sym->lib_idx = lib_idx;
        sym->lib_func_ip = ls->func_entry_ip;
        sym->func_entry_ip = -1;
      }
    }
  }
}

static void cxc_link_libraries(CxCParser *parser) {
  bool newly_linked = true;
  if (!parser || !parser->prog)
    return;
  while (newly_linked) {
    newly_linked = false;
    for (int s = 0; s < parser->prog->symbols.count; s++) {
      CxCSymbol *sym = &parser->prog->symbols.symbols[s];
      if (!sym->is_library || !sym->is_referenced)
        continue;

      if (parser->pass == 1 && sym->func_entry_ip >= 0)
        continue;

      if (sym->lib_idx < 0 || sym->lib_idx >= parser->prog->library_count)
        continue;
      CxCLibrary *lib = &parser->prog->libraries[sym->lib_idx];
      CxCProgram *lib_prog = lib->prog;
      if (!lib_prog)
        continue;

      int start_ip = sym->lib_func_ip;
      if (start_ip < 0 || start_ip >= lib_prog->code_len)
        continue;
      int end_ip = start_ip;
      while (end_ip < lib_prog->code_len &&
             lib_prog->code[end_ip].opcode != OP_RET) {
        end_ip++;
      }
      int func_len = (end_ip - start_ip + 1);

      int emitted_start = parser->prog->code_len;
      if (parser->pass == 1) {
        sym->func_entry_ip = emitted_start;
      }

      for (int i = 0;
           i < func_len && parser->prog->code_len < CXC_MAX_CODE_SIZE; i++) {
        CxCInstr in = lib_prog->code[start_ip + i];

        if (in.opcode == OP_LOAD_STR &&
            in.imm_or_offset < lib_prog->str_count) {
          in.imm_or_offset = (uint16_t)cxc_add_string(
              parser->prog, lib_prog->str_table[in.imm_or_offset]);
        }

        if (in.opcode == OP_JMP || in.opcode == OP_JZ || in.opcode == OP_JNZ) {
          int rel = (int)in.imm_or_offset - start_ip;
          in.imm_or_offset = (uint16_t)(emitted_start + rel);
        }

        if (in.opcode == OP_CALL_INTERNAL) {
          for (int cs = 0; cs < lib_prog->symbols.count; cs++) {
            if (lib_prog->symbols.symbols[cs].func_entry_ip ==
                in.imm_or_offset) {
              const char *callee_name = lib_prog->symbols.symbols[cs].name;
              CxCSymbol *callee_sym =
                  cxc_symbols_find(&parser->prog->symbols, callee_name);
              if (callee_sym && callee_sym->is_library) {
                if (!callee_sym->is_referenced) {
                  callee_sym->is_referenced = true;
                  newly_linked = true;
                }
                if (parser->pass == 2 && callee_sym->func_entry_ip >= 0) {
                  in.imm_or_offset = (uint16_t)callee_sym->func_entry_ip;
                }
              }
              break;
            }
          }
        }

        parser->prog->code[parser->prog->code_len++] = in;
      }

      if (parser->pass == 1) {
        newly_linked = true;
      }
    }
    if (parser->pass == 2)
      break;
  }
}

/* Parse Import Statement */
static void parse_import(CxCParser *parser) {
  advance(parser); /* consume 'import' */
  consume(parser, TOK_STRING, "Expected module path string after 'import'");

  char rel_path[256];
  snprintf(rel_path, sizeof(rel_path), "%s", parser->previous.str_val);

  char resolved[256];
  resolve_import_path(parser->prog->source_path, rel_path, resolved,
                      sizeof(resolved));

  /* Check if already imported */
  for (int i = 0; i < parser->prog->import_count; i++) {
    if (strcmp(parser->prog->imports[i].filepath, resolved) == 0 ||
        strcmp(parser->prog->imports[i].filepath, rel_path) == 0) {
      match(parser, TOK_SEMICOLON);
      return;
    }
  }

  char *src = cxc_read_file_text(resolved);
  if (!src) {
    /* Also try relative path directly */
    src = cxc_read_file_text(rel_path);
  }
  if (!src) {
    char err_msg[300];
    snprintf(err_msg, sizeof(err_msg), "Cannot open imported module file '%s'",
             resolved);
    error_at(parser, &parser->previous, err_msg);
    match(parser, TOK_SEMICOLON);
    return;
  }

  CxCProgram *imp_prog = (CxCProgram *)calloc(1, sizeof(CxCProgram));
  if (!imp_prog) {
    free(src);
    error_at(parser, &parser->previous,
             "Out of memory allocating imported module");
    match(parser, TOK_SEMICOLON);
    return;
  }
  cxc_program_init(imp_prog);
  snprintf(imp_prog->source_path, sizeof(imp_prog->source_path), "%s",
           resolved);
  if (!cxc_parse_source(imp_prog, src)) {
    char err_msg[300];
    snprintf(err_msg, sizeof(err_msg), "Failed to parse imported module '%s'",
             resolved);
    error_at(parser, &parser->previous, err_msg);
    free(src);
    free(imp_prog);
    match(parser, TOK_SEMICOLON);
    return;
  }
  free(src);

  if (imp_prog->code_len > 0) {
    int skip_jmp =
        emit_instr(parser->prog, OP_JMP, 0, 0, 0, parser->previous.line);
    int base_ip = parser->prog->code_len;
    int str_map[CXC_MAX_STRINGS];
    for (int si = 0; si < imp_prog->str_count; si++) {
      str_map[si] = cxc_add_string(parser->prog, imp_prog->str_table[si]);
    }
    for (int i = 0; i < imp_prog->code_len; i++) {
      CxCInstr in = imp_prog->code[i];
      if (in.opcode == OP_LOAD_STR && in.imm_or_offset < imp_prog->str_count) {
        in.imm_or_offset = (uint16_t)str_map[in.imm_or_offset];
      }
      if (in.opcode == OP_JMP || in.opcode == OP_JZ || in.opcode == OP_JNZ ||
          in.opcode == OP_CALL_INTERNAL) {
        in.imm_or_offset += (uint16_t)base_ip;
      }
      if (parser->prog->code_len < CXC_MAX_CODE_SIZE) {
        parser->prog->code[parser->prog->code_len++] = in;
      }
    }
    parser->prog->code[skip_jmp].imm_or_offset =
        (uint16_t)parser->prog->code_len;
    for (int s = 0; s < imp_prog->symbols.count; s++) {
      if (imp_prog->symbols.symbols[s].type == SYM_FUNC) {
        imp_prog->symbols.symbols[s].func_entry_ip += base_ip;
        imp_prog->symbols.symbols[s].offset =
            (uint16_t)imp_prog->symbols.symbols[s].func_entry_ip;
      }
    }
  }

  if (parser->prog->import_count < CXC_MAX_IMPORTS) {
    CxCImportedModule *imp =
        &parser->prog->imports[parser->prog->import_count++];
    snprintf(imp->name, sizeof(imp->name), "%s", imp_prog->module_name);
    snprintf(imp->filepath, sizeof(imp->filepath), "%s", resolved);
    imp->symbols = imp_prog->symbols;
    imp->packet = imp_prog->packet;
    imp->is_loaded = true;
  }

  free(imp_prog);
  match(parser, TOK_SEMICOLON);
}

/* Call argument parsing (returns CXC_CPUREG_XFER|reg when arg is already in a
 * CPU register) */
static uint8_t parse_call_args(CxCParser *parser) {
  int arg_idx = 0;
  uint8_t call_flags =
      (uint8_t)(CXC_CPUREG_XFER |
                CPU_REG_A); /* Default for 0-arg calls: keep _A intact */
  if (!check(parser, TOK_RPAREN)) {
    call_flags = 0;
    do {
      uint8_t arg_reg = (arg_idx < 8) ? (uint8_t)arg_idx : 0;
      int start_ip = parser->prog->code_len;
      if (match(parser, TOK_STRING)) {
        int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
        emit_instr(parser->prog, OP_LOAD_STR, arg_reg, 0, (uint16_t)str_idx,
                   parser->previous.line);
      } else {
        parse_expression(parser, arg_reg);
      }
      /* If sole argument is a bare CPU register (e.g. cout(_A)), elide
       * evaluation */
      if (arg_idx == 0 && !check(parser, TOK_COMMA) &&
          parser->prog->code_len == start_ip + 1 &&
          parser->prog->code[start_ip].opcode == OP_GET_CPUREG) {
        call_flags =
            (uint8_t)(CXC_CPUREG_XFER | parser->prog->code[start_ip].r_src);
        parser->prog->code_len = start_ip;
      }
      arg_idx++;
    } while (match(parser, TOK_COMMA));
  }
  consume(parser, TOK_RPAREN, "Expected ')' after function arguments");
  return call_flags;
}

/* Helper for resolving Scoped Call (mod::fn) */
static bool resolve_scoped_call(CxCParser *parser, const char *mod_name,
                                const char *fn_name, uint8_t target_reg,
                                uint8_t call_flags, int line) {
  /* 1. Current Module */
  if (strcmp(mod_name, parser->prog->module_name) == 0) {
    CxCSymbol *sym = cxc_symbols_find(&parser->prog->symbols, fn_name);
    if (sym && sym->type == SYM_EXTERN_SYS) {
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, call_flags, sym->offset,
                 line);
      return true;
    } else if (sym && sym->type == SYM_FUNC) {
      uint16_t addr =
          (sym->func_entry_ip >= 0) ? (uint16_t)sym->func_entry_ip : 0;
      emit_instr(parser->prog, OP_CALL_INTERNAL, target_reg, call_flags, addr,
                 line);
      return true;
    }
  }

  /* 2. Imported Modules */
  for (int i = 0; i < parser->prog->import_count; i++) {
    CxCImportedModule *imp = &parser->prog->imports[i];
    if (strcmp(imp->name, mod_name) == 0) {
      CxCSymbol *sym = cxc_symbols_find(&imp->symbols, fn_name);
      if (!sym) {
        char err_msg[200];
        snprintf(err_msg, sizeof(err_msg),
                 "Function '%s' does not exist in module '%s'", fn_name,
                 mod_name);
        error_at(parser, &parser->previous, err_msg);
        return false;
      }
      if (!sym->is_exported && sym->type != SYM_EXTERN_SYS) {
        char err_msg[200];
        snprintf(err_msg, sizeof(err_msg),
                 "Cannot access private function '%s' of module '%s'", fn_name,
                 mod_name);
        error_at(parser, &parser->previous, err_msg);
        return false;
      }
      if (sym->type == SYM_EXTERN_SYS) {
        emit_instr(parser->prog, OP_CALL_SYS, target_reg, call_flags,
                   sym->offset, line);
        return true;
      } else if (sym->type == SYM_FUNC) {
        emit_instr(parser->prog, OP_CALL_INTERNAL, target_reg, call_flags,
                   (uint16_t)sym->func_entry_ip, line);
        return true;
      }
    }
  }

  char err_msg[200];
  snprintf(err_msg, sizeof(err_msg), "Unknown module '%s'", mod_name);
  error_at(parser, &parser->previous, err_msg);
  return false;
}

/* Parse and emit calls for built-ins, standard functions, and scoped calls.
 * Returns true if a call was parsed and handled. */
static bool parse_func_call_tail(CxCParser *parser, const char *name,
                                 uint8_t target_reg) {
  /* Check for module::function scoped call */
  if (match(parser, TOK_COLON_COLON)) {
    consume(parser, TOK_IDENT, "Expected function name after '::'");
    char fn_name[32];
    strncpy(fn_name, parser->previous.str_val, sizeof(fn_name) - 1);
    fn_name[sizeof(fn_name) - 1] = '\0';

    consume(parser, TOK_LPAREN, "Expected '(' after scoped function name");
    uint8_t call_flags = parse_call_args(parser);
    resolve_scoped_call(parser, name, fn_name, target_reg, call_flags,
                        parser->previous.line);
    return true;
  }

  /* Language-level built-in print(...) and println(...) */
  if (strcmp(name, "print") == 0 && match(parser, TOK_LPAREN)) {
    if (match(parser, TOK_STRING)) {
      int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
      emit_instr(parser->prog, OP_LOAD_STR, target_reg, 0, (uint16_t)str_idx,
                 parser->previous.line);
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, 0, 0x0016,
                 parser->previous.line);
    } else {
      parse_expression(parser, target_reg);
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, 0, 0x0017,
                 parser->previous.line);
    }
    consume(parser, TOK_RPAREN, "Expected ')' after print argument");
    return true;
  }

  if (strcmp(name, "println") == 0 && match(parser, TOK_LPAREN)) {
    if (check(parser, TOK_RPAREN)) {
      /* Empty println() -> emit newline */
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, 0, 0x001A,
                 parser->previous.line);
    } else if (match(parser, TOK_STRING)) {
      int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
      emit_instr(parser->prog, OP_LOAD_STR, target_reg, 0, (uint16_t)str_idx,
                 parser->previous.line);
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, 0, 0x0018,
                 parser->previous.line);
    } else {
      parse_expression(parser, target_reg);
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, 0, 0x0019,
                 parser->previous.line);
    }
    consume(parser, TOK_RPAREN, "Expected ')' after println argument");
    return true;
  }

  /* Standard Function Call */
  if (match(parser, TOK_LPAREN)) {
    uint8_t call_flags = parse_call_args(parser);
    CxCSymbol *sym = cxc_symbols_find(&parser->prog->symbols, name);
    if (sym && sym->type == SYM_EXTERN_SYS) {
      emit_instr(parser->prog, OP_CALL_SYS, target_reg, call_flags, sym->offset,
                 parser->previous.line);
      return true;
    } else if (sym && sym->type == SYM_FUNC) {
      if (sym->is_library)
        sym->is_referenced = true;
      uint16_t addr =
          (sym->func_entry_ip >= 0) ? (uint16_t)sym->func_entry_ip : 0;
      emit_instr(parser->prog, OP_CALL_INTERNAL, target_reg, call_flags, addr,
                 parser->previous.line);
      return true;
    } else {
      CxCPacketField *fn_var =
          cxc_packet_find_field(&parser->prog->packet, name);
      if (fn_var || (sym && sym->type == SYM_FIELD)) {
        uint16_t f_off = fn_var ? fn_var->offset : sym->offset;
        uint8_t u8_flag = (fn_var && fn_var->elem_size == 1) ? 1 : 0;
        emit_instr(parser->prog, OP_LOAD_FIELD, target_reg, u8_flag, f_off,
                   parser->previous.line);
        emit_instr(parser->prog, OP_CALL_IND, target_reg, call_flags, 0,
                   parser->previous.line);
        return true;
      }
      if (parser->pass == 1) {
        cxc_symbols_add_forward_decl(&parser->prog->symbols, name, false, false,
                                     parser->previous.line);
        emit_instr(parser->prog, OP_CALL_INTERNAL, target_reg, call_flags, 0,
                   parser->previous.line);
        return true;
      }
      char err_msg[200];
      snprintf(err_msg, sizeof(err_msg), "Undefined function '%s'", name);
      error_at(parser, &parser->previous, err_msg);
      return true;
    }
  }

  return false;
}

static void parse_primary(CxCParser *parser, uint8_t target_reg) {
  /* Size-qualified direct memory dereference: *b:addr, *w:addr, *sb:addr,
   * *sw:addr, *d:addr */
  if (match(parser, TOK_STAR)) {
    int line = parser->previous.line;
    bool ptr_signed = false;
    bool is_u8 = parse_ptr_size_qualifier(parser, &ptr_signed);
    if (ptr_signed)
      parser->last_expr_signed = true;
    CxCOpcode peek_op = is_u8 ? OP_PEEK_U8 : OP_PEEK_U16;
    CxCOpcode poke_op = is_u8 ? OP_POKE_U8 : OP_POKE_U16;
    uint8_t addr_reg = CXC_ADDR_IMM;
    uint16_t imm_addr = 0;
    uint8_t peek_dst =
        (ptr_signed && is_u8) ? (uint8_t)(target_reg | 0x20) : target_reg;

    if (match(parser, TOK_INT)) {
      imm_addr = (uint16_t)parser->previous.int_val;
      emit_instr(parser->prog, peek_op, peek_dst, CXC_ADDR_IMM, imm_addr, line);
    } else {
      addr_reg = (target_reg + 1) % 8;
      parse_primary(parser, addr_reg);
      emit_instr(parser->prog, peek_op, peek_dst, addr_reg, 0, line);
    }

    /* Postfix ++ / -- on dereferenced pointer */
    if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
      bool is_inc = (parser->previous.type == TOK_INC);
      uint8_t tmp_reg = (target_reg + 2) % 8;
      uint8_t one_reg = (target_reg + 3) % 8;
      emit_instr(parser->prog, OP_MOV, tmp_reg, target_reg, 0, line);
      emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1, line);
      emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, tmp_reg, one_reg, 0,
                 line);
      emit_instr(parser->prog, poke_op, tmp_reg, addr_reg, imm_addr, line);
    }
    return;
  }

  /* Prefix increment / decrement: ++x, --x, ++_X, ++*b:addr */
  if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
    bool is_inc = (parser->previous.type == TOK_INC);
    int line = parser->previous.line;
    uint8_t one_reg = (target_reg + 1) % 8;

    if (match(parser, TOK_STAR)) {
      bool ptr_signed = false;
      bool is_u8 = parse_ptr_size_qualifier(parser, &ptr_signed);
      if (ptr_signed)
        parser->last_expr_signed = true;
      CxCOpcode peek_op = is_u8 ? OP_PEEK_U8 : OP_PEEK_U16;
      CxCOpcode poke_op = is_u8 ? OP_POKE_U8 : OP_POKE_U16;
      if (match(parser, TOK_INT)) {
        uint16_t addr = (uint16_t)parser->previous.int_val;
        emit_instr(parser->prog, peek_op, target_reg, CXC_ADDR_IMM, addr, line);
        emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1, line);
        emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, target_reg, one_reg,
                   0, line);
        emit_instr(parser->prog, poke_op, target_reg, CXC_ADDR_IMM, addr, line);
      } else {
        uint8_t addr_reg = (target_reg + 2) % 8;
        parse_primary(parser, addr_reg);
        emit_instr(parser->prog, peek_op, target_reg, addr_reg, 0, line);
        emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1, line);
        emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, target_reg, one_reg,
                   0, line);
        emit_instr(parser->prog, poke_op, target_reg, addr_reg, 0, line);
      }
      return;
    }

    if (match(parser, TOK_IDENT)) {
      char name[32];
      strncpy(name, parser->previous.str_val, sizeof(name) - 1);
      name[sizeof(name) - 1] = '\0';

      int cpu_reg = cxc_resolve_cpu_reg(name);
      if (cpu_reg >= 0) {
        emit_instr(parser->prog, OP_SET_CPUREG, CXC_CPUREG_INC,
                   (uint8_t)cpu_reg, is_inc ? 1u : 0xFFFFu, line);
        emit_instr(parser->prog, OP_GET_CPUREG, target_reg, (uint8_t)cpu_reg, 0,
                   line);
        return;
      }

      CxCPacketField *f = NULL;
      uint16_t offset =
          resolve_or_create_var_offset(parser, name, false, false, &f);
      bool is_u8_elem = (f && f->elem_size == 1);

      if (match(parser, TOK_LBRACKET)) {
        uint8_t idx_reg = (target_reg + 2) % 8;
        parse_expression(parser, idx_reg);
        consume(parser, TOK_RBRACKET, "Expected ']' after array index");
        emit_instr(parser->prog, is_u8_elem ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM,
                   target_reg, idx_reg, offset, line);
        emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1, line);
        emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, target_reg, one_reg,
                   0, line);
        emit_instr(parser->prog, is_u8_elem ? OP_STORE_ELEM_U8 : OP_STORE_ELEM,
                   target_reg, idx_reg, offset, line);
        return;
      }

      emit_instr(parser->prog, OP_LOAD_FIELD, target_reg, is_u8_elem ? 1 : 0,
                 offset, line);
      emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1, line);
      emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, target_reg, one_reg, 0,
                 line);
      emit_instr(parser->prog, OP_STORE_FIELD, target_reg, is_u8_elem ? 1 : 0,
                 offset, line);
      return;
    }

    error_at(parser, &parser->current,
             "Expected variable, register, or pointer after '++'/'--'");
    return;
  }

  if (match(parser, TOK_INT)) {
    emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 0,
               (uint16_t)parser->previous.int_val, parser->previous.line);
    return;
  }

  if (match(parser, TOK_STRING)) {
    int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
    emit_instr(parser->prog, OP_LOAD_STR, target_reg, 0, (uint16_t)str_idx,
               parser->previous.line);
    return;
  }

  if (match(parser, TOK_IDENT)) {
    char name[32];
    strncpy(name, parser->previous.str_val, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';

    /* Address-of prefix: a:var or a:fn */
    if (strcmp(name, "a") == 0 && match(parser, TOK_COLON)) {
      int line = parser->previous.line;
      consume(parser, TOK_IDENT, "Expected identifier after 'a:'");
      char target[32];
      strncpy(target, parser->previous.str_val, sizeof(target) - 1);
      target[sizeof(target) - 1] = '\0';

      /* Cannot take address of CPU register */
      if (cxc_resolve_cpu_reg(target) >= 0) {
        error_at(parser, &parser->previous,
                 "Cannot take address of CPU register");
        return;
      }

      /* 1. Check if it's a function */
      CxCSymbol *sym = cxc_symbols_find(&parser->prog->symbols, target);
      if (sym && sym->type == SYM_FUNC) {
        sym->is_referenced = true;
        uint16_t addr =
            (sym->func_entry_ip >= 0) ? (uint16_t)sym->func_entry_ip : 0;
        emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 1, addr, line);
        return;
      }

      /* 2. Check if it's a variable / packet field */
      CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, target);
      if (f) {
        emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 0, f->offset, line);
        return;
      }
      if (sym && sym->type == SYM_FIELD) {
        emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 0, sym->offset, line);
        return;
      }

      if (parser->pass == 1) {
        emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 0, 0, line);
        return;
      }

      error_at(parser, &parser->previous, "Undefined identifier after 'a:'");
      return;
    }

    /* Hardware CPU Register Read (_A, _X, _Y, _SP, _AX, _XA, _AY, _YA, _XY,
     * _YX) */
    int cpu_reg = cxc_resolve_cpu_reg(name);
    if (cpu_reg >= 0) {
      emit_instr(parser->prog, OP_GET_CPUREG, target_reg, (uint8_t)cpu_reg, 0,
                 parser->previous.line);
      if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
        bool is_inc = (parser->previous.type == TOK_INC);
        emit_instr(parser->prog, OP_SET_CPUREG, CXC_CPUREG_INC,
                   (uint8_t)cpu_reg, is_inc ? 1u : 0xFFFFu,
                   parser->previous.line);
      }
      return;
    }

    /* Check for function calls (built-ins, internal, sys, or scoped calls) */
    if (parse_func_call_tail(parser, name, target_reg)) {
      return;
    }

    if (match(parser, TOK_LBRACKET)) {
      uint8_t idx_reg = (target_reg + 1) % 8;
      parse_expression(parser, idx_reg);
      consume(parser, TOK_RBRACKET, "Expected ']' after array index");
      CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, name);

      if (match(parser, TOK_DOT)) {
        consume(parser, TOK_IDENT, "Expected field name after '.'");
        char m_name[32];
        strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
        m_name[sizeof(m_name) - 1] = '\0';

        const CxCPacketType *pt =
            f ? cxc_program_find_packet_type(parser->prog, f->packet_type_name)
              : NULL;
        int m_offset = 0;
        uint8_t m_sz = 1;
        resolve_packet_member(pt, m_name, &m_offset, &m_sz);
        uint16_t stride =
            (f && f->stride > 0) ? f->stride : (pt ? pt->stride : 1);
        if (stride > 1) {
          uint8_t stride_reg = (target_reg + 2) % 8;
          emit_instr(parser->prog, OP_LOAD_IMM, stride_reg, 0, stride,
                     parser->previous.line);
          emit_instr(parser->prog, OP_MUL, idx_reg, stride_reg, 0,
                     parser->previous.line);
        }
        if (m_offset > 0) {
          uint8_t off_reg = (target_reg + 2) % 8;
          emit_instr(parser->prog, OP_LOAD_IMM, off_reg, 0, (uint16_t)m_offset,
                     parser->previous.line);
          emit_instr(parser->prog, OP_ADD, idx_reg, off_reg, 0,
                     parser->previous.line);
        }
        uint16_t base_offset = f ? f->offset : 0;
        emit_instr(parser->prog, (m_sz == 1) ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM,
                   target_reg, idx_reg, base_offset, parser->previous.line);
        return;
      }

      uint16_t base_offset = f ? f->offset : 0;
      bool is_u8_elem = (f && f->elem_size == 1);
      emit_instr(parser->prog, is_u8_elem ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM,
                 target_reg, idx_reg, base_offset, parser->previous.line);

      if (match(parser, TOK_LPAREN)) {
        uint8_t call_flags = parse_call_args(parser);
        emit_instr(parser->prog, OP_CALL_IND, target_reg, call_flags, 0,
                   parser->previous.line);
        return;
      }

      if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
        bool is_inc = (parser->previous.type == TOK_INC);
        uint8_t tmp_reg = (target_reg + 2) % 8;
        uint8_t one_reg = (target_reg + 3) % 8;
        emit_instr(parser->prog, OP_MOV, tmp_reg, target_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1,
                   parser->previous.line);
        emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, tmp_reg, one_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, is_u8_elem ? OP_STORE_ELEM_U8 : OP_STORE_ELEM,
                   tmp_reg, idx_reg, base_offset, parser->previous.line);
      }
      return;
    }

    CxCPacketField *f = cxc_packet_find_field(&parser->prog->packet, name);
    uint16_t var_offset = 0;
    bool found_var = false;
    CxCSymbol *sym = NULL;
    if (f) {
      var_offset = f->offset;
      found_var = true;
    } else {
      sym = cxc_symbols_find(&parser->prog->symbols, name);
      if (sym && (sym->type == SYM_FIELD)) {
        var_offset = sym->offset;
        found_var = true;
      }
    }

    if (found_var) {
      bool is_signed_var = (f && f->is_signed) || (sym && sym->is_signed);
      if (is_signed_var) {
        parser->last_expr_signed = true;
      }
      uint8_t is_u8_var =
          (f && f->elem_size == 1) ? (is_signed_var ? 2 : 1) : 0;
      if (match(parser, TOK_DOT)) {
        consume(parser, TOK_IDENT, "Expected field name after '.'");
        char m_name[32];
        strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
        m_name[sizeof(m_name) - 1] = '\0';
        const CxCPacketType *pt =
            f ? cxc_program_find_packet_type(parser->prog, f->packet_type_name)
              : NULL;
        int m_offset = 0;
        uint8_t m_sz = 1;
        resolve_packet_member(pt, m_name, &m_offset, &m_sz);
        var_offset += (uint16_t)m_offset;
        is_u8_var = (m_sz == 1) ? 1 : 0;
      }
      emit_instr(parser->prog, OP_LOAD_FIELD, target_reg, is_u8_var, var_offset,
                 parser->previous.line);
      if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
        bool is_inc = (parser->previous.type == TOK_INC);
        uint8_t tmp_reg = (target_reg + 1) % 8;
        uint8_t one_reg = (target_reg + 2) % 8;
        emit_instr(parser->prog, OP_MOV, tmp_reg, target_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, OP_LOAD_IMM, one_reg, 0, 1,
                   parser->previous.line);
        emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, tmp_reg, one_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, OP_STORE_FIELD, tmp_reg, is_u8_var, var_offset,
                   parser->previous.line);
      }
      return;
    }

    error_at(parser, &parser->previous, "Undefined variable or packet field");
    return;
  }

  if (match(parser, TOK_LPAREN)) {
    parse_expression(parser, target_reg);
    consume(parser, TOK_RPAREN, "Expected ')' after expression");
    return;
  }

  if (match(parser, TOK_NOT)) {
    parse_primary(parser, target_reg);
    emit_instr(parser->prog, OP_NOT, target_reg, 0, 0, parser->previous.line);
    return;
  }

  if (match(parser, TOK_MINUS)) {
    int line = parser->previous.line;
    uint8_t rhs_reg = (target_reg + 1) % 8;
    emit_instr(parser->prog, OP_LOAD_IMM, target_reg, 0, 0, line);
    parse_primary(parser, rhs_reg);
    emit_instr(parser->prog, OP_SUB, target_reg, rhs_reg, 0, line);
    return;
  }

  if (match(parser, TOK_TILDE)) {
    int line = parser->previous.line;
    uint8_t mask_reg = (target_reg + 1) % 8;
    parse_primary(parser, target_reg);
    emit_instr(parser->prog, OP_LOAD_IMM, mask_reg, 0, 0xFFFFu, line);
    emit_instr(parser->prog, OP_XOR, target_reg, mask_reg, 0, line);
    return;
  }

  error_at(parser, &parser->current, "Expected primary expression");
}

static void parse_multiplicative(CxCParser *parser, uint8_t target_reg) {
  parse_primary(parser, target_reg);
  while (check(parser, TOK_STAR) || check(parser, TOK_SLASH) ||
         check(parser, TOK_PERCENT)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_primary(parser, rhs_reg);
    if (op == TOK_STAR)
      emit_instr(parser->prog, OP_MUL, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_SLASH)
      emit_instr(parser->prog, OP_DIV, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_PERCENT)
      emit_instr(parser->prog, OP_MOD, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_additive(CxCParser *parser, uint8_t target_reg) {
  parse_multiplicative(parser, target_reg);
  while (check(parser, TOK_PLUS) || check(parser, TOK_MINUS)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_multiplicative(parser, rhs_reg);
    if (op == TOK_PLUS)
      emit_instr(parser->prog, OP_ADD, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_MINUS)
      emit_instr(parser->prog, OP_SUB, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_shift(CxCParser *parser, uint8_t target_reg) {
  parse_additive(parser, target_reg);
  while (check(parser, TOK_LSHIFT) || check(parser, TOK_RSHIFT)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_additive(parser, rhs_reg);
    if (op == TOK_LSHIFT)
      emit_instr(parser->prog, OP_SHL, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_RSHIFT)
      emit_instr(parser->prog, OP_SHR, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_relational(CxCParser *parser, uint8_t target_reg) {
  parse_shift(parser, target_reg);
  while (check(parser, TOK_LT) || check(parser, TOK_LE) ||
         check(parser, TOK_GT) || check(parser, TOK_GE)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    bool lhs_signed = parser->last_expr_signed;
    parser->last_expr_signed = false;
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_shift(parser, rhs_reg);
    bool is_signed = lhs_signed || parser->last_expr_signed;
    if (op == TOK_LT) {
      emit_instr(parser->prog, is_signed ? OP_CMP_LTS : OP_CMP_LT, target_reg,
                 rhs_reg, 0, parser->previous.line);
    } else if (op == TOK_LE) {
      emit_instr(parser->prog, is_signed ? OP_CMP_LES : OP_CMP_LE, target_reg,
                 rhs_reg, 0, parser->previous.line);
    } else if (op == TOK_GT) {
      if (is_signed) {
        emit_instr(parser->prog, OP_CMP_LES, target_reg, rhs_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, OP_NOT, target_reg, target_reg, 0,
                   parser->previous.line);
      } else {
        emit_instr(parser->prog, OP_CMP_GT, target_reg, rhs_reg, 0,
                   parser->previous.line);
      }
    } else if (op == TOK_GE) {
      if (is_signed) {
        emit_instr(parser->prog, OP_CMP_LTS, target_reg, rhs_reg, 0,
                   parser->previous.line);
        emit_instr(parser->prog, OP_NOT, target_reg, target_reg, 0,
                   parser->previous.line);
      } else {
        emit_instr(parser->prog, OP_CMP_GE, target_reg, rhs_reg, 0,
                   parser->previous.line);
      }
    }
    parser->last_expr_signed = false;
  }
}

static void parse_equality(CxCParser *parser, uint8_t target_reg) {
  parse_relational(parser, target_reg);
  while (check(parser, TOK_EQ) || check(parser, TOK_NE)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_relational(parser, rhs_reg);
    if (op == TOK_EQ)
      emit_instr(parser->prog, OP_CMP_EQ, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_NE)
      emit_instr(parser->prog, OP_CMP_NE, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_bitwise(CxCParser *parser, uint8_t target_reg) {
  parse_equality(parser, target_reg);
  while (check(parser, TOK_AMP) || check(parser, TOK_PIPE) ||
         check(parser, TOK_CARET)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_equality(parser, rhs_reg);
    if (op == TOK_AMP)
      emit_instr(parser->prog, OP_AND, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_PIPE)
      emit_instr(parser->prog, OP_OR, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_CARET)
      emit_instr(parser->prog, OP_XOR, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_logical(CxCParser *parser, uint8_t target_reg) {
  parse_bitwise(parser, target_reg);
  while (check(parser, TOK_AND) || check(parser, TOK_OR)) {
    CxCTokenType op = parser->current.type;
    advance(parser);
    uint8_t rhs_reg = (target_reg + 1) % 8;
    parse_bitwise(parser, rhs_reg);
    if (op == TOK_AND)
      emit_instr(parser->prog, OP_AND, target_reg, rhs_reg, 0,
                 parser->previous.line);
    if (op == TOK_OR)
      emit_instr(parser->prog, OP_OR, target_reg, rhs_reg, 0,
                 parser->previous.line);
  }
}

static void parse_expression(CxCParser *parser, uint8_t target_reg) {
  parse_logical(parser, target_reg);
}

/* Statement Parsing & Control Structures */

static void parse_if_statement(CxCParser *parser) {
  advance(parser); /* consume 'if' */
  uint8_t cond_reg = 0;
  parse_expression(parser, cond_reg);

  consume(parser, TOK_LBRACE, "Expected '{' after if condition");
  int jump_jz_ip =
      emit_instr(parser->prog, OP_JZ, cond_reg, 0, 0, parser->previous.line);

  parse_block(parser);

  if (match(parser, TOK_ELSE)) {
    int jump_jmp_ip =
        emit_instr(parser->prog, OP_JMP, 0, 0, 0, parser->previous.line);
    if (jump_jz_ip >= 0)
      parser->prog->code[jump_jz_ip].imm_or_offset =
          (uint16_t)parser->prog->code_len;

    consume(parser, TOK_LBRACE, "Expected '{' after else");
    parse_block(parser);
    if (jump_jmp_ip >= 0)
      parser->prog->code[jump_jmp_ip].imm_or_offset =
          (uint16_t)parser->prog->code_len;
  } else {
    if (jump_jz_ip >= 0)
      parser->prog->code[jump_jz_ip].imm_or_offset =
          (uint16_t)parser->prog->code_len;
  }
}

static void parse_while_statement(CxCParser *parser) {
  advance(parser); /* consume 'while' */
  int loop_start_ip = parser->prog->code_len;

  bool has_paren = match(parser, TOK_LPAREN);
  uint8_t cond_reg = 0;
  parse_expression(parser, cond_reg);
  if (has_paren)
    consume(parser, TOK_RPAREN, "Expected ')' after while condition");

  consume(parser, TOK_LBRACE, "Expected '{' after while condition");
  int jump_jz_ip =
      emit_instr(parser->prog, OP_JZ, cond_reg, 0, 0, parser->previous.line);

  if (parser->loop_depth < CXC_MAX_LOOP_DEPTH) {
    parser->loops[parser->loop_depth].break_count = 0;
    parser->loop_depth++;
  }

  parse_block(parser);
  emit_instr(parser->prog, OP_JMP, 0, 0, (uint16_t)loop_start_ip,
             parser->previous.line);

  /* Back-patch JZ */
  if (jump_jz_ip >= 0)
    parser->prog->code[jump_jz_ip].imm_or_offset =
        (uint16_t)parser->prog->code_len;

  /* Back-patch breaks */
  if (parser->loop_depth > 0) {
    parser->loop_depth--;
    CxCLoopContext *ctx = &parser->loops[parser->loop_depth];
    for (int b = 0; b < ctx->break_count; b++) {
      parser->prog->code[ctx->break_ips[b]].imm_or_offset =
          (uint16_t)parser->prog->code_len;
    }
  }
}

static void parse_do_while_statement(CxCParser *parser) {
  advance(parser); /* consume 'do' */
  consume(parser, TOK_LBRACE, "Expected '{' after 'do'");

  int loop_start_ip = parser->prog->code_len;

  if (parser->loop_depth < CXC_MAX_LOOP_DEPTH) {
    parser->loops[parser->loop_depth].break_count = 0;
    parser->loop_depth++;
  }

  parse_block(parser);

  consume(parser, TOK_WHILE, "Expected 'while' after 'do' block");
  consume(parser, TOK_LPAREN, "Expected '(' after 'while'");
  uint8_t cond_reg = 0;
  parse_expression(parser, cond_reg);
  consume(parser, TOK_RPAREN, "Expected ')' after condition");

  emit_instr(parser->prog, OP_JNZ, cond_reg, 0, (uint16_t)loop_start_ip,
             parser->previous.line);
  match(parser, TOK_SEMICOLON);

  /* Back-patch breaks */
  if (parser->loop_depth > 0) {
    parser->loop_depth--;
    CxCLoopContext *ctx = &parser->loops[parser->loop_depth];
    for (int b = 0; b < ctx->break_count; b++) {
      parser->prog->code[ctx->break_ips[b]].imm_or_offset =
          (uint16_t)parser->prog->code_len;
    }
  }
}

static void parse_for_statement(CxCParser *parser) {
  advance(parser); /* consume 'for' */
  consume(parser, TOK_LPAREN, "Expected '(' after 'for'");

  /* 1. Init */
  if (!check(parser, TOK_SEMICOLON)) {
    parse_statement(parser);
  } else {
    advance(parser); /* consume ';' */
  }

  /* 2. Condition */
  int cond_ip = parser->prog->code_len;
  int jump_exit_ip = -1;
  uint8_t cond_reg = 0;
  if (!check(parser, TOK_SEMICOLON)) {
    parse_expression(parser, cond_reg);
    jump_exit_ip =
        emit_instr(parser->prog, OP_JZ, cond_reg, 0, 0, parser->previous.line);
  }
  consume(parser, TOK_SEMICOLON, "Expected ';' after for condition");

  /* 3. Post-step setup */
  int jump_body_ip =
      emit_instr(parser->prog, OP_JMP, 0, 0, 0, parser->previous.line);
  int post_ip = parser->prog->code_len;
  if (!check(parser, TOK_RPAREN)) {
    parse_statement(parser);
  }
  consume(parser, TOK_RPAREN, "Expected ')' after for post-step");
  emit_instr(parser->prog, OP_JMP, 0, 0, (uint16_t)cond_ip,
             parser->previous.line);

  /* 4. Body */
  int body_ip = parser->prog->code_len;
  parser->prog->code[jump_body_ip].imm_or_offset = (uint16_t)body_ip;

  consume(parser, TOK_LBRACE, "Expected '{' for loop body");

  if (parser->loop_depth < CXC_MAX_LOOP_DEPTH) {
    parser->loops[parser->loop_depth].break_count = 0;
    parser->loop_depth++;
  }

  parse_block(parser);
  emit_instr(parser->prog, OP_JMP, 0, 0, (uint16_t)post_ip,
             parser->previous.line);

  /* 5. Exit backpatch */
  if (jump_exit_ip >= 0) {
    parser->prog->code[jump_exit_ip].imm_or_offset =
        (uint16_t)parser->prog->code_len;
  }

  /* Back-patch breaks */
  if (parser->loop_depth > 0) {
    parser->loop_depth--;
    CxCLoopContext *ctx = &parser->loops[parser->loop_depth];
    for (int b = 0; b < ctx->break_count; b++) {
      parser->prog->code[ctx->break_ips[b]].imm_or_offset =
          (uint16_t)parser->prog->code_len;
    }
  }
}

static void parse_repeat_statement(CxCParser *parser) {
  advance(parser); /* consume 'repeat' */
  bool has_paren = match(parser, TOK_LPAREN);
  uint8_t count_reg = 7;
  parse_expression(parser, count_reg);
  if (has_paren)
    consume(parser, TOK_RPAREN, "Expected ')' after repeat count");

  int loop_start_ip = parser->prog->code_len;
  int jump_exit_ip =
      emit_instr(parser->prog, OP_JZ, count_reg, 0, 0, parser->previous.line);

  consume(parser, TOK_LBRACE, "Expected '{' for repeat body");
  parse_block(parser);

  /* Decrement loop counter */
  emit_instr(parser->prog, OP_LOAD_IMM, 6, 0, 1, parser->previous.line);
  emit_instr(parser->prog, OP_SUB, count_reg, 6, 0, parser->previous.line);
  emit_instr(parser->prog, OP_JMP, 0, 0, (uint16_t)loop_start_ip,
             parser->previous.line);

  parser->prog->code[jump_exit_ip].imm_or_offset =
      (uint16_t)parser->prog->code_len;
}

static void parse_return_statement(CxCParser *parser) {
  advance(parser); /* consume 'return' */
  if (!check(parser, TOK_SEMICOLON) && !check(parser, TOK_RBRACE)) {
    uint8_t ret_reg = 0;
    parse_expression(parser, ret_reg);
    emit_instr(parser->prog, OP_RET, ret_reg, 0, 0, parser->previous.line);
  } else {
    emit_instr(parser->prog, OP_RET, 0, 0, 0, parser->previous.line);
  }
  match(parser, TOK_SEMICOLON);
}

static void parse_assignment(CxCParser *parser, bool decl_u8, bool is_signed,
                             bool is_explicit_decl) {
  char target_name[32];
  strncpy(target_name, parser->previous.str_val, sizeof(target_name) - 1);
  target_name[sizeof(target_name) - 1] = '\0';
  int line = parser->previous.line;

  /* 1. Hardware CPU Register Assignment / Increment (_A, _X, _Y, _SP, _AX, _XA,
   * _AY, _YA, _XY, _YX) */
  int cpu_reg = cxc_resolve_cpu_reg(target_name);
  if (cpu_reg >= 0) {
    if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
      bool is_inc = (parser->previous.type == TOK_INC);
      emit_instr(parser->prog, OP_SET_CPUREG, CXC_CPUREG_INC, (uint8_t)cpu_reg,
                 is_inc ? 1u : 0xFFFFu, line);
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (match(parser, TOK_SWAP)) {
      /* CPU register swap: _A <=> _X or _A <=> var */
      if (check(parser, TOK_IDENT)) {
        int rhs_cpu_reg = cxc_resolve_cpu_reg(parser->current.str_val);
        if (rhs_cpu_reg >= 0) {
          advance(parser);
          emit_instr(parser->prog, OP_SWAP, (uint8_t)(0x80 | cpu_reg),
                     (uint8_t)(0x80 | rhs_cpu_reg), 0, line);
          match(parser, TOK_SEMICOLON);
          return;
        }
        char rhs_name[32];
        strncpy(rhs_name, parser->current.str_val, sizeof(rhs_name) - 1);
        rhs_name[sizeof(rhs_name) - 1] = '\0';
        advance(parser);

        CxCPacketField *rf = NULL;
        uint16_t rhs_offset =
            resolve_or_create_var_offset(parser, rhs_name, false, false, &rf);
        bool rhs_u8 = (rf && rf->elem_size == 1);
        if (match(parser, TOK_DOT)) {
          consume(parser, TOK_IDENT, "Expected member name after '.'");
          char m_name[32];
          strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
          m_name[sizeof(m_name) - 1] = '\0';
          const CxCPacketType *pt = rf ? cxc_program_find_packet_type(
                                             parser->prog, rf->packet_type_name)
                                       : NULL;
          int m_offset = 0;
          uint8_t m_sz = 1;
          resolve_packet_member(pt, m_name, &m_offset, &m_sz);
          rhs_offset += (uint16_t)m_offset;
          rhs_u8 = (m_sz == 1);
        }
        emit_instr(parser->prog, OP_SWAP, (uint8_t)(0x80 | cpu_reg),
                   rhs_u8 ? 1 : 0, rhs_offset, line);
        match(parser, TOK_SEMICOLON);
        return;
      }
    }

    if (!is_assign_op(parser->current.type)) {
      error_at(parser, &parser->current,
               "Expected assignment or '++'/'--' after CPU register");
      return;
    }

    CxCTokenType assign_op = parser->current.type;
    advance(parser);

    if (assign_op == TOK_ASSIGN) {
      if (match(parser, TOK_STRING)) {
        if (cpu_reg <= CPU_REG_SP) {
          emit_instr(parser->prog, OP_SET_CPUREG, CXC_ADDR_IMM,
                     (uint8_t)cpu_reg, (uint8_t)parser->previous.str_val[0],
                     line);
        } else {
          int str_idx = cxc_add_string(parser->prog, parser->previous.str_val);
          emit_instr(parser->prog, OP_LOAD_STR, 0, 0, (uint16_t)str_idx, line);
          emit_instr(parser->prog, OP_SET_CPUREG, 0, (uint8_t)cpu_reg, 0, line);
        }
        match(parser, TOK_SEMICOLON);
        return;
      }

      int start_ip = parser->prog->code_len;
      uint8_t val_reg = 0;
      parse_expression(parser, val_reg);

      if (parser->prog->code_len == start_ip + 1) {
        CxCInstr *last = &parser->prog->code[start_ip];
        if (last->opcode == OP_LOAD_IMM) {
          last->opcode = OP_SET_CPUREG;
          last->r_dst = CXC_ADDR_IMM;
          last->r_src = (uint8_t)cpu_reg;
          match(parser, TOK_SEMICOLON);
          return;
        } else if (last->opcode == OP_GET_CPUREG) {
          last->opcode = OP_SET_CPUREG;
          last->r_dst = (uint8_t)(CXC_CPUREG_XFER | last->r_src);
          last->r_src = (uint8_t)cpu_reg;
          match(parser, TOK_SEMICOLON);
          return;
        } else if (last->opcode == OP_PEEK_U8 && cpu_reg == CPU_REG_A) {
          last->r_dst = (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A);
          match(parser, TOK_SEMICOLON);
          return;
        }
      } else if (parser->prog->code_len == start_ip + 2 &&
                 cpu_reg == CPU_REG_A) {
        if (parser->prog->code[start_ip].opcode == OP_LOAD_FIELD &&
            parser->prog->code[start_ip + 1].opcode == OP_PEEK_U8) {
          parser->prog->code[start_ip + 1].r_dst =
              (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A);
          match(parser, TOK_SEMICOLON);
          return;
        }
      }

      emit_instr(parser->prog, OP_SET_CPUREG, val_reg, (uint8_t)cpu_reg, 0,
                 line);
    } else {
      CxCOpcode ir_op = assign_op_to_ir(assign_op);
      uint8_t val_reg = 0;
      parse_expression(parser, val_reg);
      emit_instr(parser->prog, OP_GET_CPUREG, 4, (uint8_t)cpu_reg, 0, line);
      emit_instr(parser->prog, ir_op, 4, val_reg, 0, line);
      emit_instr(parser->prog, OP_SET_CPUREG, 4, (uint8_t)cpu_reg, 0, line);
    }
    match(parser, TOK_SEMICOLON);
    return;
  }

  /* 2. Variable / Array Declaration or Assignment */
  int is_array = 0;
  uint8_t idx_reg = 5;
  if (match(parser, TOK_LBRACKET)) {
    int start_ip = parser->prog->code_len;
    if (is_explicit_decl && match(parser, TOK_INT)) {
      int arr_len = (int)parser->previous.int_val;
      if (match(parser, TOK_RBRACKET) && check(parser, TOK_SEMICOLON)) {
        cxc_packet_add_array(
            &parser->prog->packet, target_name, -1, arr_len,
            decl_u8 ? (is_signed ? FIELD_TYPE_I8 : FIELD_TYPE_U8_LOW)
                    : (is_signed ? FIELD_TYPE_I16 : FIELD_TYPE_U16));
        CxCPacketField *af =
            cxc_packet_find_field(&parser->prog->packet, target_name);
        if (af) {
          af->is_signed = is_signed;
          int sidx = cxc_symbols_add(&parser->prog->symbols, target_name,
                                     SYM_FIELD, af->offset);
          if (sidx >= 0)
            parser->prog->symbols.symbols[sidx].is_signed = is_signed;
        }
        match(parser, TOK_SEMICOLON);
        return;
      }
      emit_instr(parser->prog, OP_LOAD_IMM, idx_reg, 0, (uint16_t)arr_len,
                 line);
    }
    if (parser->prog->code_len == start_ip) {
      parse_expression(parser, idx_reg);
    }
    is_array = 1;
    consume(parser, TOK_RBRACKET, "Expected ']' after array index");
  }

  CxCPacketField *f = NULL;
  uint16_t offset =
      resolve_or_create_var_offset(parser, target_name, decl_u8, is_signed, &f);
  bool is_u8_elem = (f && f->elem_size == 1);
  uint8_t u8_flag = is_u8_elem ? 1 : 0;

  if (is_array && match(parser, TOK_DOT)) {
    consume(parser, TOK_IDENT, "Expected member name after '.'");
    char m_name[32];
    strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
    m_name[sizeof(m_name) - 1] = '\0';

    CxCPacketField *af =
        cxc_packet_find_field(&parser->prog->packet, target_name);
    const CxCPacketType *pt =
        af ? cxc_program_find_packet_type(parser->prog, af->packet_type_name)
           : NULL;
    int m_offset = 0;
    uint8_t m_sz = 1;
    resolve_packet_member(pt, m_name, &m_offset, &m_sz);
    uint16_t stride =
        (af && af->stride > 0) ? af->stride : (pt ? pt->stride : 1);
    if (stride > 1) {
      uint8_t stride_reg = (idx_reg + 1) % 8;
      emit_instr(parser->prog, OP_LOAD_IMM, stride_reg, 0, stride, line);
      emit_instr(parser->prog, OP_MUL, idx_reg, stride_reg, 0, line);
    }
    if (m_offset > 0) {
      uint8_t off_reg = (idx_reg + 1) % 8;
      emit_instr(parser->prog, OP_LOAD_IMM, off_reg, 0, (uint16_t)m_offset,
                 line);
      emit_instr(parser->prog, OP_ADD, idx_reg, off_reg, 0, line);
    }
    is_u8_elem = (m_sz == 1);
  } else if (!is_array && match(parser, TOK_DOT)) {
    consume(parser, TOK_IDENT, "Expected member name after '.'");
    char m_name[32];
    strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
    m_name[sizeof(m_name) - 1] = '\0';
    CxCPacketField *af =
        cxc_packet_find_field(&parser->prog->packet, target_name);
    const CxCPacketType *pt =
        af ? cxc_program_find_packet_type(parser->prog, af->packet_type_name)
           : NULL;
    int m_offset = 0;
    uint8_t m_sz = 1;
    resolve_packet_member(pt, m_name, &m_offset, &m_sz);
    offset += (uint16_t)m_offset;
    is_u8_elem = (m_sz == 1);
    u8_flag = is_u8_elem ? 1 : 0;
  } else if (is_array && match(parser, TOK_LPAREN)) {
    uint8_t call_flags = parse_call_args(parser);
    emit_instr(parser->prog, is_u8_elem ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM, 0,
               idx_reg, offset, line);
    emit_instr(parser->prog, OP_CALL_IND, 0, call_flags, 0, line);
    match(parser, TOK_SEMICOLON);
    return;
  }

  if (match(parser, TOK_SWAP)) {
    /* Swap operator: var <=> ... */
    if (check(parser, TOK_IDENT)) {
      int rhs_cpu_reg = cxc_resolve_cpu_reg(parser->current.str_val);
      if (rhs_cpu_reg >= 0) {
        advance(parser);
        emit_instr(parser->prog, OP_SWAP, (uint8_t)(0x80 | rhs_cpu_reg),
                   u8_flag, offset, line);
        match(parser, TOK_SEMICOLON);
        return;
      }
      char rhs_name[32];
      strncpy(rhs_name, parser->current.str_val, sizeof(rhs_name) - 1);
      rhs_name[sizeof(rhs_name) - 1] = '\0';
      advance(parser);

      CxCPacketField *rf = NULL;
      uint16_t rhs_offset =
          resolve_or_create_var_offset(parser, rhs_name, false, false, &rf);
      bool rhs_u8 = (rf && rf->elem_size == 1);
      if (match(parser, TOK_DOT)) {
        consume(parser, TOK_IDENT, "Expected member name after '.'");
        char m_name[32];
        strncpy(m_name, parser->previous.str_val, sizeof(m_name) - 1);
        m_name[sizeof(m_name) - 1] = '\0';
        const CxCPacketType *pt = rf ? cxc_program_find_packet_type(
                                           parser->prog, rf->packet_type_name)
                                     : NULL;
        int m_offset = 0;
        uint8_t m_sz = 1;
        resolve_packet_member(pt, m_name, &m_offset, &m_sz);
        rhs_offset += (uint16_t)m_offset;
        rhs_u8 = (m_sz == 1);
      }
      uint8_t swap_u8 = (u8_flag || rhs_u8) ? 1 : 0;
      emit_instr(parser->prog, OP_SWAP, swap_u8, (uint8_t)(offset & 0xFF),
                 rhs_offset, line);
      match(parser, TOK_SEMICOLON);
      return;
    }
  }

  /* Standalone declaration: b:var1; or w:var2; */
  if (is_explicit_decl && check(parser, TOK_SEMICOLON)) {
    match(parser, TOK_SEMICOLON);
    return;
  }

  /* Postfix ++ / -- statement */
  if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
    bool is_inc = (parser->previous.type == TOK_INC);
    if (is_array) {
      emit_instr(parser->prog, is_u8_elem ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM, 4,
                 idx_reg, offset, line);
      emit_instr(parser->prog, OP_LOAD_IMM, 3, 0, 1, line);
      emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, 4, 3, 0, line);
      emit_instr(parser->prog, is_u8_elem ? OP_STORE_ELEM_U8 : OP_STORE_ELEM, 4,
                 idx_reg, offset, line);
    } else {
      emit_instr(parser->prog, OP_LOAD_FIELD, 4, u8_flag, offset, line);
      emit_instr(parser->prog, OP_LOAD_IMM, 3, 0, 1, line);
      emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, 4, 3, 0, line);
      emit_instr(parser->prog, OP_STORE_FIELD, 4, u8_flag, offset, line);
    }
    match(parser, TOK_SEMICOLON);
    return;
  }

  if (!is_assign_op(parser->current.type)) {
    error_at(parser, &parser->current,
             "Expected assignment or compound assignment operator");
    return;
  }

  CxCTokenType assign_op = parser->current.type;
  advance(parser);

  uint8_t val_reg = 0;
  parse_expression(parser, val_reg);

  if (is_array) {
    if (assign_op == TOK_ASSIGN) {
      emit_instr(parser->prog, is_u8_elem ? OP_STORE_ELEM_U8 : OP_STORE_ELEM,
                 val_reg, idx_reg, offset, parser->previous.line);
    } else {
      CxCOpcode ir_op = assign_op_to_ir(assign_op);
      emit_instr(parser->prog, is_u8_elem ? OP_LOAD_ELEM_U8 : OP_LOAD_ELEM, 4,
                 idx_reg, offset, parser->previous.line);
      emit_instr(parser->prog, ir_op, 4, val_reg, 0, parser->previous.line);
      emit_instr(parser->prog, is_u8_elem ? OP_STORE_ELEM_U8 : OP_STORE_ELEM, 4,
                 idx_reg, offset, parser->previous.line);
    }
  } else {
    if (assign_op == TOK_ASSIGN) {
      emit_instr(parser->prog, OP_STORE_FIELD, val_reg, u8_flag, offset,
                 parser->previous.line);
    } else {
      CxCOpcode ir_op = assign_op_to_ir(assign_op);
      emit_instr(parser->prog, OP_LOAD_FIELD, 4, u8_flag, offset,
                 parser->previous.line);
      emit_instr(parser->prog, ir_op, 4, val_reg, 0, parser->previous.line);
      emit_instr(parser->prog, OP_STORE_FIELD, 4, u8_flag, offset,
                 parser->previous.line);
    }
  }

  match(parser, TOK_SEMICOLON);
}

static void parse_statement(CxCParser *parser) {
  if (check(parser, TOK_AT)) {
    parse_at_directive(parser);
    return;
  }
  if (check(parser, TOK_IDENT) &&
      strcmp(parser->current.str_val, "table") == 0) {
    parse_table_decl(parser);
    return;
  }
  if (check(parser, TOK_PACKET)) {
    parse_packet_def(parser);
    return;
  }
  if (check(parser, TOK_IMPORT)) {
    parse_import(parser);
    return;
  }
  if (check(parser, TOK_IF)) {
    parse_if_statement(parser);
    return;
  }
  if (check(parser, TOK_WHILE)) {
    parse_while_statement(parser);
    return;
  }
  if (check(parser, TOK_DO)) {
    parse_do_while_statement(parser);
    return;
  }
  if (check(parser, TOK_FOR)) {
    parse_for_statement(parser);
    return;
  }
  if (check(parser, TOK_REPEAT)) {
    parse_repeat_statement(parser);
    return;
  }
  if (check(parser, TOK_RETURN)) {
    parse_return_statement(parser);
    return;
  }
  if (match(parser, TOK_BREAK)) {
    if (parser->loop_depth <= 0) {
      error_at(parser, &parser->previous, "'break' outside of loop");
      return;
    }
    int jmp_ip =
        emit_instr(parser->prog, OP_JMP, 0, 0, 0, parser->previous.line);
    CxCLoopContext *ctx = &parser->loops[parser->loop_depth - 1];
    if (ctx->break_count < CXC_MAX_BREAKS) {
      ctx->break_ips[ctx->break_count++] = jmp_ip;
    }
    match(parser, TOK_SEMICOLON);
    return;
  }
  if (match(parser, TOK_YIELD)) {
    emit_instr(parser->prog, OP_YIELD, 0, 0, 0, parser->previous.line);
    match(parser, TOK_SEMICOLON);
    return;
  }
  if (match(parser, TOK_HALT)) {
    emit_instr(parser->prog, OP_HALT, 0, 0, 0, parser->previous.line);
    match(parser, TOK_SEMICOLON);
    return;
  }
  /* Prefix ++ / -- statement */
  if (check(parser, TOK_INC) || check(parser, TOK_DEC)) {
    parse_primary(parser, 0);
    match(parser, TOK_SEMICOLON);
    return;
  }
  /* Direct memory store / modify statement: *b:0xC700 = 0x01; *w:dst_ptr =
   * *w:src_ptr; */
  if (check(parser, TOK_STAR) || check(parser, TOK_LPAREN)) {
    bool had_paren = match(parser, TOK_LPAREN);
    if (!match(parser, TOK_STAR)) {
      error_at(parser, &parser->current,
               "Expected '*' inside parenthesized lvalue");
      return;
    }
    int line = parser->previous.line;
    bool ptr_signed = false;
    bool is_u8 = parse_ptr_size_qualifier(parser, &ptr_signed);
    CxCOpcode peek_op = is_u8 ? OP_PEEK_U8 : OP_PEEK_U16;
    CxCOpcode poke_op = is_u8 ? OP_POKE_U8 : OP_POKE_U16;
    uint8_t addr_reg = CXC_ADDR_IMM;
    uint16_t imm_addr = 0;

    if (match(parser, TOK_INT)) {
      imm_addr = (uint16_t)parser->previous.int_val;
    } else if (!had_paren && check(parser, TOK_IDENT) &&
               !cxc_packet_find_field(&parser->prog->packet,
                                      parser->current.str_val)) {
      /* Standalone or initial size-qualified declaration: *b:var1; *w:var2;
       * *b:var1 = 5; */
      advance(parser);
      parse_assignment(parser, is_u8, ptr_signed, true);
      return;
    } else {
      addr_reg = 5;
      parse_primary(parser, addr_reg);
    }

    if (had_paren) {
      consume(parser, TOK_RPAREN, "Expected ')' after pointer dereference");
    }

    if (match(parser, TOK_INC) || match(parser, TOK_DEC)) {
      bool is_inc = (parser->previous.type == TOK_INC);
      emit_instr(parser->prog, peek_op, 4, addr_reg, imm_addr, line);
      emit_instr(parser->prog, OP_LOAD_IMM, 3, 0, 1, line);
      emit_instr(parser->prog, is_inc ? OP_ADD : OP_SUB, 4, 3, 0, line);
      emit_instr(parser->prog, poke_op, 4, addr_reg, imm_addr, line);
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (match(parser, TOK_SWAP)) {
      emit_instr(parser->prog, peek_op, 4, addr_reg, imm_addr, line);
      if (check(parser, TOK_STAR) || check(parser, TOK_LPAREN)) {
        bool had_rhs_paren = match(parser, TOK_LPAREN);
        consume(parser, TOK_STAR, "Expected '*' in rhs pointer dereference");
        bool rhs_u8 = parse_ptr_size_qualifier(parser, NULL);
        uint8_t rhs_addr_reg = CXC_ADDR_IMM;
        uint16_t rhs_imm_addr = 0;
        if (match(parser, TOK_INT)) {
          rhs_imm_addr = (uint16_t)parser->previous.int_val;
        } else {
          rhs_addr_reg = 3;
          parse_primary(parser, rhs_addr_reg);
        }
        if (had_rhs_paren)
          consume(parser, TOK_RPAREN, "Expected ')'");
        CxCOpcode rhs_peek = rhs_u8 ? OP_PEEK_U8 : OP_PEEK_U16;
        CxCOpcode rhs_poke = rhs_u8 ? OP_POKE_U8 : OP_POKE_U16;
        emit_instr(parser->prog, rhs_peek, 2, rhs_addr_reg, rhs_imm_addr, line);
        emit_instr(parser->prog, poke_op, 2, addr_reg, imm_addr, line);
        emit_instr(parser->prog, rhs_poke, 4, rhs_addr_reg, rhs_imm_addr, line);
      } else if (check(parser, TOK_IDENT)) {
        int rhs_cpu_reg = cxc_resolve_cpu_reg(parser->current.str_val);
        if (rhs_cpu_reg >= 0) {
          advance(parser);
          emit_instr(parser->prog, OP_GET_CPUREG, 3, (uint8_t)rhs_cpu_reg, 0,
                     line);
          emit_instr(parser->prog, poke_op, 3, addr_reg, imm_addr, line);
          emit_instr(parser->prog, OP_SET_CPUREG, 4, (uint8_t)rhs_cpu_reg, 0,
                     line);
        } else {
          char rhs_name[32];
          strncpy(rhs_name, parser->current.str_val, sizeof(rhs_name) - 1);
          rhs_name[sizeof(rhs_name) - 1] = '\0';
          advance(parser);
          CxCPacketField *rf = NULL;
          uint16_t rhs_offset =
              resolve_or_create_var_offset(parser, rhs_name, is_u8, false, &rf);
          bool rf_u8 = (rf && rf->elem_size == 1);
          emit_instr(parser->prog, OP_LOAD_FIELD, 3, rf_u8 ? 1 : 0, rhs_offset,
                     line);
          emit_instr(parser->prog, poke_op, 3, addr_reg, imm_addr, line);
          emit_instr(parser->prog, OP_STORE_FIELD, 4, rf_u8 ? 1 : 0, rhs_offset,
                     line);
        }
      }
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (is_assign_op(parser->current.type)) {
      CxCTokenType assign_op = parser->current.type;
      advance(parser);
      int start_ip = parser->prog->code_len;
      uint8_t val_reg = 0;
      parse_expression(parser, val_reg);
      if (assign_op == TOK_ASSIGN) {
        if (is_u8 && addr_reg == CXC_ADDR_IMM &&
            parser->prog->code_len == start_ip + 1 &&
            parser->prog->code[start_ip].opcode == OP_GET_CPUREG &&
            parser->prog->code[start_ip].r_src == CPU_REG_A) {
          parser->prog->code[start_ip].opcode = OP_POKE_U8;
          parser->prog->code[start_ip].r_dst =
              (uint8_t)(CXC_CPUREG_XFER | CPU_REG_A);
          parser->prog->code[start_ip].r_src = CXC_ADDR_IMM;
          parser->prog->code[start_ip].imm_or_offset = imm_addr;
        } else {
          emit_instr(parser->prog, poke_op, val_reg, addr_reg, imm_addr,
                     parser->previous.line);
        }
      } else {
        CxCOpcode ir_op = assign_op_to_ir(assign_op);
        emit_instr(parser->prog, peek_op, 4, addr_reg, imm_addr,
                   parser->previous.line);
        emit_instr(parser->prog, ir_op, 4, val_reg, 0, parser->previous.line);
        emit_instr(parser->prog, poke_op, 4, addr_reg, imm_addr,
                   parser->previous.line);
      }
      match(parser, TOK_SEMICOLON);
      return;
    }

    error_at(parser, &parser->current,
             "Expected assignment or '++'/'--' after pointer dereference");
    return;
  }
  if (match(parser, TOK_IDENT)) {
    char name[32];
    strncpy(name, parser->previous.str_val, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';

    /* Size-prefixed variable declaration: b:var1; w:var2; sb:var3; sw:var4; */
    if ((strcmp(name, "b") == 0 || strcmp(name, "w") == 0 ||
         strcmp(name, "sb") == 0 || strcmp(name, "sw") == 0 ||
         strcmp(name, "d") == 0) &&
        match(parser, TOK_COLON)) {
      bool decl_u8 = (strcmp(name, "b") == 0 || strcmp(name, "sb") == 0);
      bool is_signed = (strcmp(name, "sb") == 0 || strcmp(name, "sw") == 0);
      consume(parser, TOK_IDENT,
              "Expected variable name after size qualifier ('b:', 'w:', 'sb:', "
              "'sw:')");
      parse_assignment(parser, decl_u8, is_signed, true);
      return;
    }

    /* Check for function calls (built-ins, internal, sys, or scoped calls) */
    if (parse_func_call_tail(parser, name, 0)) {
      match(parser, TOK_SEMICOLON);
      return;
    }

    if (is_assign_op(parser->current.type) || check(parser, TOK_INC) ||
        check(parser, TOK_DEC) || check(parser, TOK_LBRACKET) ||
        check(parser, TOK_SWAP) || check(parser, TOK_DOT)) {
      parse_assignment(parser, false, false, false);
      return;
    }
  }

  error_at(parser, &parser->current, "Expected statement");
  advance(parser);
}

static void parse_block(CxCParser *parser) {
  while (!check(parser, TOK_RBRACE) && !check(parser, TOK_EOF)) {
    parse_statement(parser);
  }
  consume(parser, TOK_RBRACE, "Expected '}' after block");
}

static void parse_packet_def(CxCParser *parser) {
  advance(parser); /* consume 'packet' */
  consume(parser, TOK_IDENT, "Expected packet name or type");
  char pkt_name[32];
  strncpy(pkt_name, parser->previous.str_val, sizeof(pkt_name) - 1);
  pkt_name[sizeof(pkt_name) - 1] = '\0';

  if (!check(parser, TOK_LBRACE)) {
    /* Packet instance: packet TypeName varName[N]; or packet TypeName varName;
     */
    parse_packet_instance(parser, pkt_name);
    return;
  }

  CxCPacketType *pt = cxc_program_add_packet_type(parser->prog, pkt_name);
  bool is_root = true;
  if (is_root && parser->prog->packet.field_count == 0) {
    cxc_packet_init(&parser->prog->packet, pkt_name);
  }

  int type_running_offset = 0;
  int root_running_offset = (int)parser->prog->packet.total_size;

  consume(parser, TOK_LBRACE, "Expected '{' after packet name");
  while (!check(parser, TOK_RBRACE) && !check(parser, TOK_EOF)) {
    bool is_table8 = false;
    bool is_table16 = false;
    if (check(parser, TOK_IDENT) &&
        strcmp(parser->current.str_val, "table") == 0) {
      advance(parser);
      match(parser, TOK_COLON);
      if (check(parser, TOK_IDENT)) {
        if (strcmp(parser->current.str_val, "b") == 0) {
          is_table8 = true;
          advance(parser);
        } else if (strcmp(parser->current.str_val, "w") == 0) {
          is_table16 = true;
          advance(parser);
        } else {
          is_table16 = true;
        }
      } else {
        is_table16 = true;
      }
    }
    bool is_table = is_table8 || is_table16;
    uint8_t elem_sz = is_table8 ? 1 : 2;

    /* Support prefix types: b:, w:, sb:, sw: */
    bool is_signed = false;
    if (!is_table && check(parser, TOK_IDENT)) {
      const char *pfx = parser->current.str_val;
      if (strcmp(pfx, "b") == 0 || strcmp(pfx, "sb") == 0) {
        elem_sz = 1;
        is_signed = (strcmp(pfx, "sb") == 0);
        advance(parser);
        consume(parser, TOK_COLON, "Expected ':' after type prefix");
      } else if (strcmp(pfx, "w") == 0 || strcmp(pfx, "sw") == 0) {
        elem_sz = 2;
        is_signed = (strcmp(pfx, "sw") == 0);
        advance(parser);
        consume(parser, TOK_COLON, "Expected ':' after type prefix");
      }
    }

    consume(parser, TOK_IDENT, "Expected field name");
    char field_name[32];
    strncpy(field_name, parser->previous.str_val, sizeof(field_name) - 1);
    field_name[sizeof(field_name) - 1] = '\0';

    int array_len = 0;
    if (match(parser, TOK_LBRACKET)) {
      if (!check(parser, TOK_RBRACKET)) {
        consume(parser, TOK_INT, "Expected array length inside []");
        array_len = (int)parser->previous.int_val;
      }
      consume(parser, TOK_RBRACKET, "Expected ']' after array length");
    }

    bool has_explicit_offset = false;
    int offset = root_running_offset;
    if (match(parser, TOK_COLON)) {
      consume(parser, TOK_INT, "Expected explicit integer offset after ':'");
      offset = (int)parser->previous.int_val;
      has_explicit_offset = true;
    }

    int32_t table_data[256];
    int table_count = 0;
    if (is_table || match(parser, TOK_ASSIGN)) {
      if (is_table) {
        match(parser, TOK_ASSIGN);
      } else {
        is_table = true;
        elem_sz = 2;
      }
      if (match(parser, TOK_LBRACKET)) {
        table_count = parse_table_elements(parser, field_name, table_data);
        consume(parser, TOK_RBRACKET,
                "Expected ']' after array table initializer");
        if (array_len == 0) {
          array_len = table_count;
        }
      } else {
        error_at(parser, &parser->current,
                 "Expected '[' to begin array table initializer");
      }
    }

    int count = (array_len > 0) ? array_len : 1;
    int m_offset = type_running_offset;
    type_running_offset += elem_sz * count;

    if (pt && pt->member_count < 16) {
      CxCPacketMember *m = &pt->members[pt->member_count++];
      strncpy(m->name, field_name, sizeof(m->name) - 1);
      m->name[sizeof(m->name) - 1] = '\0';
      m->offset = (uint16_t)m_offset;
      m->elem_size = elem_sz;
    }

    if (is_root) {
      if (!has_explicit_offset) {
        offset = root_running_offset;
        root_running_offset += elem_sz * count;
      } else {
        root_running_offset = offset + elem_sz * count;
      }

      if (is_table) {
        cxc_packet_add_table(&parser->prog->packet, field_name, offset,
                             array_len, elem_sz, table_data);
        cxc_symbols_add(&parser->prog->symbols, field_name, SYM_FIELD,
                        (uint16_t)offset);
      } else if (array_len > 0) {
        CxCFieldType ft = (elem_sz == 1)
                              ? (is_signed ? FIELD_TYPE_I8 : FIELD_TYPE_U8_LOW)
                              : (is_signed ? FIELD_TYPE_I16 : FIELD_TYPE_U16);
        cxc_packet_add_array(&parser->prog->packet, field_name, offset,
                             array_len, ft);
        CxCPacketField *f =
            cxc_packet_find_field(&parser->prog->packet, field_name);
        if (f)
          f->is_signed = is_signed;
        int sidx = cxc_symbols_add(&parser->prog->symbols, field_name,
                                   SYM_FIELD, (uint16_t)offset);
        if (sidx >= 0)
          parser->prog->symbols.symbols[sidx].is_signed = is_signed;
      } else {
        CxCFieldType ft = (elem_sz == 1)
                              ? (is_signed ? FIELD_TYPE_I8 : FIELD_TYPE_U8_LOW)
                              : (is_signed ? FIELD_TYPE_I16 : FIELD_TYPE_U16);
        cxc_packet_add_field(&parser->prog->packet, field_name, ft);
        CxCPacketField *f =
            cxc_packet_find_field(&parser->prog->packet, field_name);
        if (f) {
          f->offset = (uint16_t)offset;
          f->elem_size = elem_sz;
          f->is_signed = is_signed;
          if ((uint16_t)(offset + elem_sz) > parser->prog->packet.total_size) {
            parser->prog->packet.total_size = (uint16_t)(offset + elem_sz);
          }
        }
        int sidx = cxc_symbols_add(&parser->prog->symbols, field_name,
                                   SYM_FIELD, (uint16_t)offset);
        if (sidx >= 0)
          parser->prog->symbols.symbols[sidx].is_signed = is_signed;
      }
    }

    match(parser, TOK_COMMA);
    match(parser, TOK_SEMICOLON);
  }
  consume(parser, TOK_RBRACE, "Expected '}' after packet definition");
  if (pt) {
    pt->stride = (uint16_t)type_running_offset;
  }
}

static void parse_extern(CxCParser *parser) {
  advance(parser); /* consume 'extern' */
  if (check(parser, TOK_STEP) || check(parser, TOK_FUNC)) {
    advance(parser);
  }
  consume(parser, TOK_IDENT, "Expected extern function name");
  char fn_name[32];
  strncpy(fn_name, parser->previous.str_val, sizeof(fn_name) - 1);
  fn_name[sizeof(fn_name) - 1] = '\0';

  consume(parser, TOK_COLON, "Expected ':' after extern name");
  consume(parser, TOK_INT,
          "Expected coordinate integer after ':' (e.g. 0x0020)");
  uint16_t coord = (uint16_t)parser->previous.int_val;

  cxc_symbols_add(&parser->prog->symbols, fn_name, SYM_EXTERN_SYS, coord);
  match(parser, TOK_SEMICOLON);
}

static void parse_function(CxCParser *parser, bool is_export, bool is_step) {
  advance(parser); /* consume 'step' or 'func' */
  consume(parser, TOK_IDENT, "Expected function name");

  char fn_name[32];
  strncpy(fn_name, parser->previous.str_val, sizeof(fn_name) - 1);
  fn_name[sizeof(fn_name) - 1] = '\0';
  int decl_line = parser->previous.line;

  /* Register or update function symbol metadata in symbol table */
  CxCSymbol *existing = cxc_symbols_find(&parser->prog->symbols, fn_name);
  if (existing && existing->type == SYM_FUNC) {
    existing->is_exported = is_export || existing->is_exported;
    existing->is_step = is_step || existing->is_step;
  } else {
    int sym_idx = cxc_symbols_add(&parser->prog->symbols, fn_name, SYM_FUNC, 0);
    if (sym_idx >= 0) {
      parser->prog->symbols.symbols[sym_idx].is_exported = is_export;
      parser->prog->symbols.symbols[sym_idx].is_step = is_step;
      parser->prog->symbols.symbols[sym_idx].func_entry_ip = -1;
      parser->prog->symbols.symbols[sym_idx].is_forward_decl = false;
    }
  }

  int saved_sym_count = parser->prog->symbols.count;

  /* Params are function-scoped, but body-created implicit globals persist
   * (first write creates). Track shadowed entries so only params are popped. */
  CxCSymbol saved_shadowed[32];
  int saved_shadowed_idx[32];
  int saved_shadowed_count = 0;

  /* Check for Parameter List: func name(a, b, c) or step name(a, b) */
  if (match(parser, TOK_LPAREN)) {
    int param_idx = 0;
    if (!check(parser, TOK_RPAREN)) {
      do {
        consume(parser, TOK_IDENT, "Expected parameter name");
        char param_name[32];
        strncpy(param_name, parser->previous.str_val, sizeof(param_name) - 1);
        param_name[sizeof(param_name) - 1] = '\0';
        CxCSymbol *pre = cxc_symbols_find(&parser->prog->symbols, param_name);
        if (pre) {
          int pidx = (int)(pre - parser->prog->symbols.symbols);
          if (pidx < saved_sym_count && saved_shadowed_count < 32) {
            saved_shadowed[saved_shadowed_count] = *pre;
            saved_shadowed_idx[saved_shadowed_count] = pidx;
            saved_shadowed_count++;
          }
        }
        int sidx = cxc_symbols_add(&parser->prog->symbols, param_name,
                                   SYM_FIELD, (uint16_t)(param_idx * 2));
        if (sidx >= 0)
          parser->prog->symbols.symbols[sidx].is_param = true;
        param_idx++;
      } while (match(parser, TOK_COMMA));
    }
    consume(parser, TOK_RPAREN, "Expected ')' after parameter list");
  }
  int param_end = parser->prog->symbols.count;

  /* Check for Forward Declaration: step fn_name; or step fn_name(a, b); */
  if (match(parser, TOK_SEMICOLON)) {
    for (int i = 0; i < saved_shadowed_count; i++)
      parser->prog->symbols.symbols[saved_shadowed_idx[i]] = saved_shadowed[i];
    parser->prog->symbols.count = saved_sym_count;
    cxc_symbols_add_forward_decl(&parser->prog->symbols, fn_name, is_export,
                                 is_step, decl_line);
    return;
  }

  consume(parser, TOK_LBRACE,
          "Expected '{' to start function body or ';' for forward declaration");

  /* Record actual function body entry IP */
  existing = cxc_symbols_find(&parser->prog->symbols, fn_name);
  if (existing) {
    existing->func_entry_ip = parser->prog->code_len;
    existing->is_forward_decl = false;
    apply_table_fixups_for_func(parser, fn_name, existing->func_entry_ip);
  }
  if (strcmp(fn_name, "main") == 0) {
    parser->prog->entry_ip = parser->prog->code_len;
  }

  parse_block(parser);

  /* Guarantee return instruction */
  if (parser->prog->code_len == 0 ||
      parser->prog->code[parser->prog->code_len - 1].opcode != OP_RET) {
    emit_instr(parser->prog, OP_RET, 0, 0, 0, parser->previous.line);
  }

  /* Pop only this function's params; body-created implicit globals persist. */
  for (int i = 0; i < saved_shadowed_count; i++)
    parser->prog->symbols.symbols[saved_shadowed_idx[i]] = saved_shadowed[i];
  {
    int nparams = param_end - saved_sym_count;
    if (nparams > 0) {
      int tail = parser->prog->symbols.count - param_end;
      if (tail > 0)
        memmove(&parser->prog->symbols.symbols[saved_sym_count],
                &parser->prog->symbols.symbols[param_end],
                (size_t)tail * sizeof(CxCSymbol));
      parser->prog->symbols.count -= nparams;
    }
  }
}

int cxc_parse_source(CxCProgram *prog, const char *source) {
  char saved_path[256] = {0};
  uint16_t saved_org = prog->org;
  uint8_t saved_data_mode = prog->data_mode;
  uint16_t saved_data_addr = prog->data_addr;
  bool saved_is_rom = prog->is_rom;
  bool saved_is_high_ram = prog->is_high_ram;
  uint32_t saved_rom_size = prog->rom_size;
  uint8_t saved_cpu_model = prog->cpu_model;
  char saved_machine[32] = {0};
  strncpy(saved_machine, prog->machine, sizeof(saved_machine) - 1);
  bool saved_has_custom_zp = prog->has_custom_zp;
  uint8_t saved_zp_ptr = prog->zp_ptr;
  uint8_t saved_zp_t0 = prog->zp_t0;
  uint8_t saved_zp_t1 = prog->zp_t1;
  if (prog->source_path[0]) {
    snprintf(saved_path, sizeof(saved_path), "%s", prog->source_path);
  }
  cxc_program_init(prog);
  prog->has_custom_zp = saved_has_custom_zp;
  prog->zp_ptr = saved_zp_ptr;
  prog->zp_t0 = saved_zp_t0;
  prog->zp_t1 = saved_zp_t1;
  if (saved_path[0]) {
    snprintf(prog->source_path, sizeof(prog->source_path), "%s", saved_path);
  }
  if (saved_org)
    prog->org = saved_org;
  prog->data_mode = saved_data_mode;
  prog->data_addr = saved_data_addr;
  prog->is_rom = saved_is_rom;
  prog->is_high_ram = saved_is_high_ram;
  prog->rom_size = saved_rom_size;
  prog->cpu_model = saved_cpu_model;
  if (saved_machine[0]) {
    strncpy(prog->machine, saved_machine, sizeof(prog->machine) - 1);
  }

  CxCParser parser;
  memset(&parser, 0, sizeof(parser));
  parser.prog = prog;

  for (int pass = 1; pass <= 2; pass++) {
    parser.pass = pass;
    parser.had_error = false;
    parser.loop_depth = 0;
    parser.table_fixup_count = 0;
    cxc_lexer_init(&parser.lexer, source);
    prog->code_len = 0;
    prog->packet.total_size = 0;
    prog->packet.field_count = 0;
    advance(&parser); /* Prime first token */

    while (!check(&parser, TOK_EOF)) {
      if (match(&parser, TOK_MODULE)) {
        consume(&parser, TOK_IDENT, "Expected module name");
        strncpy(prog->module_name, parser.previous.str_val,
                sizeof(prog->module_name) - 1);
        prog->module_name[sizeof(prog->module_name) - 1] = '\0';
        match(&parser, TOK_SEMICOLON);
        continue;
      }

      if (check(&parser, TOK_IMPORT)) {
        parse_import(&parser);
        continue;
      }

      if (check(&parser, TOK_PACKET)) {
        parse_packet_def(&parser);
        continue;
      }

      if (check(&parser, TOK_EXTERN)) {
        parse_extern(&parser);
        continue;
      }

      if (match(&parser, TOK_EXPORT)) {
        if (check(&parser, TOK_STEP)) {
          parse_function(&parser, true, true);
        } else if (check(&parser, TOK_FUNC)) {
          parse_function(&parser, true, false);
        } else {
          error_at(&parser, &parser.current,
                   "Expected 'step' or 'func' after 'export'");
        }
        continue;
      }

      if (check(&parser, TOK_STEP)) {
        parse_function(&parser, false, true);
        continue;
      }

      if (check(&parser, TOK_FUNC)) {
        parse_function(&parser, false, false);
        continue;
      }

      /* Top-level statement */
      parse_statement(&parser);
    }

    cxc_link_libraries(&parser);

    if (pass == 2 && parser.had_error) {
      return 0;
    }
  }

  /* Post-parse validation: Check for any undefined forward declarations */
  for (int i = 0; i < prog->symbols.count; i++) {
    CxCSymbol *s = &prog->symbols.symbols[i];
    if (s->type == SYM_FUNC && !s->is_library && s->func_entry_ip < 0) {
      fprintf(stderr,
              "[cxc error] Function '%s' forward-declared at line %d was never "
              "defined\n",
              s->name, s->line_declared);
      parser.had_error = true;
    }
  }

  /* Determine program entry_ip if exported step exists */
  for (int i = 0; i < prog->symbols.count; i++) {
    CxCSymbol *s = &prog->symbols.symbols[i];
    if (s->type == SYM_FUNC && s->is_exported && s->func_entry_ip >= 0) {
      if (strcmp(s->name, "main") == 0 || strcmp(s->name, "run") == 0 ||
          strcmp(s->name, "step") == 0 || prog->entry_ip == 0) {
        prog->entry_ip = s->func_entry_ip;
        if (strcmp(s->name, "main") == 0 || strcmp(s->name, "run") == 0 ||
            strstr(s->name, "run") != NULL)
          break;
      }
    }
  }

  return parser.had_error ? 0 : 1;
}

int cxc_parse_file(CxCProgram *prog, const char *filepath) {
  char *src = cxc_read_file_text(filepath);
  if (!src) {
    fprintf(stderr, "[cxc error] Cannot open file '%s'\n", filepath);
    return 0;
  }
  strncpy(prog->source_path, filepath, sizeof(prog->source_path) - 1);
  prog->source_path[sizeof(prog->source_path) - 1] = '\0';
  int res = cxc_parse_source(prog, src);
  free(src);
  return res;
}
