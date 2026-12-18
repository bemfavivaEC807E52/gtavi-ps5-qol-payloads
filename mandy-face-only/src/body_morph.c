/* PPSA38500 01.002.001. Only session sliders, no outfit or save requests. */
#include "body_morph.h"
#include "mandy_patch_spec.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* Leonida v0.7, I:14E320, 12-byte source rows. See BODY_MORPH_RE.md 2.4. */
const struct body_desc body_descs[BODY_COUNT] = {
    {0xFBC18785u, 0x47164EB7u, 0, -100, 150}, /* F00 Chest Fat */
    {0xF8CA1901u, 0x00000000u, 1,  -50, 150}, /* F01 Chest Muscle */
    {0x377B0101u, 0x48F90678u, 2, -100, 150}, /* F02 Breast Size */
    {0xF9BC636Eu, 0x12B6DD5Fu, 2, -100, 150}, /* F03 Breast Height */
    {0xB3E7142Fu, 0x36C800C8u, 2, -100, 150}, /* F04 Breast Spacing */
    {0x8A7D0C78u, 0xB2EFCB7Fu, 2, -100, 150}, /* F05 Breast Roundness */
    {0xF9DC7B4Cu, 0xC7717EDFu, 2, -100, 150}, /* F06 Cleavage */
    {0xA064C82Bu, 0x9B89A2B0u, 2, -100, 150}, /* F07 Chest Height */
    {0xEFC858C0u, 0x74A5940Eu, 0, -100, 150}, /* F08 Belly Fat */
    {0x860A629Au, 0x00000000u, 1,  -50, 150}, /* F09 Belly Muscle */
    {0xA1AEDE2Au, 0x00000000u, 2,  -50, 150}, /* F10 Belly Roundness */
    {0xB0C81E7Fu, 0x9FFEC641u, 0, -100, 150}, /* F11 Love Handles */
    {0x3F088CD7u, 0x00000000u, 1,  -50, 150}, /* F12 Love Handles Muscle */
    {0x0978BF99u, 0x596B89F1u, 0, -100, 150}, /* F13 Hip Fat */
    {0xFC1AAED3u, 0x00000000u, 1,  -50, 150}, /* F14 Hip Muscle */
    {0x6C83D62Bu, 0x00000000u, 2,  -50, 150}, /* F15 Hip Width */
    {0xA64A2B22u, 0xEE16A69Cu, 2, -100, 150}, /* F16 Hip Height */
    {0xB65F7951u, 0x1D70BFC2u, 0, -100, 150}, /* F17 Butt Fat */
    {0x2267FEEBu, 0x00000000u, 1,  -50, 150}, /* F18 Butt Muscle */
    {0x5A502AE2u, 0x00000000u, 2,  -50, 150}, /* F19 Butt Size */
    {0x525A6395u, 0x7636CA63u, 0, -100, 150}, /* F20 Thigh Fat */
    {0x9E37DC2Eu, 0x00000000u, 1,  -50, 150}, /* F21 Thigh Muscle */
    {0x4C92B04Au, 0xB3925C52u, 0, -100, 150}, /* F22 Calf Fat */
    {0x798AA11Fu, 0x00000000u, 1,  -50, 150}, /* F23 Calf Muscle */
    {0x6D8264CAu, 0xFB039566u, 0, -100, 150}, /* F24 Shoulder Fat */
    {0xAB82DA7Bu, 0x00000000u, 1,  -50, 150}, /* F25 Shoulder Muscle */
    {0xC8A41369u, 0x5A7029E5u, 0, -100, 150}, /* F26 Upper Arm Fat */
    {0x37657A6Bu, 0x00000000u, 1,  -50, 150}, /* F27 Upper Arm Muscle */
    {0xC0FD5915u, 0x00000000u, 1,  -50, 150}, /* F28 Biceps */
    {0xA981E727u, 0x00000000u, 1,  -50, 150}, /* F29 Triceps */
    {0x7E5F130Bu, 0x49C5AC98u, 0, -100, 150}, /* F30 Forearm Fat */
    {0x33C4E1EAu, 0x00000000u, 1,  -50, 150}, /* F31 Forearm Muscle */
    {0x722B3991u, 0xE79422CFu, 0, -100, 150}, /* F32 Back Fat */
    {0x083E8443u, 0x00000000u, 1,  -50, 150}, /* F33 Back Muscle */
    {0x334633C1u, 0xEFC4DBFFu, 0, -100, 150}, /* F34 Neck Fat */
    {0x97D111CFu, 0x00000000u, 1,  -50, 150}, /* F35 Neck Muscle */
};

