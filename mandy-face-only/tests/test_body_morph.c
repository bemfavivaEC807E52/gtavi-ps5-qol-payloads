/* Host-only tests. All memory fixtures are local, and HTTP requests stay in process. */
#include "body_morph.h"
#include "body_http.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { \
    if (!(test)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #test); \
        exit(EXIT_FAILURE); \
    } \
} while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Independent reference from docs/BODY_MORPH_RE.md section 2.4. */
static const struct {
    uint32_t a, b;
    int group, min_pct;
} reference[] = {
    {0xFBC18785, 0x47164EB7, 0, -100}, /* F00 */
    {0xF8CA1901,          0, 1,  -50}, /* F01 */
    {0x377B0101, 0x48F90678, 2, -100}, /* F02 */
    {0xF9BC636E, 0x12B6DD5F, 2, -100}, /* F03 */
    {0xB3E7142F, 0x36C800C8, 2, -100}, /* F04 */
    {0x8A7D0C78, 0xB2EFCB7F, 2, -100}, /* F05 */
    {0xF9DC7B4C, 0xC7717EDF, 2, -100}, /* F06 */
    {0xA064C82B, 0x9B89A2B0, 2, -100}, /* F07 */
    {0xEFC858C0, 0x74A5940E, 0, -100}, /* F08 */
    {0x860A629A,          0, 1,  -50}, /* F09 */
    {0xA1AEDE2A,          0, 2,  -50}, /* F10 */
    {0xB0C81E7F, 0x9FFEC641, 0, -100}, /* F11 */
    {0x3F088CD7,          0, 1,  -50}, /* F12 */
    {0x0978BF99, 0x596B89F1, 0, -100}, /* F13 */
    {0xFC1AAED3,          0, 1,  -50}, /* F14 */
    {0x6C83D62B,          0, 2,  -50}, /* F15 */
    {0xA64A2B22, 0xEE16A69C, 2, -100}, /* F16 */
    {0xB65F7951, 0x1D70BFC2, 0, -100}, /* F17 */
    {0x2267FEEB,          0, 1,  -50}, /* F18 */
    {0x5A502AE2,          0, 2,  -50}, /* F19 */
    {0x525A6395, 0x7636CA63, 0, -100}, /* F20 */
    {0x9E37DC2E,          0, 1,  -50}, /* F21 */
    {0x4C92B04A, 0xB3925C52, 0, -100}, /* F22 */
    {0x798AA11F,          0, 1,  -50}, /* F23 */
    {0x6D8264CA, 0xFB039566, 0, -100}, /* F24 */
    {0xAB82DA7B,          0, 1,  -50}, /* F25 */
    {0xC8A41369, 0x5A7029E5, 0, -100}, /* F26 */
    {0x37657A6B,          0, 1,  -50}, /* F27 */
    {0xC0FD5915,          0, 1,  -50}, /* F28 */
    {0xA981E727,          0, 1,  -50}, /* F29 */
    {0x7E5F130B, 0x49C5AC98, 0, -100}, /* F30 */
    {0x33C4E1EA,          0, 1,  -50}, /* F31 */
    {0x722B3991, 0xE79422CF, 0, -100}, /* F32 */
    {0x083E8443,          0, 1,  -50}, /* F33 */
    {0x334633C1, 0xEFC4DBFF, 0, -100}, /* F34 */
    {0x97D111CF,          0, 1,  -50}, /* F35 */
};

static void test_descriptors(void) {
    int counts[3] = {0};
    _Static_assert(COUNT(reference) == 36, "incomplete reference table");
    for (unsigned i = 0; i < COUNT(reference); ++i) {
        const struct body_desc *d = &body_descs[i];
        CHECK(d->key_a == reference[i].a);
        CHECK(d->key_b == reference[i].b);
        CHECK(d->group == reference[i].group);
        CHECK(d->min_pct == reference[i].min_pct && d->max_pct == 150);
        ++counts[d->group];
    }
    CHECK(counts[0] == 12 && counts[1] == 14 && counts[2] == 10);
}

static bool near_value(float actual, float expected) {
    return fabsf(actual - expected) < 1e-6f;
}

static void test_math(void) {
    CHECK(near_value(body_target(0.1f, -35, false, 0), -0.25f));
    CHECK(near_value(body_target(0.1f, -35, true, 0), 0.1f));
    CHECK(near_value(body_target(0.2f, -35, true, 1), 0.55f));
    CHECK(near_value(body_target(0.1f, 37, true, 0), 0.47f));
    CHECK(near_value(body_target(0.2f, 37, true, 1), 0.2f));
    CHECK(body_target(-0.3f, -50, false, 0) == -0.5f);
    CHECK(body_target(1.2f, 150, true, 0) == 1.5f);
    CHECK(body_target(1.8f, 0, true, 0) == 1.8f);
    CHECK(body_target(-0.6f, 0, false, 0) == -0.6f);
    CHECK(near_value(body_scale(-0.1f, 100), -0.1f));
    CHECK(near_value(body_scale(-0.1f, 150), 0.35f));
    CHECK(near_value(body_scale(-0.1f, 200), 0.8f));
    CHECK(near_value(body_scale(-0.1f, 75), -0.1f));
    CHECK(near_value(body_scale(-0.1f, 230), 0.8f));
}

