#ifndef CODEX_CX_GEN_H
#define CODEX_CX_GEN_H

unsigned long cx_sym_hash(const char *str);
int cx_gen_generate_header(const char *input_file, const char *output_file, const char *prefix);

#endif /* CODEX_CX_GEN_H */