static float clamp_value(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

float body_target(float baseline, int pct, bool dual, unsigned side) {
    float delta = (float)pct / 100.0f;
    if (dual)
        delta = side ? (delta < 0 ? -delta : 0) : (delta > 0 ? delta : 0);
    else if (side)
        return baseline;
    return delta == 0 ? baseline : clamp_value(baseline + delta, -0.5f, 1.5f);
}

float body_scale(float orig_5c, int size) {
    float b = 1.0f + orig_5c;
    return clamp_value(b * ((float)size / 100.0f), b, b * 2.0f) - 1.0f;
}

void body_values_reset(struct body_values *v) {
    *v = (struct body_values){.body_size = 100};
}

void body_propagate(struct body_values *v, bool fat, bool muscle, uint64_t explicit_mask) {
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        const struct body_desc *d = &body_descs[i];
        if (explicit_mask & (UINT64_C(1) << i))
            continue;
        if ((d->group == 0 && fat) || (d->group == 1 && muscle)) {
            int value = d->group == 0 ? v->body_fat : v->body_muscle;
            v->fine[i] = value < d->min_pct ? d->min_pct : value;
        }
    }
}

void body_config_defaults(struct daemon_cfg *cfg) {
    *cfg = (struct daemon_cfg){
        .enabled = 1, .notify = 1, .log_path = MANDY_DEFAULT_LOG_PATH,
        .body_lan = 1, .body_port = BODY_DEFAULT_PORT
    };
    body_values_reset(&cfg->values);
}

bool body_config_valid(const struct daemon_cfg *cfg) {
    const struct body_values *v = &cfg->values;
    if ((unsigned)cfg->enabled > 1 || (unsigned)cfg->notify > 1 ||
        (unsigned)cfg->unhook_and_exit > 1 || (unsigned)cfg->body_enabled > 1 ||
        (unsigned)cfg->body_lan > 1 || cfg->body_port < 1024 || cfg->body_port > 65535 ||
        v->body_size < 100 || v->body_size > 200 || v->body_fat < -100 || v->body_fat > 120 ||
        v->body_muscle < -40 || v->body_muscle > 120 || !cfg->log_path[0] ||
        !memchr(cfg->log_path, 0, sizeof(cfg->log_path)) || strpbrk(cfg->log_path, "\r\n"))
        return false;
    for (unsigned i = 0; i < BODY_COUNT; ++i)
        if (v->fine[i] < body_descs[i].min_pct || v->fine[i] > body_descs[i].max_pct)
            return false;
    return true;
}

static char *trim(char *s) {
    s += strspn(s, " \t");
    size_t n = strlen(s);
    while (n && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '\r'))
        s[--n] = 0;
    return s;
}

static bool config_number(const char *p, int *out) {
    bool neg = *p == '-';
    if (neg || *p == '+')
        ++p;
    if (!*p)
        return false;
    int n = 0;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9' || n > 6553)
            return false;
        n = 10 * n + (*p - '0');
    }
    *out = neg ? -n : n;
    return true;
}