static void check_unchanged(const struct daemon_cfg *a, const struct daemon_cfg *b) {
    CHECK(a->enabled == b->enabled && a->notify == b->notify);
    CHECK(a->unhook_and_exit == b->unhook_and_exit && strcmp(a->log_path, b->log_path) == 0);
    CHECK(a->body_enabled == b->body_enabled && a->body_lan == b->body_lan);
    CHECK(a->body_port == b->body_port && a->values.body_size == b->values.body_size);
    CHECK(a->values.body_muscle == b->values.body_muscle && a->values.body_fat == b->values.body_fat);
    CHECK(memcmp(a->values.fine, b->values.fine, sizeof(a->values.fine)) == 0);
}

static void test_config(void) {
    struct daemon_cfg cfg, copy;
    body_config_defaults(&cfg);
    CHECK(body_config_valid(&cfg));
    CHECK(cfg.enabled == 1 && cfg.notify == 1 && !cfg.unhook_and_exit);
    CHECK(cfg.body_enabled == 0 && cfg.body_lan == 1 && cfg.body_port == 47999);
    CHECK(cfg.values.body_size == 100 && !cfg.values.body_fat && !cfg.values.body_muscle);
    for (unsigned i = 0; i < BODY_COUNT; ++i)
        CHECK(cfg.values.fine[i] == 0);

    const char legacy[] = "# v1.1.0\r\nenabled=0\r\nnotify=0\r\nlog=/data/mandy-face/old.log\r\n";
    CHECK(body_config_parse(&cfg, legacy, sizeof(legacy) - 1));
    CHECK(!cfg.enabled && !cfg.notify && !cfg.body_enabled && cfg.body_lan);
    CHECK(strcmp(cfg.log_path, "/data/mandy-face/old.log") == 0);

    const char annotated[] =
        "\xef\xbb\xbf[mandy]\r\n \t\r\n  ; enabled=1\r\n# notify=1\r\n"
        "enabled=0 # face off\r\nnotify=0# quiet\r\nmy_note=keep this = text\r\n"
        "log=/data/mandy-face/old#1.log # custom log\r\n"
        "body_enabled=1 ; live\r\nbody_fat=24 # group\r\nF00=-12# override";
    CHECK(body_config_parse(&cfg, annotated, sizeof(annotated) - 1) == BODY_CONFIG_LOADED);
    CHECK(!cfg.enabled && !cfg.notify && cfg.body_enabled);
    CHECK(!strcmp(cfg.log_path, "/data/mandy-face/old#1.log"));
    CHECK(cfg.values.body_fat == 24 && cfg.values.fine[8] == 24 && cfg.values.fine[0] == -12);
    const char notes[] = "\r\n[legacy]\nmy_key=42\n# body_size=190\n; enabled=1\n";
    copy = cfg;
    CHECK(body_config_parse(&copy, notes, sizeof(notes) - 1) == BODY_CONFIG_IGNORED);
    check_unchanged(&cfg, &copy);

    const char custom[] = "enabled=1\nnotify=0\nunhook_and_exit=0\nlog_path=/data/mandy-face/new.log\n"
                          "body_enabled = 1\nbody_lan=0\nbody_port=65535\nbody_size=137\n"
                          "f00=0\nf35=23\nbody_fat=-87\nbody_muscle=-40\nf02=150\n";
    CHECK(body_config_parse(&cfg, custom, sizeof(custom) - 1));
    CHECK(cfg.enabled && !cfg.notify && cfg.body_enabled && !cfg.body_lan && cfg.body_port == 65535);
    CHECK(strcmp(cfg.log_path, "/data/mandy-face/new.log") == 0);
    CHECK(cfg.values.body_size == 137 && cfg.values.body_muscle == -40 && cfg.values.body_fat == -87);
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        int val = reference[i].group == 0 ? -87 : reference[i].group == 1 ? -40 : 0;
        if (i == 0) val = 0;
        if (i == 2) val = 150;
        if (i == 35) val = 23;
        CHECK(cfg.values.fine[i] == val);
    }

    char text[BODY_CONFIG_CAP];
    CHECK(body_config_format(&cfg, text, 8) == 0);
    size_t n = body_config_format(&cfg, text, sizeof(text));
    CHECK(n > 0 && n < sizeof(text) && text[n] == '\0' && strlen(text) == n);
    body_config_defaults(&copy);
    CHECK(body_config_parse(&copy, text, n));
    check_unchanged(&cfg, &copy);
    static const char *bad[] = {
        "enabled=0\nbody_port=1023", "body_port=65536", "body_size=99", "body_size=201",
        "body_enabled=2", "body_lan=-1", "body_fat=-101", "body_fat=121", "body_muscle=-41",
        "body_muscle=121", "f00=151", "f01=-51", "f35=1.0", "f36=1", "f0=0", "f00=",
        "body_size=150px", "body_size=99999999999999999999", "body_fat", "notify=maybe",
        "f00=42\nf00=24", "enabled=1\nunhook_and_exit=2",
        "[mandy]\nenabled=0 # off\nbody_size=201 # too large",
        "enabled=0\nbody_enabled=1\nf02=-12.5 # integer only", "enabled=0\nbody_size",
        "unknown=ignored\nenabled=0\nf35= # empty", "enabled=0\nf00=24 # ok\nF00=13",
        "enabled=0\nbody_port=47999x # malformed", "enabled=0\nbody_fat=101\nf35=-51 # invalid",
        "enabled=0\nf02 # missing value", "enabled=0\nf0=24", "enabled=0\nf36=10"
    };
    for (unsigned i = 0; i < COUNT(bad); ++i) {
        if (body_config_parse(&copy, bad[i], strlen(bad[i]))) {
            fprintf(stderr, "accepted invalid config: %s\n", bad[i]);
            exit(EXIT_FAILURE);
        }
        check_unchanged(&cfg, &copy);
    }
    const char hidden[] = "enabled=0\0body_size=500";
    CHECK(!body_config_parse(&copy, hidden, sizeof(hidden) - 1));
    check_unchanged(&cfg, &copy);
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        copy = cfg;
        copy.values.fine[i] = reference[i].min_pct;
        CHECK(body_config_valid(&copy));
        --copy.values.fine[i];
        CHECK(!body_config_valid(&copy));
        copy.values.fine[i] = 150;
        CHECK(body_config_valid(&copy));
        ++copy.values.fine[i];
        CHECK(!body_config_valid(&copy));
    }
}

