# `cx_gen` (genhashes) — Static C Header Generator

`cx_gen` (aliased as `genhashes`) transforms human-readable `.defaults`, `.ini`, and `.tini` configurations into **zero-overhead compile-time C headers**.

---

## 🏛️ Why It Matters

In high-performance systems and bare-metal environments:
- **Zero Runtime Parsing:** Config is embedded directly into static memory or flash.
- **$O(1)$ Type-Safe Access:** Access values via integer `enum` indices without runtime string lookups.
- **Precomputed `0xCAFEBABE` Hashes:** Hashes are generated at build time for fast network/wire matching.

---

## 🛠️ Usage

```bash
# Compile a configuration file into a static C header:
./bin/cx_gen app.defaults -o config.h --prefix KEY_

# Or using the classic genhashes alias:
./bin/genhashes qemu-run.defaults -o qemu_config.h
```

### Generated Header Example (`config.h`):

```c
#ifndef CODEX_GENERATED_CONFIG_H
#define CODEX_GENERATED_CONFIG_H

enum {
    KEY_SERVER_PORT,
    KEY_SERVER_HOST,
    KEY_ENDLIST
};

typedef struct {
    long        hash;
    const char *key;
    const char *val;
} st_config;

static const st_config cfg[KEY_ENDLIST] = {
    { 0x3003EA84, "Server_Port", "8080" },    /* Server_Port */
    { 0x8A12B4F0, "Server_Host", "127.0.0.1" } /* Server_Host */
};

#define CFG_VAL(key_id)  (cfg[key_id].val)
#define CFG_HASH(key_id) (cfg[key_id].hash)
#define CFG_KEY(key_id)  (cfg[key_id].key)

#endif
```

---

## 📄 License

Distributed under the **MIT License**. See [LICENSE.md](../../LICENSE.md) for details.