enum body_config_result body_config_parse(struct daemon_cfg *cfg, const char *data, size_t len) {
    if (!data || !len || len >= BODY_CONFIG_CAP || memchr(data, '\0', len))
        return BODY_CONFIG_INVALID;
    struct daemon_cfg next;
    body_config_defaults(&next);
    static const char *const names[] = {
        "enabled", "notify", "unhook_and_exit", "body_enabled", "body_lan", "body_port",
        "body_size", "body_fat", "body_muscle", "log"
    };
    int *fields[] = {
        &next.enabled, &next.notify, &next.unhook_and_exit, &next.body_enabled, &next.body_lan,
        &next.body_port, &next.values.body_size, &next.values.body_fat, &next.values.body_muscle
    };
    const size_t name_count = sizeof(names) / sizeof(names[0]);
    unsigned seen = 0;
    uint64_t fine = 0;
    char text[BODY_CONFIG_CAP];
    memcpy(text, data, len);
    text[len] = '\0';
    char *line = text;
    if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3))
        line += 3;
    for (char *end; line; line = end) {
        end = strchr(line, '\n');
        if (end)
            *end++ = '\0';
        char *key = trim(line);
        if (!*key || *key == '#' || *key == ';')
            continue;
        /* Ignore legacy section headings and unknown settings, but treat
         * a known key without '=' as an empty (invalid) assignment. */
        char *value = key + strcspn(key, "=#;");
        if (*value == '=')
            *value++ = '\0';
        else
            *value = '\0';
        key = trim(key);
        if (!strcasecmp(key, "log_path"))
            key = "log";
        bool path = !strcasecmp(key, "log");
        for (char *p = value; *p; ++p) {
            /* A legacy log filename can contain a literal '#' or ';'. */
            if ((*p == '#' || *p == ';') &&
                (!path || p == value || p[-1] == ' ' || p[-1] == '\t')) {
                *p = '\0';
                break;
            }
        }
        value = trim(value);
        if ((*key == 'f' || *key == 'F') && key[1] &&
            strspn(key + 1, "0123456789") == strlen(key + 1)) {
            if (strlen(key) != 3)
                return BODY_CONFIG_INVALID;
            unsigned i = (unsigned)((key[1] - '0') * 10 + key[2] - '0');
            if (i >= BODY_COUNT || (fine & (UINT64_C(1) << i)) ||
                !config_number(value, &next.values.fine[i]))
                return BODY_CONFIG_INVALID;
            fine |= UINT64_C(1) << i;
            continue;
        }
        size_t i = 0;
        while (i < name_count && strcasecmp(names[i], key))
            ++i;
        if (i == name_count)
            continue;
        if (seen & (1u << i))
            return BODY_CONFIG_INVALID;
        seen |= 1u << i;
        if (i == name_count-1) {
            if (!*value || strlen(value) >= sizeof(next.log_path))
                return BODY_CONFIG_INVALID;
            memcpy(next.log_path, value, strlen(value) + 1);
        } else if (!config_number(value, fields[i])) {
            return BODY_CONFIG_INVALID;
        }
    }
    if (!seen && !fine)
        return BODY_CONFIG_IGNORED;
    if (!body_config_valid(&next))
        return BODY_CONFIG_INVALID;
    body_propagate(&next.values, true, true, fine);
    *cfg = next;
    return BODY_CONFIG_LOADED;
}

size_t body_config_format(const struct daemon_cfg *cfg, char *out, size_t cap) {
    if (!out || !cap || !body_config_valid(cfg))
        return 0;
    const struct body_values *v = &cfg->values;
    int n = snprintf(out, cap,
        "# Mandy Face-Only " MANDY_PATCH_VERSION " | " MANDY_TITLE_ID " 01.002.001\n"
        "# enabled controls the face. unhook_and_exit=1 requests a clean stop.\n"
        "enabled=%d\nnotify=%d\nunhook_and_exit=%d\nlog=%s\n"
        "# Session only. body_lan=1 allows controls from the local network.\n"
        "body_enabled=%d\nbody_lan=%d\nbody_port=%d\n"
        "# Percent: size 100..200, fat -100..120, muscle -40..120.\n"
        "body_size=%d\nbody_fat=%d\nbody_muscle=%d\n"
        "# Explicit fine values override groups. Remove a fine key to inherit.\n",
        cfg->enabled, cfg->notify, cfg->unhook_and_exit, cfg->log_path,
        cfg->body_enabled, cfg->body_lan, cfg->body_port, v->body_size, v->body_fat, v->body_muscle);
    if (n < 0 || (size_t)n >= cap)
        return 0;
    size_t used = (size_t)n;
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        n = snprintf(out + used, cap - used, "f%02u=%d\n", i, v->fine[i]);
        if (n < 0 || (size_t)n >= cap - used)
            return 0;
        used += (size_t)n;
    }
    return used;
}