/* The fake game's sparse address space. No host or device address is dereferenced. */
enum {
    IMAGE = 0x400000,
    PLAYER = IMAGE + 0x0DCDBCB0, SWITCH = IMAGE + 0x0C160120,
    TABLE = IMAGE + 0x0C31F340, POOL = IMAGE + 0x0DCECE80,
    KIND = IMAGE + 0x0E67DAC8, SWAP = IMAGE + 0x0113C28C,
    PED = 0x20000000, MODEL = PED + 0x400, MAP = PED + 0x800,
    COMP = PED + 0xC00, TABLE_DATA = PED + 0x1000, GROUPS = PED + 0x1400,
    OWNER = GROUPS + 0x1710 + 0x10 + 13 * 0x170,
    POOL_DATA = PED + 0x5000, META = PED + 0x5200,
    DESC = PED + 0x5400, SORT = PED + 0x5800, SORT_DATA = PED + 0x5900,
    VALUES = PED + 0x6000, ALT_VALUES = PED + 0x6200
};
struct channel {
    uint32_t key, domain;
    uint16_t aux, index;
};
_Static_assert(sizeof(struct channel) == 12, "unexpected record layout");
static const uint64_t all_channels = (UINT64_C(1) << 36) - 1;
static struct {
    uint64_t player, table, pool;
    uint8_t switches[0x300], kind, swap[5], ram[0x7000];
    unsigned writes, value_reads;
    bool switch_on_read;
    struct body_session session;
    struct daemon_cfg cfg;
} game;

/* Store addresses and values as raw bytes to allow packed, unaligned reads. */
static void store_u64(uint32_t address, uint64_t value) {
    memcpy(&game.ram[address - PED], &value, sizeof(value));
}

static void store_u32(uint32_t address, uint32_t value) {
    memcpy(&game.ram[address - PED], &value, sizeof(value));
}

static void store_float(uint32_t address, float value) {
    memcpy(&game.ram[address - PED], &value, sizeof(value));
}

static float get_float(uint32_t address) {
    float f;
    memcpy(&f, &game.ram[address - PED], sizeof(f));
    return f;
}

