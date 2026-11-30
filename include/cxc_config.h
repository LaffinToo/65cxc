#ifndef CXC_CONFIG_H
#define CXC_CONFIG_H

#include <stdint.h>
#include <stdbool.h>

typedef struct CxConfig CxConfig;

CxConfig   *cxc_get_config(void);
void        cxc_config_cleanup(void);
CxConfig   *cx_config_create(const char *app_name);
bool        cx_config_load(CxConfig *cfg);
bool        cx_config_merge_file(CxConfig *cfg, const char *path);
void        cx_config_free(CxConfig *cfg);

const char *cx_config_get_str(const CxConfig *cfg, const char *section, const char *key, const char *default_val);
int64_t     cx_config_get_int(const CxConfig *cfg, const char *section, const char *key, int64_t default_val);
int         cx_config_get_paths(const CxConfig *cfg, const char *section, const char *key, char ***out_paths, int *out_count);
void        cx_config_free_paths(char **paths, int count);

#endif /* CXC_CONFIG_H */