/* No saved addresses are supplied by the network. Every target is derived from
 * a fresh, title-specific view of the active player on the watcher thread. */
struct sample {
    const struct body_io *io;
    int pid;
    uint64_t image;
};

static bool user_range(uint64_t address, size_t size) {
    const uint64_t end = UINT64_C(0x0000800000000000);
    return address >= 0x10000 && address < end && size <= end - address;
}

static bool read_bytes(const struct sample *s, uint64_t address, void *out, size_t size) {
    return user_range(address, size) && s->io->read(s->pid, address, out, size) == 0;
}

#define READ(s, at, out) read_bytes((s), (at), &(out), sizeof(out))

static bool pointer(const struct sample *s, uint64_t address, uint64_t *out) {
    return READ(s, address, *out) && user_range(*out, 1) && (*out & 3u) == 0;
}

static bool switching(const struct sample *s, bool *busy) {
    uint64_t state = s->image + BODY_SWITCH_RVA;
    uint32_t mode;
    uint8_t flag;
    if (!READ(s, state, mode))
        return false;
    uint32_t offset = mode == 3 ? 0x150 : mode == 4 ? 0x1C0 : mode == 5 ? 0x290 : 0x10;
    if (!READ(s, state + offset + 0x38, flag))
        return false;
    *busy = flag != 0;
    return true;
}

/* G:0164249B and G:022C71A1. A model GUID alone also matches cutscene doubles.
 * The player's compact pool handle differs from the full ped+9C handle. */
static bool owned_player(const struct sample *s, uint64_t ped, uint32_t *story) {
    uint64_t table, groups, pool, objects, meta;
    uint32_t count, stride, mask;
    if (!pointer(s, s->image + BODY_TABLE_RVA, &table) ||
        !READ(s, table + 0x148, count) || count == 0 || count > 256 ||
        !pointer(s, table + 0x150, &groups) ||
        !pointer(s, s->image + BODY_POOL_RVA, &pool) ||
        !pointer(s, pool, &objects) || !READ(s, pool + 8, stride) || !stride ||
        !pointer(s, pool + 0x20, &meta) || !READ(s, pool + 0x28, mask))
        return false;
    bool found = false;
    for (uint32_t g = 0; g < count; ++g) {
        uint64_t group = groups + 0x1710u * g;
        uint8_t control[16];
        if (!READ(s, group, control))
            return false;
        for (unsigned j = 0; j < 16; ++j) {
            if (control[j] & 0x80)
                continue;
            uint64_t entry = group + 16 + 0x170u * j;
            uint32_t h, key;
            if (!READ(s, entry + 8, h) || !READ(s, entry + 0x14, key))
                return false;
            uint32_t i = h & 0x1FFFFu;
            bool match = h != 0x1FFFF && objects + (uint64_t)i * stride == ped;
            if (match)
                *story = key;
            if (!match && key != BODY_LUCIA_STORY)
                continue;
            uint32_t m;
            if (found || !match || key != BODY_LUCIA_STORY || !READ(s, meta + 4u * i, m) ||
                (~m & mask) || (m & 0x07FE0000u) != (h & 0xFFFE0000u))
                return false;
            found = true;
        }
    }
    return found;
}