static int fixture_read(int pid, uint64_t address, void *out, size_t len) {
    const struct region { uint64_t address; const void *bytes; size_t length; } regions[] = {
        {PLAYER, &game.player, sizeof(game.player)}, {TABLE, &game.table, sizeof(game.table)},
        {POOL, &game.pool, sizeof(game.pool)}, {KIND, &game.kind, 1},
        {SWAP, game.swap, sizeof(game.swap)}, {SWITCH, game.switches, sizeof(game.switches)},
        {PED, game.ram, sizeof(game.ram)}
    };
    CHECK(pid > 0);
    for (unsigned i = 0; i < COUNT(regions); ++i) {
        const struct region *r = &regions[i];
        if (len > r->length || address - r->address > r->length - len)
            continue;
        memcpy(out, (const uint8_t *)r->bytes + (address - r->address), len);
        if ((address >= VALUES && address < ALT_VALUES + 512) ||
            address == PED + 0x5C || address == PED + 0x6C) {
            ++game.value_reads;
            if (game.switch_on_read)
                game.switches[0x48] = 1;
        }
        return 0;
    }
    return -1;
}

static int fixture_write(int pid, uint64_t address, float value) {
    CHECK(pid > 0 && address % 4 == 0);
    CHECK(address == PED + 0x5C || address == PED + 0x6C ||
          (address >= VALUES && address < ALT_VALUES + 512));
    ++game.writes;
    store_float((uint32_t)address, value);
    return 0;
}

static void tick_pid(int pid) {
    static const struct body_io io = {fixture_read, fixture_write};
    body_tick(&game.session, &io, pid, IMAGE, &game.cfg);
}

static void tick(void) {
    tick_pid(114);
}

static int compare_key(const void *left, const void *right) {
    const struct channel *a = left, *b = right;
    if (a->domain != b->domain)
        return a->domain > b->domain ? 1 : -1;
    return (a->key > b->key) - (a->key < b->key);
}

static void init_game(void) {
    memset(&game, 0, sizeof(game));
    body_config_defaults(&game.cfg);
    game.cfg.body_enabled = 1;
    game.player = PED;
    game.table = TABLE_DATA;
    game.pool = POOL_DATA;
    game.kind = 7;
    memcpy(game.swap, "\xE8\x0F\x21\x00\x00", sizeof(game.swap));
    store_u64(PED + 0x20, MODEL);
    store_u64(MODEL + 0x60, UINT64_C(0x6B13B6B43F959856));
    store_u32(PED + 0x9C, 0x00460005);
    store_float(PED + 0x5C, -0.1f);
    store_float(PED + 0x6C, 0.2f);

    /* Second group, nonzero slot, generation 1 at actor index 5. */
    store_u32(TABLE_DATA + 0x148, 2);
    store_u64(TABLE_DATA + 0x150, GROUPS);
    memset(&game.ram[GROUPS - PED], 0x80, 16);
    memset(&game.ram[GROUPS - PED + 0x1710], 0x80, 16);
    game.ram[GROUPS - PED + 0x1710 + 13] = 9;
    store_u32(OWNER + 8, 0x20005);
    store_u32(OWNER + 0x14, 0xD058819F);
    store_u64(POOL_DATA, PED - 5 * 0x1000);
    store_u32(POOL_DATA + 8, 0x1000);
    store_u64(POOL_DATA + 0x20, META);
    store_u32(POOL_DATA + 0x28, 0x80000000);
    store_u32(META + 5 * 4, 0x80020000);

    store_u64(PED + 0xD8, MAP);
    game.ram[MAP - PED + 0xC0 + game.kind] = 3;
    store_u64(MAP + 0x10 + 3 * 8, COMP);
    game.ram[COMP - PED + 0xF0] = 1;
    game.ram[COMP - PED + 0xF1] = 1;
    store_u64(COMP + 0x20, DESC);
    store_u64(COMP + 0x68, VALUES);
    store_u64(COMP + 0x70, SORT);
    store_u64(SORT, SORT_DATA);

    /* Distinct order in the two tables. The index is neither key rank nor aux. */
    struct channel channels[2 * BODY_COUNT];
    unsigned n = 0;
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        channels[n++] = (struct channel){reference[i].a, 0x2DEEFADD, 110, 2*i};
        channels[n++] = reference[i].b
            ? (struct channel){reference[i].b, 0x2DEEFADD, 111, 2*i+1}
            : (struct channel){reference[i].a, 0x2DEEFADC, 111, 2*i+1};
    }
    store_u32(COMP + 0x50, n);
    store_u32(SORT + 0x30, n);
    memcpy(&game.ram[DESC - PED], channels, n * sizeof(*channels));
    qsort(channels, n, sizeof(*channels), compare_key);
    memcpy(&game.ram[SORT_DATA - PED], channels, n * sizeof(*channels));
}

