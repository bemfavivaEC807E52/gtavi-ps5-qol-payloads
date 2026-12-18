#ifndef BODY_MORPH_H
#define BODY_MORPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BODY_COUNT 36
#define BODY_CONFIG_CAP 8192
#define BODY_DEFAULT_PORT 47999
#define BODY_LUCIA_GUID UINT64_C(0x6B13B6B43F959856)
#define BODY_LUCIA_STORY UINT32_C(0xD058819F)
#define BODY_DOMAIN UINT32_C(0x2DEEFADD)
#define BODY_PLAYER_RVA 0x0DCDBCB0u
#define BODY_SWITCH_RVA 0x0C160120u
#define BODY_TABLE_RVA  0x0C31F340u
#define BODY_POOL_RVA   0x0DCECE80u
#define BODY_KIND_RVA   0x0E67DAC8u

struct body_desc {
    uint32_t key_a, key_b;
    int group, min_pct, max_pct;
};
extern const struct body_desc body_descs[BODY_COUNT];

struct body_values {
    int body_size, body_fat, body_muscle, fine[BODY_COUNT];
};

struct daemon_cfg {
    int enabled, notify, unhook_and_exit;
    char log_path[256];
    int body_enabled, body_lan, body_port;
    struct body_values values;
};

struct body_status {
    int game_pid;
    bool lucia_active, switch_busy, fullswap_conflict;
    const char *ped_state, *last_status;
    uint64_t model_guid, apply_count, avail_mask;
    uint32_t story_key;
    unsigned comp_f0, comp_f1, resolved_channels;
    uint64_t component;
    uint32_t descriptor_count;
};

void body_values_reset(struct body_values *v);
void body_propagate(struct body_values *v, bool fat, bool muscle, uint64_t explicit_mask);
void body_config_defaults(struct daemon_cfg *cfg);
bool body_config_valid(const struct daemon_cfg *cfg);
/* Notes-only files are valid but do not replace unsaved settings. */
enum body_config_result { BODY_CONFIG_INVALID, BODY_CONFIG_LOADED, BODY_CONFIG_IGNORED };
enum body_config_result body_config_parse(struct daemon_cfg *cfg, const char *data, size_t len);
size_t body_config_format(const struct daemon_cfg *cfg, char *out, size_t cap);
float body_target(float baseline, int pct, bool dual, unsigned side);
float body_scale(float orig_5c, int size);

struct body_io {
    int (*read)(int pid, uint64_t address, void *out, size_t len);
    int (*write_float)(int pid, uint64_t address, float value);
};

struct body_binding {
    int pid;
    uint32_t handle;
    uint64_t ped, model, component, descriptors, values, sorted_table, sorted;
    uint32_t count, sorted_count;
};

struct body_owned {
    uint64_t address;
    float baseline, last;
    bool active;
};

struct body_session {
    struct body_status status;
    struct body_binding bound;
    struct body_owned fine[BODY_COUNT][2], scale[2];
};

// One daemon, one poll thread. A nonpositive pid drops the previous generation.
// Passing body_enabled=0 restores owned values on a still-valid binding.
void body_tick(struct body_session *session, const struct body_io *io,
               int pid, uint64_t base, const struct daemon_cfg *cfg);

#endif