static bool resolve(const struct sample *s, struct body_binding *b, struct body_status *st) {
    *b = (struct body_binding){.pid = s->pid};
    st->ped_state = "not_lucia";
    bool player = pointer(s, s->image + BODY_PLAYER_RVA, &b->ped) &&
                  pointer(s, b->ped + 0x20, &b->model) &&
                  READ(s, b->model + 0x60, st->model_guid) &&
                  st->model_guid == BODY_LUCIA_GUID && READ(s, b->ped + 0x9C, b->handle);
    bool barrier_ok = switching(s, &st->switch_busy);
    bool owned = player && barrier_ok && !st->switch_busy && owned_player(s, b->ped, &st->story_key);
    /* A full swap can replace the model before the player gate ever matches.
     * Keep the conflict visible even when the donor is already loaded. */
    uint8_t code[5];
    if (!READ(s, s->image + VIPATCH_FULLSWAP_HOOK_RVA, code)) {
        st->last_status = "fullswap_probe_failed";
        return false;
    }
    if (memcmp(code, VIPATCH_FULLSWAP_ORIG5, sizeof(code))) {
        st->fullswap_conflict = true;
        st->ped_state = "fullswap_conflict";
        return false;
    }

    if (!barrier_ok || st->switch_busy) {
        st->ped_state = "switch_busy";
        if (!barrier_ok)
            st->last_status = "switch_probe_failed";
        return false;
    }
    if (!owned)
        return false;
    st->lucia_active = true;
    st->ped_state = "comp_not_ready";
    uint64_t map;
    uint8_t kind, slot, flags[2];
    if (!pointer(s, b->ped + 0xD8, &map) || !READ(s, s->image + BODY_KIND_RVA, kind) ||
        !READ(s, map + 0xC0 + kind, slot) || slot == 0xFF ||
        !pointer(s, map + 0x10 + 8u * slot, &b->component))
        return false;
    st->component = b->component;
    if (!READ(s, b->component + 0xF0, flags))
        return false;
    st->comp_f0 = flags[0];
    st->comp_f1 = flags[1];
    if (flags[0] != 1 || !READ(s, b->component + 0x50, b->count))
        return false;
    st->descriptor_count = b->count;
    if (!b->count || b->count >= 0x1000 || !pointer(s, b->component + 0x20, &b->descriptors))
        return false;
    st->ped_state = "fastpath_unavailable";
    if (!flags[1])
        return true; /* D0 is still useful for diagnostics. */
    if (!pointer(s, b->component + 0x68, &b->values) ||
        !pointer(s, b->component + 0x70, &b->sorted_table) ||
        !pointer(s, b->sorted_table, &b->sorted) ||
        !READ(s, b->sorted_table + 0x30, b->sorted_count) ||
        !b->sorted_count || b->sorted_count >= 0x2000)
        return false;
    return true;
}

struct channel_row {
    uint32_t key, domain;
    uint16_t aux, index;
};
_Static_assert(sizeof(struct channel_row) == 12, "channel descriptor stride");

struct channel_ref {
    uint32_t key;
    uint16_t index, drow, trow;
};

/* Read each array once per tick. The shared scratch buffer is never retained
 * as engine state and never used by another thread. */
static struct channel_row rows[0x2000];

static uint64_t row_key(const struct channel_row *r) {
    return ((uint64_t)r->domain << 32) | r->key;
}

static bool sorted_match(uint32_t count, struct channel_ref *ref) {
    uint64_t wanted = ((uint64_t)BODY_DOMAIN << 32) | ref->key;
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (row_key(&rows[mid]) < wanted)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo >= count || row_key(&rows[lo]) != wanted || rows[lo].index != ref->index ||
        (lo + 1 < count && row_key(&rows[lo+1]) == wanted))
        return false;
    ref->trow = (uint16_t)lo;
    return true;
}