static void test_gates(void) {
    const uint64_t excluded[] = {UINT64_C(0xFBF1DAE41545B75D), UINT64_C(0x95460BFDB3907738), 17};
    for (unsigned i = 0; i < COUNT(excluded); ++i) {
        init_game();
        game.cfg.values.body_size = 137;
        game.cfg.values.fine[0] = 40;
        store_u64(MODEL + 0x60, excluded[i]);
        tick();
        CHECK(strcmp(game.session.status.ped_state, "not_lucia") == 0);
        CHECK(!game.session.status.lucia_active && !game.writes && !game.value_reads);
    }
    const unsigned sel[] = {0x10, 0x10, 0x10, 0x150, 0x1C0, 0x290, 0x10};
    for (unsigned i = 0; i < COUNT(sel); ++i) {
        init_game();
        game.cfg.values.body_size = 133;
        game.switches[0] = (uint8_t)i;
        game.switches[sel[i] + 0x38] = 1;
        tick();
        CHECK(game.session.status.switch_busy && !game.writes && !game.value_reads);
        CHECK(strcmp(game.session.status.ped_state, "switch_busy") == 0);
    }
    init_game();
    game.cfg.values.body_size = 120;
    game.swap[4] = 1;
    tick();
    CHECK(game.session.status.fullswap_conflict && !game.writes && !game.value_reads);
    CHECK(strcmp(game.session.status.ped_state, "fullswap_conflict") == 0);

    init_game();
    game.cfg.values.body_size = 125;
    store_u32(OWNER + 0x14, 0x072B3FF4);
    tick();
    CHECK(strcmp(game.session.status.ped_state, "not_lucia") == 0);
    CHECK(!game.value_reads && !game.writes);
    store_u32(OWNER + 0x14, 0xD058819F);
    store_u32(META + 5 * 4, 0x80040000); /* recycled compact handle */
    tick();
    CHECK(!game.value_reads && !game.writes);
    game.player = UINT64_C(0x800000000000);
    tick();
    CHECK(!game.value_reads && !game.writes);

    init_game();
    game.cfg.values.fine[0] = 30;
    game.ram[COMP - PED + 0xF0] = 0;
    tick();
    CHECK(!game.writes && !game.value_reads);
    game.ram[COMP - PED + 0xF0] = 1;
    game.ram[COMP - PED + 0xF1] = 0;
    tick();
    const struct body_status *s = &game.session.status;
    CHECK(strcmp(s->ped_state, "fastpath_unavailable") == 0);
    CHECK(!game.writes && s->resolved_channels == 36 && !s->avail_mask);
    CHECK(s->comp_f0 == 1 && !s->comp_f1 && s->component == COMP && s->descriptor_count > 36);
    game.ram[COMP - PED + 0xF1] = 1;
    store_u32(SORT + 0x30, 0x2000);
    tick();
    CHECK(!game.writes);
    store_u32(SORT + 0x30, 2 * BODY_COUNT);
    store_u32(COMP + 0x50, 0x1000);
    tick();
    CHECK(!game.writes);

    init_game();
    game.cfg.values.fine[0] = 30;
    game.switch_on_read = true;
    tick();
    CHECK(game.value_reads && !game.writes); /* switch between sampling and commit */
}


static void test_lookup(void) {
    init_game();
    struct body_status *s = &game.session.status;
    tick();
    CHECK(s->lucia_active && strcmp(s->ped_state, "lucia_ready") == 0);
    CHECK(s->story_key == 0xD058819F && s->model_guid == UINT64_C(0x6B13B6B43F959856));
    CHECK(s->resolved_channels == 36 && s->avail_mask == all_channels && !game.writes);

    /* F00-B disagrees with the sorted table, F35-A has the wrong domain.
       F01-A still resolves and must select index 2, not the lookalike at 3. */
    store_u32(DESC + 12 + 8, (71u << 16) | 111u);
    store_u32(DESC + 70 * 12 + 4, 0x2DEEFADC);
    game.cfg.values.fine[0] = -25;
    game.cfg.values.fine[35] = 33;
    game.cfg.values.fine[1] = 15;
    tick();
    CHECK(s->avail_mask == (all_channels ^ 1 ^ (UINT64_C(1) << 35)));
    CHECK(game.writes == 1 && near_value(get_float(VALUES + 8), 0.15f));
    CHECK(get_float(VALUES + 12) == 0.0f);
}

