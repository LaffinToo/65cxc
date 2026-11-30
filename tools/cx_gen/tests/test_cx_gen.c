#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "cx_gen.h"

int main(void) {
    printf("========================================================\n");
    printf("       TEST: cx_gen / genhashes Header Generator        \n");
    printf("========================================================\n\n");

    /* 1. Create Test Defaults / Config File */
    printf("1. Creating sample .defaults configuration file...\n");
    FILE *f = fopen(".test_app.defaults", "w");
    assert(f != NULL);
    fputs("# Sample application defaults\n", f);
    fputs("[Server]\n", f);
    fputs("Port=8080\n", f);
    fputs("Host=127.0.0.1\n\n", f);
    fputs("[Database]\n", f);
    fputs("DBName=codex_db\n", f);
    fputs("PoolSize=16\n", f);
    fclose(f);

    /* 2. Run cx_gen to emit C Header */
    printf("2. Compiling .test_app.defaults -> .test_config.h...\n");
    int ok = cx_gen_generate_header(".test_app.defaults", ".test_config.h", "CFG_");
    assert(ok == 1);

    /* 3. Inspect and Verify Generated Header */
    printf("3. Verifying generated C header content...\n");
    FILE *fh = fopen(".test_config.h", "r");
    assert(fh != NULL);

    char content[4096];
    size_t sz = fread(content, 1, sizeof(content) - 1, fh);
    content[sz] = '\0';
    fclose(fh);

    printf("--- Generated Header (.test_config.h) ---\n%s\n", content);

    /* Assertions */
    assert(strstr(content, "CFG_SERVER_PORT,") != NULL);
    assert(strstr(content, "CFG_SERVER_HOST,") != NULL);
    assert(strstr(content, "CFG_DATABASE_DBNAME,") != NULL);
    assert(strstr(content, "CFG_DATABASE_POOLSIZE,") != NULL);
    assert(strstr(content, "CFG_ENDLIST") != NULL);
    assert(strstr(content, "\"Server_Port\"") != NULL);
    assert(strstr(content, "\"8080\"") != NULL);
    assert(strstr(content, "#define CFG_VAL(key_id)") != NULL);

    /* Verify CAFEBABE hash of Server_Port */
    long expected_hash = cx_sym_hash("Server_Port");
    char hex_str[32];
    snprintf(hex_str, sizeof(hex_str), "0x%08lX", expected_hash);
    printf("   -> Verified Server_Port CAFEBABE Hash = %s\n", hex_str);
    assert(strstr(content, hex_str) != NULL);

    /* Cleanup */
    remove(".test_app.defaults");
    remove(".test_config.h");

    printf("\n>>> ALL cx_gen / genhashes TESTS PASSED SUCCESSFULLY! <<<\n\n");
    return 0;
}