static bool channels(const struct sample *s, const struct body_binding *b, struct body_status *st,
                     struct channel_ref refs[BODY_COUNT][2]) {
    if (!read_bytes(s, b->descriptors, rows, b->count * sizeof(*rows)))
        return false;
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        const struct body_desc *d = &body_descs[i];
        for (unsigned side = 0; side < (d->key_b ? 2u : 1u); ++side) {
            struct channel_ref *r = &refs[i][side];
            uint32_t key = side ? d->key_b : d->key_a;
            for (uint32_t j = 0; j < b->count; ++j) {
                if (rows[j].domain != BODY_DOMAIN || rows[j].key != key)
                    continue;
                if (r->key || rows[j].index == UINT16_MAX) {
                    r->key = 0;
                    break;
                }
                *r = (struct channel_ref){key, rows[j].index, (uint16_t)j, 0};
            }
        }
    }
    if (st->comp_f1) {
        if (!read_bytes(s, b->sorted, rows, b->sorted_count * sizeof(*rows)))
            return false;
        for (uint32_t j = 1; j < b->sorted_count; ++j)
            if (row_key(&rows[j-1]) > row_key(&rows[j]))
                return false;
    }
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        bool available = true;
        for (unsigned side = 0; side < (body_descs[i].key_b ? 2u : 1u); ++side) {
            struct channel_ref *r = &refs[i][side];
            if (!r->key || (st->comp_f1 && !sorted_match(b->sorted_count, r))) {
                available = false;
                break;
            }
            // Two independent controls must never claim the same float.
            for (unsigned other = 0; other < BODY_COUNT; ++other)
                for (unsigned k = 0; k < 2; ++k)
                    if (&refs[other][k] != r && refs[other][k].key &&
                        refs[other][k].index == r->index)
                        available = false;
        }
        if (available) {
            ++st->resolved_channels;
            if (st->comp_f1)
                st->avail_mask |= UINT64_C(1) << i;
        }
    }
    return true;
}


static bool still_current(const struct sample *s, const struct body_binding *b) {
    uint64_t ped, map, component;
    uint32_t handle;
    uint8_t kind, slot;
    bool busy;
    return READ(s, s->image + BODY_PLAYER_RVA, ped) && ped == b->ped &&
           READ(s, ped + 0x9C, handle) && handle == b->handle &&
           pointer(s, ped + 0xD8, &map) && READ(s, s->image + BODY_KIND_RVA, kind) &&
           READ(s, map + 0xC0 + kind, slot) && slot != 0xFF &&
           READ(s, map + 0x10 + slot * 8u, component) && component == b->component &&
           switching(s, &busy) && !busy;
}

static bool matches_row(const struct sample *s, uint64_t at, const struct channel_ref *ref) {
    struct channel_row r;
    return READ(s, at, r) && r.domain == BODY_DOMAIN &&
           r.key == ref->key && r.index == ref->index;
}

static bool commit_float(const struct sample *s, struct body_session *session,
                         struct body_owned *owned, uint64_t address, float current,
                         float target, bool restore, const struct channel_ref *ref) {
    if (!__builtin_isfinite(current) || !__builtin_isfinite(target)) {
        session->status.last_status = "nonfinite_value";
        return false;
    }
    if (fabsf(current - target) <= 1e-4f) {
        if (restore)
            owned->active = false;
        return true;
    }

    const struct body_binding *b = &session->bound;
    uint64_t cur_values = 0;
    if (!still_current(s, b) ||
        (ref && (!pointer(s, b->component + 0x68, &cur_values) || cur_values != b->values ||
                 !matches_row(s, b->descriptors + ref->drow * 12u, ref) ||
                 !matches_row(s, b->sorted + ref->trow * 12u, ref)))) {
        bool busy = false;
        session->status.last_status = "binding_changed";
        if (switching(s, &busy) && busy) {
            session->status.switch_busy = true;
            session->status.ped_state = "switch_busy";
        }
        return false;
    }
    if (s->io->write_float(s->pid, address, target) != 0) {
        session->status.last_status = "write_failed";
        return false;
    }
    if (!owned->active)
        owned->baseline = current;
    owned->address = address;
    owned->last = target;
    owned->active = !restore;

    float actual;
    if (!still_current(s, b) || !READ(s, address, actual) || fabsf(actual - target) > 1e-3f) {
        if (restore)
            owned->active = true; /* Retry restore on next tick if game overwrote mid-frame. */
        session->status.last_status = "verification_failed";
        return false;
    }
    ++session->status.apply_count;
    session->status.last_status = restore ? "restored" : "applied";
    return true;
}