static void test_apply_and_restore(void) {
    init_game();
    struct body_values *v = &game.cfg.values;
    store_float(VALUES, 0.15f);
    store_float(VALUES + 4, 0.5f);
    v->fine[0] = -20;
    v->body_size = 150;
    tick();
    CHECK(game.writes == 3);
    CHECK(near_value(get_float(VALUES), 0.15f) && near_value(get_float(VALUES + 4), 0.7f));
    CHECK(near_value(get_float(PED + 0x5C), 0.35f) && near_value(get_float(PED + 0x6C), 0.35f));
    tick();
    CHECK(game.writes == 3); /* repeated ticks must not accumulate */
    v->fine[0] = 30;
    v->body_size = 100;
    tick();
    CHECK(near_value(get_float(VALUES), 0.45f) && get_float(VALUES + 4) == 0.5f);
    CHECK(get_float(PED + 0x5C) == -0.1f && get_float(PED + 0x6C) == 0.2f);
    v->fine[1] = 20;
    v->body_size = 200;
    tick();
    store_float(VALUES + 8, 0.73f); /* frame jitter / transient write must not abandon restore */
    game.cfg.body_enabled = 0;
    tick();
    CHECK(get_float(VALUES) == 0.15f && get_float(VALUES + 8) == 0.0f);
    CHECK(get_float(PED + 0x5C) == -0.1f && get_float(PED + 0x6C) == 0.2f);

    init_game();
    game.cfg.values.fine[0] = 25;
    tick();
    CHECK(get_float(VALUES) == 0.25f);
    /* Live C/V reallocation carries over the modified float; keep baseline & restore cleanly. */
    store_float(ALT_VALUES, 0.25f);
    store_u64(COMP + 0x68, ALT_VALUES);
    tick();
    CHECK(get_float(ALT_VALUES) == 0.25f && get_float(VALUES) == 0.25f);
    game.cfg.body_enabled = 0;
    tick();
    CHECK(get_float(ALT_VALUES) == 0.0f && get_float(VALUES) == 0.25f);

    init_game();
    game.cfg.values.fine[0] = 25;
    tick();
    store_u32(PED + 0x9C, 0x00860005);
    store_u32(OWNER + 8, 0x40005);
    store_u32(META + 5 * 4, 0x80040000);
    store_float(VALUES, 0.25f);
    tick();
    CHECK(get_float(VALUES) == 0.25f);
    unsigned writes = game.writes;
    game.player = 0;
    game.cfg.body_enabled = 0;
    tick();
    CHECK(game.writes == writes && get_float(VALUES) == 0.25f);
}

static void test_player_round_trip(void) {
    enum { JASON = PED + 0x6800, JASON_MODEL = PED + 0x6C00, F02_A = VALUES + 16 };
    for (unsigned reset = 0; reset < 2; ++reset) {
        init_game();
        store_u64(JASON + 0x20, JASON_MODEL);
        store_u64(JASON_MODEL + 0x60, UINT64_C(0xFBF1DAE41545B75D));
        game.cfg.values.fine[2] = 25;
        game.cfg.values.body_size = 150;
        tick();
        CHECK(game.writes == 3);

        /* The inactive Lucia instance stays resident across all three gaps. */
        const uint64_t players[] = {JASON, 0, PED};
        for (unsigned i = 0; i < COUNT(players); ++i) {
            unsigned reads = game.value_reads;
            game.player = players[i];
            if (game.player == PED) /* cutscene model on the same ped */
                store_u64(MODEL + 0x60, UINT64_C(0x95460BFDB3907738));
            tick();
            CHECK(!game.session.status.lucia_active && !game.session.bound.ped);
            CHECK(game.value_reads == reads && game.writes == 3);
            game.player = PED;
            store_u64(MODEL + 0x60, BODY_LUCIA_GUID);
            tick();
            CHECK(game.session.status.lucia_active);
            CHECK(get_float(F02_A) == 0.25f);
            CHECK(near_value(get_float(PED + 0x5C), 0.35f));
            CHECK(near_value(get_float(PED + 0x6C), 0.35f));
            CHECK(game.writes == 3);
        }
        if (reset)
            body_values_reset(&game.cfg.values);
        else
            game.cfg.body_enabled = 0;
        tick();
        CHECK(get_float(F02_A) == 0.0f);
        CHECK(get_float(PED + 0x5C) == -0.1f && get_float(PED + 0x6C) == 0.2f);
        CHECK(game.writes == 6);
        tick();
        CHECK(game.writes == 6);
    }

    /* The same virtual addresses and bytes in a new process are not ours. */
    init_game();
    game.cfg.values.fine[2] = 25;
    game.cfg.values.body_size = 150;
    tick();
    game.player = 0;
    tick();
    game.player = PED;
    game.cfg.body_enabled = 0;
    tick_pid(115);
    CHECK(game.session.status.lucia_active);
    CHECK(game.writes == 3 && get_float(F02_A) == 0.25f);
    CHECK(near_value(get_float(PED + 0x5C), 0.35f) && near_value(get_float(PED + 0x6C), 0.35f));
}

