#include "cxc_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#define strcasecmp _stricmp
#endif

typedef struct {
    char section[32];
    char key[32];
    char val[256];
} CxConfigEntry;

struct CxConfig {
    char          app_name[32];
    CxConfigEntry entries[128];
    int           count;
};

static CxConfig *s_cxc_cfg = NULL;

static char *trim_whitespace(char *str) {
    while (isspace((unsigned char)*str)) str++;
    if (*str == '\0') return str;
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) {
        *end = '\0';
        end--;
    }
    return str;
}

CxConfig *cx_config_create(const char *app_name) {
    CxConfig *cfg = (CxConfig *)calloc(1, sizeof(CxConfig));
    if (cfg && app_name) {
        strncpy(cfg->app_name, app_name, sizeof(cfg->app_name) - 1);
    }
    return cfg;
}

void cx_config_free(CxConfig *cfg) {
    if (cfg) free(cfg);
}

bool cx_config_merge_file(CxConfig *cfg, const char *path) {
    if (!cfg || !path) return false;
    FILE *fp = fopen(path, "r");
    if (!fp) return false;

    char line[512];
    char current_sec[32] = "General";

    while (fgets(line, sizeof(line), fp)) {
        char *p = trim_whitespace(line);
        if (*p == '\0' || *p == '#' || *p == ';') continue;

        if (*p == '[') {
            char *end = strchr(p, ']');
            if (end) {
                *end = '\0';
                strncpy(current_sec, p + 1, sizeof(current_sec) - 1);
                current_sec[sizeof(current_sec) - 1] = '\0';
            }
            continue;
        }

        char *eq = strchr(p, '=');
        if (eq) {
            *eq = '\0';
            char *k = trim_whitespace(p);
            char *v = trim_whitespace(eq + 1);

            /* Check if entry exists to update */
            bool updated = false;
            for (int i = 0; i < cfg->count; i++) {
                if (strcasecmp(cfg->entries[i].section, current_sec) == 0 &&
                    strcasecmp(cfg->entries[i].key, k) == 0) {
                    snprintf(cfg->entries[i].val, sizeof(cfg->entries[i].val), "%s", v);
                    updated = true;
                    break;
                }
            }
            if (!updated && cfg->count < 128) {
                CxConfigEntry *e = &cfg->entries[cfg->count++];
                memset(e, 0, sizeof(*e));
                snprintf(e->section, sizeof(e->section), "%s", current_sec);
                snprintf(e->key, sizeof(e->key), "%s", k);
                snprintf(e->val, sizeof(e->val), "%s", v);
            }
        }
    }

    fclose(fp);
    return true;
}

bool cx_config_load(CxConfig *cfg) {
    if (!cfg) return false;
    char fname[64];
    snprintf(fname, sizeof(fname), "%s.tini", cfg->app_name);

    /* Try local ./cxc.tini then cxc.tini */
    if (cx_config_merge_file(cfg, fname)) return true;
    char alt[80];
    snprintf(alt, sizeof(alt), "./%s", fname);
    return cx_config_merge_file(cfg, alt);
}

CxConfig *cxc_get_config(void) {
    if (!s_cxc_cfg) {
        s_cxc_cfg = cx_config_create("cxc");
        if (s_cxc_cfg) {
            cx_config_load(s_cxc_cfg);
        }
    }
    return s_cxc_cfg;
}

void cxc_config_cleanup(void) {
    if (s_cxc_cfg) {
        cx_config_free(s_cxc_cfg);
        s_cxc_cfg = NULL;
    }
}

const char *cx_config_get_str(const CxConfig *cfg, const char *section, const char *key, const char *default_val) {
    if (!cfg || !section || !key) return default_val;
    for (int i = 0; i < cfg->count; i++) {
        if (strcasecmp(cfg->entries[i].section, section) == 0 &&
            strcasecmp(cfg->entries[i].key, key) == 0) {
            return cfg->entries[i].val;
        }
    }
    return default_val;
}

int64_t cx_config_get_int(const CxConfig *cfg, const char *section, const char *key, int64_t default_val) {
    const char *s = cx_config_get_str(cfg, section, key, NULL);
    if (!s) return default_val;
    return strtoll(s, NULL, 0);
}

int cx_config_get_paths(const CxConfig *cfg, const char *section, const char *key, char ***out_paths, int *out_count) {
    if (!out_paths || !out_count) return 0;
    *out_paths = NULL;
    *out_count = 0;

    const char *raw = cx_config_get_str(cfg, section, key, NULL);
    if (!raw || !*raw) return 0;

    char copy[512];
    strncpy(copy, raw, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char *items[32];
    int count = 0;

    char *tok = strtok(copy, ",");
    while (tok && count < 32) {
        char *t = trim_whitespace(tok);
        if (*t) {
            items[count++] = t;
        }
        tok = strtok(NULL, ",");
    }

    if (count == 0) return 0;

    char **paths = (char **)calloc(count, sizeof(char *));
    for (int i = 0; i < count; i++) {
        paths[i] = strdup(items[i]);
    }
    *out_paths = paths;
    *out_count = count;
    return count;
}

void cx_config_free_paths(char **paths, int count) {
    if (!paths) return;
    for (int i = 0; i < count; i++) {
        if (paths[i]) free(paths[i]);
    }
    free(paths);
}