/* Read current channel float while preserving captured session baseline across
 * C/V reallocations and per-frame animation jitter so reset/0% always restores. */
static bool sample_float(const struct sample *s, struct body_owned *owned,
                         uint64_t address, float *current) {
    (void)owned;
    return READ(s, address, *current) && __builtin_isfinite(*current);
}

static bool update_size(const struct sample *s, struct body_session *session, int size) {
    struct body_owned *scale = session->scale;
    if (size == 100 && !scale[0].active && !scale[1].active)
        return true;
    const uint64_t addresses[] = {session->bound.ped + 0x5C, session->bound.ped + 0x6C};
    float current[2];
    for (unsigned i = 0; i < 2; ++i)
        if (!sample_float(s, &scale[i], addresses[i], &current[i])) {
            session->status.last_status = "scale_read_failed";
            return false;
        }
    float orig = scale[0].active ? scale[0].baseline : current[0];
    float z = body_scale(orig, size);
    if (size != 100 && (orig <= -1.0f || !__builtin_isfinite(z))) {
        session->status.last_status = "invalid_scale";
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (size == 100 && !scale[i].active)
            continue;
        if (!commit_float(s, session, &scale[i], addresses[i], current[i],
                          size == 100 ? scale[i].baseline : z, size == 100, NULL))
            return false;
    }
    return true;
}

void body_tick(struct body_session *session, const struct body_io *io,
               int pid, uint64_t base, const struct daemon_cfg *cfg) {
    struct body_status *st = &session->status;
    /* Always resolve a fresh binding. A switch or cutscene can leave the
     * edited Lucia resident. Within this process sample_float revalidates
     * each saved baseline by its exact address and last written value. */
    session->bound = (struct body_binding){0};
    if (pid <= 0 || pid != st->game_pid) {
        memset(session->scale, 0, sizeof(session->scale));
        memset(session->fine, 0, sizeof(session->fine));
    }
    *st = (struct body_status){
        .game_pid = pid > 0 ? pid : 0, .ped_state = "waiting_game",
        .last_status = "idle", .apply_count = st->apply_count
    };
    if (pid <= 0 || !user_range(base, BODY_KIND_RVA + 1))
        return;

    const struct sample s = {io, pid, base};
    struct body_binding b;
    if (!resolve(&s, &b, st))
        return;

    struct channel_ref refs[BODY_COUNT][2] = {0};
    if (!channels(&s, &b, st, refs)) {
        st->last_status = "descriptor_error";
        return;
    }
    if (!st->comp_f1) {
        st->last_status = "read_only";
        return;
    }
    if (!still_current(&s, &b)) {
        st->last_status = "binding_changed";
        st->lucia_active = false;
        st->ped_state = "comp_not_ready";
        return;
    }

    session->bound = b;
    st->ped_state = "lucia_ready";
    bool enabled = cfg->body_enabled && !cfg->unhook_and_exit;
    st->last_status = enabled ? "in_sync" : "disabled";
    if (!update_size(&s, session, enabled ? cfg->values.body_size : 100))
        return;
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        if (!(st->avail_mask & (UINT64_C(1) << i)))
            continue;
        int pct = enabled ? cfg->values.fine[i] : 0;
        bool dual = body_descs[i].key_b != 0;
        for (unsigned side = 0; side < (dual ? 2u : 1u); ++side) {
            struct channel_ref *ref = &refs[i][side];
            struct body_owned *owned = &session->fine[i][side];
            bool restore = !pct || (dual && (side == 0 ? pct < 0 : pct > 0));
            if (restore && !owned->active)
                continue;
            uint64_t address = b.values + 4u * ref->index;
            float current;
            if (!sample_float(&s, owned, address, &current)) {
                st->last_status = "channel_read_failed";
                return;
            }
            if (restore && !owned->active)
                continue;
            float baseline = owned->active ? owned->baseline : current;
            float target = body_target(baseline, pct, dual, side);
            if (!commit_float(&s, session, owned, address, current, target, restore, ref) &&
                !still_current(&s, &b))
                return;
        }
    }
}