static void test_rebind_and_ownership(void) {
    init_game();
    game.cfg.values.fine[2] = 25;
    game.cfg.values.body_size = 135;
    tick();
    CHECK(game.writes == 3 && game.session.status.apply_count == 3);
    /* Float noise below the write threshold must not compound a slider. */
    store_float(VALUES + 16, 0.250001f);
    tick();
    CHECK(game.writes == 3);
    /* Live rebind with a new D0 preserves session baseline and never compounds. */
    memcpy(game.ram + (DESC - PED) + 0x1000, game.ram + (DESC - PED), 72 * 12);
    store_u64(COMP + 0x20, DESC + 0x1000);
    store_float(VALUES + 16, 0.375f);
    tick();
    CHECK(get_float(VALUES + 16) == 0.25f && game.writes == 4);
    store_float(PED + 0x6C, 0.77f);
    game.cfg.unhook_and_exit = 1;
    tick();
    CHECK(get_float(PED + 0x5C) == -0.1f && get_float(PED + 0x6C) == 0.2f);
    CHECK(get_float(VALUES + 16) == 0.0f && game.writes == 7);

    init_game();
    game.cfg.values.fine[1] = 25;
    game.table = 0;
    tick();
    CHECK(!game.writes && !game.value_reads);
    game.table = TABLE_DATA;
    store_u64(MODEL + 0x60, UINT64_C(0x95460BFDB3907738));
    game.swap[0] = 0;
    tick();
    CHECK(!game.value_reads && game.session.status.fullswap_conflict);

    init_game();
    game.cfg.values.fine[1] = 25;
    store_u32(SORT_DATA, UINT32_MAX);
    store_u32(SORT_DATA + 4, UINT32_MAX);
    tick();
    CHECK(!game.writes && !game.session.status.avail_mask);
    CHECK(!strcmp(game.session.status.last_status, "descriptor_error"));
}

static bool dirty, save_ok;
static unsigned saves;
static bool fake_save(void) {
    ++saves;
    return save_ok;
}

static const struct body_http_api api = {
    .cfg = &game.cfg, .status = &game.session.status,
    .dirty = &dirty, .save = fake_save, .apply = tick
};
static struct body_http_response response;

static int request(const char *raw) {
    return body_http_handle(raw, strlen(raw), &api, &response);
}

static int post(const char *target, const char *payload) {
    char packet[BODY_HTTP_LIMIT + 1];
    int n = snprintf(packet, sizeof(packet),
                     "POST %s HTTP/1.1\r\nHost: 127.0.0.1:47999\r\n"
                     "Origin: http://127.0.0.1:47999\r\nContent-Type: application/json; charset=utf-8\r\n"
                     "Content-Length: %zu\r\n\r\n%s", target, strlen(payload), payload);
    CHECK(n > 0 && (size_t)n < sizeof(packet));
    return body_http_handle(packet, (size_t)n, &api, &response);
}

#define HTTP_HOST " HTTP/1.1\r\nHost: 127.0.0.1:47999\r\n"

static void test_http(void) {
    init_game();
    tick();
    CHECK(request("GET /" HTTP_HOST "\r\n") == 200);
    CHECK(strcmp(response.content_type, "text/html; charset=utf-8") == 0 && response.length);
    CHECK(request("GET /api/status" HTTP_HOST "\r\n") == 200);
    CHECK(strstr(response.content_type, "application/json") && response.length == strlen(response.body));
    const char *status_keys[] = {
        "\"version\":\"1.2.1\"", "\"face_enabled\":true", "\"body_enabled\":true", "\"body_lan\":true",
        "\"game_pid\":114", "\"lucia_active\":true", "\"ped_state\":\"lucia_ready\"",
        "\"model_guid\":\"0x6B13B6B43F959856\"", "\"story_key\":\"0xD058819F\"",
        "\"switch_busy\":false", "\"fullswap_conflict\":false", "\"comp_f0\":1", "\"comp_f1\":1",
        "\"resolved_channels\":36", "\"missing_channels\":0", "\"apply_count\":", "\"last_status\":",
        "\"config_dirty\":false", "\"values\":{", "\"body_size\":100", "\"body_fat\":0",
        "\"body_muscle\":0", "\"avail_mask_lo\":\"0xFFFFFFFF\"", "\"avail_mask_hi\":\"0x0000000F\""
    };
    for (unsigned i = 0; i < COUNT(status_keys); ++i)
        CHECK(strstr(response.body, status_keys[i]));
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        char key[16];
        snprintf(key, sizeof(key), "\"f%02u\":0", i);
        CHECK(strstr(response.body, key));
    }

    CHECK(post("/api/body", "{\"body_enabled\":true,\"body_size\":150,\"body_fat\":25,"
                             "\"f00\":13,\"body_muscle\":-32,\"propagate_groups\":true}") == 200);
    CHECK(dirty && strstr(response.body, "\"config_dirty\":true"));
    CHECK(near_value(get_float(PED + 0x5C), 0.35f));
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        int value = reference[i].group == 0 ? 25 : reference[i].group == 1 ? -32 : 0;
        if (i == 0) value = 13;
        CHECK(game.cfg.values.fine[i] == value);
        CHECK(near_value(get_float(VALUES + i * 8), value / 100.0f));
    }
    CHECK(post("/api/body", "{\"body_fat\":25,\"propagate_groups\":true}") == 200);
    CHECK(game.cfg.values.fine[0] == 13);
    CHECK(post("/api/body", "{\"body_fat\":71,\"propagate_groups\":false}") == 200);
    CHECK(game.cfg.values.fine[8] == 25);
    CHECK(post("/api/face", "{\"enabled\":0}") == 200);
    CHECK(!game.cfg.enabled && game.cfg.body_enabled && dirty);
    CHECK(post("/api/save", "{}") == 500 && saves == 1 && dirty);
    save_ok = true;
    CHECK(post("/api/save", "{}") == 200 && saves == 2 && !dirty);
    CHECK(post("/api/reset", "{}") == 200 && dirty);
    CHECK(game.cfg.values.body_size == 100 && !game.cfg.values.body_fat && !game.cfg.values.body_muscle);
    CHECK(get_float(PED + 0x5C) == -0.1f && get_float(PED + 0x6C) == 0.2f);
    for (unsigned i = 0; i < BODY_COUNT; ++i) {
        CHECK(!game.cfg.values.fine[i]);
        CHECK(get_float(VALUES + i * 8) == 0.0f);
    }
    CHECK(post("/api/body", "{\"f35\":49}") == 200 && near_value(get_float(VALUES + 280), 0.49f));
    CHECK(post("/api/body", "{\"body_enabled\":0}") == 200 && get_float(VALUES + 280) == 0.0f);
}

static void test_http_errors(void) {
    init_game();
    dirty = false;
    const struct daemon_cfg before = game.cfg;
    static const char *invalid[] = {
        "null", "[]", "{\"body_enabled\":2}", "{\"body_port\":9000}", "{\"body_lan\":0}",
        "{\"f01\":-51}", "{\"f00\":-101}", "{\"f35\":151}", "{\"f36\":0}", "{\"f1\":0}",
        "{\"f00\":+1}", "{\"f00\":01}", "{\"f00\":0.5}", "{\"f00\":1e2}", "{\"f00\":\"1\"}",
        "{\"body_size\":120,\"f00\":42,\"body_fat\":-101}", "{\"body_size\":999999999999999999}",
        "{\"f00\":1,\"f00\":2}", "{\"f00\":1,}", "{\"f00\":0}garbage", "{\"f00\":1",
        "{\"body_muscle\":10,\"propagate_groups\":1}", "{\"log_path\":\"bad\"}"
    };
    for (unsigned i = 0; i < COUNT(invalid); ++i) {
        CHECK(post("/api/body", invalid[i]) == 400);
        check_unchanged(&game.cfg, &before);
    }
    CHECK(post("/api/face", "{\"enabled\":2}") == 400);
    CHECK(post("/api/face", "{}") == 400);
    CHECK(post("/api/reset", "{\"enabled\":1}") == 400);
    CHECK(post("/api/save", "{\"path\":\"bad\"}") == 400);
    CHECK(post("/api/status", "{}") == 405);
    CHECK(request("GET /api/body" HTTP_HOST "\r\n") == 405);
    CHECK(request("GET /api/other" HTTP_HOST "\r\n") == 404);
    CHECK(request("GET /api/status" HTTP_HOST) == 0);
    CHECK(request("POST /api/reset" HTTP_HOST "Content-Type: application/json\r\n"
                  "Content-Length: 2\r\n\r\n{") == 0);
    CHECK(request("POST /api/reset" HTTP_HOST "Content-Type: application/json\r\n"
                  "Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}") == 400);
    CHECK(request("POST /api/save" HTTP_HOST "Origin: http://other\r\n"
                  "Content-Type: application/json\r\nContent-Length: 2\r\n\r\n{}") == 403);
    char large[BODY_HTTP_LIMIT + 1];
    memset(large, 'A', sizeof(large));
    CHECK(body_http_handle(large, sizeof(large), &api, &response) == 413);
    CHECK(!dirty && !game.writes);
    check_unchanged(&game.cfg, &before);
}

int main(void) {
    test_descriptors();
    test_math();
    test_config();
    test_gates();
    test_lookup();
    test_apply_and_restore();
    test_player_round_trip();
    test_rebind_and_ownership();
    test_http();
    test_http_errors();
    puts("body_morph host tests passed (36 descriptors, config, gates, lifecycle, HTTP)");
    return 0;
}

