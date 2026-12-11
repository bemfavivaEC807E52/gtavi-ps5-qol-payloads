/* Base PS5, PPSA38500 01.002.001 — Zero-ptrace .text cave graphics preset unlocker. */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#include "preset_layout.h"
#include "cave_apply.h"

#define DIR_PATH      "/data/gfx-unlock"
#define CONFIG_PATH   DIR_PATH "/config.txt"
#define LOCK_PATH     DIR_PATH "/daemon.lock"
#define PID_PATH      DIR_PATH "/daemon.pid"
#define LOG_PATH      DIR_PATH "/payload.log"
#define LOG_PREV_PATH DIR_PATH "/payload.prev.log"
#define OVERLAY_PATH  "/data/homebrew/backports/PPSA38500"

#define AUTHID_DEBUGGER        UINT64_C(0x4800000000010003)
#define LOG_LIMIT              (128 * 1024)
#define STOCK                  (-1)
#define IMAGE_WAIT_ATTEMPTS    500
#define IMAGE_WAIT_STEP_MS     50
#define READBACK_INTERVAL_MS   5000

int sceKernelGetAppInfo(pid_t pid, void *info);

enum field_kind { QUALITY, RT_QUALITY, BOOLEAN };
struct field { const char *key; unsigned offset, width, stock; enum field_kind kind; };
static const struct field fields[] = {
#define FIELD(key, hash, member, offset, width, stock, kind) { #key, offset, width, stock, kind },
#include "preset_fields.def"
#undef FIELD
};
#define COUNT (sizeof(fields) / sizeof(fields[0]))

_Static_assert(COUNT == GFX_FIELD_COUNT, "Field count must match GFX_FIELD_COUNT");
_Static_assert(sizeof(struct gfx_bss_entry) == 16, "gfx_bss_entry must be 16 bytes");
_Static_assert(sizeof(struct gfx_bss_block) == BSS_SIZE, "gfx_bss_block size mismatch");
_Static_assert(offsetof(struct gfx_bss_block, magic) == 0x00, "magic offset");
_Static_assert(offsetof(struct gfx_bss_block, enabled) == 0x04, "enabled offset");
_Static_assert(offsetof(struct gfx_bss_block, field_count) == 0x08, "field_count offset");
_Static_assert(offsetof(struct gfx_bss_block, last_status) == 0x0C, "last_status offset");
_Static_assert(offsetof(struct gfx_bss_block, calls_total) == 0x10, "calls_total offset");
_Static_assert(offsetof(struct gfx_bss_block, calls_applied) == 0x18, "calls_applied offset");
_Static_assert(offsetof(struct gfx_bss_block, calls_skipped) == 0x20, "calls_skipped offset");
_Static_assert(offsetof(struct gfx_bss_block, last_owner) == 0x28, "last_owner offset");
_Static_assert(offsetof(struct gfx_bss_block, last_stage) == 0x30, "last_stage offset");
_Static_assert(offsetof(struct gfx_bss_block, last_key) == 0x38, "last_key offset");
_Static_assert(offsetof(struct gfx_bss_block, last_bvh) == 0x3C, "last_bvh offset");
_Static_assert(offsetof(struct gfx_bss_block, before) == 0x40, "before offset");
_Static_assert(offsetof(struct gfx_bss_block, after) == 0x70, "after offset");
_Static_assert(offsetof(struct gfx_bss_block, entries) == 0xA0, "entries offset");

/* g_gfx_cave_code is emitted as a non-static const symbol in build/cave_apply.h
 * so scripts/verify_gfx_unlock.py can verify the exact compiled machine code in the ELF. */

struct config {
    int values[COUNT];
    unsigned enabled;
    unsigned unhook;
    char token[33];
};

struct game {
    pid_t pid;
    struct timeval start;
};

struct hook_state {
    struct game game;
    bool hooked;
    bool preset_applied;
    bool owner_logged;
    uint64_t calls_applied;
    uint64_t calls_skipped;
    uint64_t last_owner;
    uint64_t next_readback_ms;
    int expected[COUNT];
};

static volatile sig_atomic_t stopping;
static pid_t g_cr3_pid = -1;
static uint64_t g_cr3 = 0;
static uint64_t g_dmap = 0;

/* Original and patched 8-byte aligned instruction qwords at APPLY_HOOK_RVA (0x03F73560).
 * Original: 55 48 89 E5 41 57 41 56  (push rbp; mov rbp,rsp; push r15; push r14)
 * Patched:  E9 <rel32> 90 41 56      (jmp CAVE_RVA; nop; push r14) */
static const uint8_t g_hook_orig8[8] = { 0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56 };

static void make_hook_patch8(uint8_t out[8]) {
    const int32_t rel = (int32_t)((int64_t)CAVE_RVA - (int64_t)(APPLY_HOOK_RVA + 5u));
    out[0] = 0xE9;
    memcpy(out + 1, &rel, sizeof(rel));
    out[5] = 0x90; /* nop */
    out[6] = 0x41; /* push r14 */
    out[7] = 0x56;
}

static void stop_signal(int signal_number) {
    (void)signal_number;
    stopping = 1;
}

static void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void log_line(const char *format, ...) {
    struct stat info;
    if (stat(LOG_PATH, &info) == 0 && info.st_size >= LOG_LIMIT)
        (void)rename(LOG_PATH, LOG_PREV_PATH);
    char line[384];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    FILE *log = fopen(LOG_PATH, "a");
    if (log) {
        fprintf(log, "%lld %s\n", (long long)time(NULL), line);
        fclose(log);
    }
    fprintf(stdout, "%s\n", line);
    fflush(stdout);
}

static void sleep_ms(unsigned ms) {
    struct timespec delay = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L };
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR && !stopping) {}
}

static uint64_t now_ms(void) {
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

/* -------------------------------------------------------------------------
 * Kernel privilege escalation & process memory I/O (mandy-face-only pattern)
 * ------------------------------------------------------------------------- */
static bool raise_debugger_rights(void) {
    uint8_t caps[16];
    memset(caps, 0xff, sizeof(caps));
    const pid_t self = getpid();
    if (kernel_get_ucred_authid(self) != AUTHID_DEBUGGER) {
        if (kernel_set_ucred_authid(self, AUTHID_DEBUGGER) != 0)
            return false;
    }
    return kernel_set_ucred_caps(self, caps) == 0;
}

static void reset_cr3_cache(void) {
    g_cr3_pid = -1;
    g_cr3 = 0;
    g_dmap = 0;
}

static bool init_phys_cr3(pid_t pid) {
    if (g_cr3_pid == pid && g_cr3 != 0 && g_dmap != 0)
        return true;
    intptr_t proc = kernel_get_proc(pid);
    if (!proc || !KERNEL_OFFSET_VMSPACE_VM_PMAP)
        return false;
    uint64_t vms = (uint64_t)kernel_getlong(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    uint64_t d[2] = { 0, 0 };
    if (!vms || kernel_copyout((intptr_t)(vms + KERNEL_OFFSET_VMSPACE_VM_PMAP + 32), d, sizeof(d)) != 0)
        return false;
    if (d[1] == 0 || d[0] <= d[1])
        return false;
    g_dmap    = d[0] - d[1];
    g_cr3     = d[1];
    g_cr3_pid = pid;
    return true;
}

static uint64_t virt_to_phys(uint64_t va, uint64_t *page_end_pa) {
    uint64_t e = g_cr3 & UINT64_C(0x000ffffffffff000);
    for (int sh = 39; sh >= 12; sh -= 9) {
        e = (uint64_t)kernel_getlong((intptr_t)(g_dmap + e + ((va >> sh) & 0x1ffu) * 8u));
        if (!(e & 1u))
            return UINT64_MAX;
        if ((e & 0x80u) || sh == 12) {
            e &= (UINT64_C(1) << 52) - (UINT64_C(1) << sh);
            e |= va & ((UINT64_C(1) << sh) - 1u);
            if (page_end_pa)
                *page_end_pa = (e | ((UINT64_C(1) << sh) - 1u)) + 1u;
            return e;
        }
        e &= UINT64_C(0x000ffffffffff000);
    }
    return UINT64_MAX;
}

static int phys_rw(pid_t pid, uint64_t va, void *buf, size_t len, bool write_mode) {
    if (!init_phys_cr3(pid))
        return -1;
    uint8_t *p = (uint8_t *)buf;
    while (len > 0) {
        uint64_t lim = 0;
        uint64_t pa  = virt_to_phys(va, &lim);
        if (pa == UINT64_MAX || lim <= pa)
            return -1;
        size_t chunk = (size_t)(lim - pa);
        if (chunk > len)
            chunk = len;
        int rc = write_mode
                     ? kernel_copyin(p, (intptr_t)(g_dmap + pa), chunk)
                     : kernel_copyout((intptr_t)(g_dmap + pa), p, chunk);
        if (rc != 0)
            return -1;
        va  += chunk;
        p   += chunk;
        len -= chunk;
    }
    return 0;
}

static bool mem_read(pid_t pid, uint64_t va, void *dst, size_t len) {
    if (mdbg_copyout(pid, (intptr_t)va, dst, len) == 0)
        return true;
    return phys_rw(pid, va, dst, len, false) == 0;
}

/* Prefer direct-map phys_rw FIRST for .text and .bss writes (matching vi-patch.elf and
 * mandy-face-only) to avoid colliding with shared .text vnode CoW state, with mdbg fallback. */
static bool mem_write_verified(pid_t pid, uint64_t va, const void *src, size_t len, const char *label) {
    uint8_t *verify = (uint8_t *)malloc(len ? len : 1);
    if (!verify)
        return false;
    bool ok = (phys_rw(pid, va, (void *)(uintptr_t)src, len, true) == 0 &&
               phys_rw(pid, va, verify, len, false) == 0 &&
               memcmp(verify, src, len) == 0);
    if (!ok) {
        ok = (mdbg_copyin(pid, src, (intptr_t)va, len) == 0 &&
              mem_read(pid, va, verify, len) &&
              memcmp(verify, src, len) == 0);
    }
    if (!ok) {
        log_line("ERROR verified write failed for %s at %#" PRIx64 " (%zu bytes)",
                 label ? label : "mem", va, len);
    }
    free(verify);
    return ok;
}

static uint64_t find_eboot_base(pid_t pid) {
    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, "eboot.bin", &handle) == 0) {
        intptr_t b = kernel_dynlib_mapbase_addr(pid, handle);
        if (b > 0)
            return (uint64_t)b;
    }
    intptr_t b0 = kernel_dynlib_mapbase_addr(pid, 0);
    return (b0 > 0) ? (uint64_t)b0 : 0;
}

/* -------------------------------------------------------------------------
 * Configuration parsing
 * ------------------------------------------------------------------------- */
static char *trim(char *s) {
    while (isspace((unsigned char)*s)) ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
    return s;
}

static int field_value(const struct field *field, const char *value) {
    if (strcasecmp(value, "Stock") == 0) return STOCK;
    if (strcmp(value, "0") == 0 || (field->kind != BOOLEAN && strcasecmp(value, "Low") == 0) ||
        (field->kind != QUALITY && strcasecmp(value, "Off") == 0)) return 0;
    if (strcmp(value, "1") == 0) return 1;
    if (field->kind == BOOLEAN) return strcasecmp(value, "On") == 0 ? 1 : -2;
    if (strcasecmp(value, "Medium") == 0) return 1;
    if (strcmp(value, "2") == 0 || strcasecmp(value, "High") == 0) return 2;
    return -2;
}

static bool config_equal(const struct config *a, const struct config *b) {
    if (a->enabled != b->enabled || a->unhook != b->unhook)
        return false;
    if (strcmp(a->token, b->token) != 0)
        return false;
    for (size_t i = 0; i < COUNT; ++i) {
        if (a->values[i] != b->values[i])
            return false;
    }
    return true;
}

/* Lifecycle acknowledgements require a complete, successfully parsed file. */
static int load_config(struct config *out, unsigned *line_number) {
    struct config cfg = {0};
    for (size_t i = 0; i < COUNT; ++i) cfg.values[i] = STOCK;
    *line_number = 0;
    FILE *file = fopen(CONFIG_PATH, "r");
    if (!file) return errno == ENOENT ? 0 : -1;
    uint32_t seen = 0;
    char line[512];
    while (fgets(line, sizeof(line), file)) {
        ++*line_number;
        size_t len = strlen(line);
        if ((!strchr(line, '\n') && !feof(file)) || *line_number > 256) goto invalid;
        char *start = line;
        if (*line_number == 1 && len >= 3 && memcmp(line, "\xef\xbb\xbf", 3) == 0) start += 3;
        char *end = strpbrk(start, "#;");
        if (end) *end = '\0';
        char *key = trim(start);
        if (!*key) continue;
        char *value = strchr(key, '=');
        if (!value) goto invalid;
        *value++ = '\0';
        key = trim(key);
        value = trim(value);
        size_t index;
        for (index = 0; index < COUNT; ++index)
            if (strcasecmp(key, fields[index].key) == 0) break;
        if (index < COUNT) {
            cfg.values[index] = field_value(&fields[index], value);
            if (cfg.values[index] < STOCK) goto invalid;
        } else if (strcasecmp(key, "enabled") == 0 || strcasecmp(key, "unhook_and_exit") == 0) {
            if ((value[0] != '0' && value[0] != '1') || value[1]) goto invalid;
            bool enabled_key = strcasecmp(key, "enabled") == 0;
            index = COUNT + (enabled_key ? 0 : 1);
            *(enabled_key ? &cfg.enabled : &cfg.unhook) = (unsigned)(value[0] - '0');
        } else if (strcasecmp(key, "control_token") == 0) {
            index = COUNT + 2;
            if (strlen(value) != 32 || strspn(value, "0123456789abcdef") != 32) goto invalid;
            memcpy(cfg.token, value, 33);
        } else {
            goto invalid;
        }
        if (seen & (1u << index)) goto invalid;
        seen |= 1u << index;
    }
    if (ferror(file) || !(seen & (1u << COUNT))) goto invalid;
    fclose(file);
    *out = cfg;
    return 1;

invalid:
    fclose(file);
    return -1;
}

static bool has_changes(const struct config *cfg) {
    for (size_t i = 0; i < COUNT; ++i)
        if (cfg->values[i] != STOCK && cfg->values[i] != (int)fields[i].stock) return true;
    return false;
}

/* -------------------------------------------------------------------------
 * Process detection & safety guards
 * ------------------------------------------------------------------------- */
static bool same_game(const struct game *a, const struct game *b) {
    return a->pid == b->pid && a->start.tv_sec == b->start.tv_sec && a->start.tv_usec == b->start.tv_usec;
}

static bool has_title_id(pid_t pid) {
    uint8_t info[256] = {0};
    static const char title[] = "PPSA38500";
    if (sceKernelGetAppInfo(pid, info) != 0) return false;
    for (size_t i = 0; i + sizeof(title) - 1 <= sizeof(info); ++i)
        if (memcmp(info + i, title, sizeof(title) - 1) == 0) return true;
    return false;
}

static int find_game(struct game *out) {
    int mib[] = { CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0 };
    size_t length = 0;
    *out = (struct game){0};
    if (sysctl(mib, 4, NULL, &length, NULL, 0) != 0 || length == 0) return -1;
    length += length / 4;
    uint8_t *processes = malloc(length);
    if (!processes) return -1;
    int result = sysctl(mib, 4, processes, &length, NULL, 0) == 0 ? 0 : -1;
    for (size_t offset = 0; result >= 0 && offset < length;) {
        if (length - offset < sizeof(struct kinfo_proc)) { result = -1; break; }
        const struct kinfo_proc *entry = (const void *)(processes + offset);
        if (entry->ki_structsize < (int)sizeof(*entry) || (size_t)entry->ki_structsize > length - offset) {
            result = -1;
            break;
        }
        if (entry->ki_pid > 0 && entry->ki_stat != 5 && strstr(entry->ki_comm, "eboot") && has_title_id(entry->ki_pid)) {
            if (result == 1) { result = -1; break; }
            *out = (struct game){ entry->ki_pid, entry->ki_start };
            result = 1;
        }
        offset += (size_t)entry->ki_structsize;
    }
    free(processes);
    return result;
}

static int game_liveness(const struct game *game) {
    union {
        struct kinfo_proc entry;
        uint8_t bytes[8192];
    } current;
    size_t length = sizeof(current);
    int mib[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, game->pid };
    if (sysctl(mib, 4, &current, &length, NULL, 0) != 0)
        return errno == ESRCH ? 0 : -1;
    if (length == 0) return 0;
    if (length < sizeof(current.entry)) return -1;
    const struct game observed = { current.entry.ki_pid, current.entry.ki_start };
    return current.entry.ki_stat != 5 && same_game(&observed, game);
}

static bool overlay_clear(void) {
    struct stat exists;
    return lstat(OVERLAY_PATH, &exists) < 0 && errno == ENOENT;
}

static bool fingerprint_eboot(pid_t pid, bool allow_already_hooked) {
    bool match = true;
    uint8_t patch8[8];
    make_hook_patch8(patch8);
#define SIGNATURE(rva, ...) do { \
        const uint8_t expected[] = { __VA_ARGS__ }; \
        uint8_t observed[sizeof(expected)]; \
        if (!mem_read(pid, (uint64_t)IMAGE_BASE + (rva), observed, sizeof(observed))) { \
            log_line("ERROR signature read failure at RVA 0x%08x", (unsigned)(rva)); \
            match = false; \
        } else if (memcmp(observed, expected, sizeof(expected)) != 0) { \
            bool ok_hooked = (allow_already_hooked && (rva) == APPLY_HOOK_RVA && \
                              sizeof(expected) >= 8 && \
                              memcmp(observed, patch8, 8) == 0 && \
                              memcmp(observed + 8, expected + 8, sizeof(expected) - 8) == 0); \
            if (!ok_hooked) { \
                log_line("ERROR signature mismatch at RVA 0x%08x", (unsigned)(rva)); \
                match = false; \
            } \
        } \
    } while (0);
    BUILD_SIGNATURES(SIGNATURE)
#undef SIGNATURE
    return match;
}

static void build_bss_block(struct gfx_bss_block *bss, const struct config *cfg, bool enable_flag) {
    memset(bss, 0, sizeof(*bss));
    bss->magic = GFX_BSS_MAGIC;
    bss->enabled = enable_flag ? 1u : 0u;
    bss->field_count = (uint32_t)COUNT;
    for (size_t i = 0; i < COUNT; ++i) {
        bss->entries[i].offset  = fields[i].offset;
        bss->entries[i].width   = fields[i].width;
        bss->entries[i].stock   = fields[i].stock;
        bss->entries[i].desired = (cfg->values[i] == STOCK) ? fields[i].stock : (uint32_t)cfg->values[i];
    }
}

/* -------------------------------------------------------------------------
 * Zero-ptrace cave install, unhook, and live telemetry
 * ------------------------------------------------------------------------- */
static bool install_cave_hook(const struct game *game, const struct config *cfg, struct hook_state *sess) {
    const pid_t pid = game->pid;
    if (!overlay_clear()) {
        log_line("SKIP overlay exists or cannot be checked at %s", OVERLAY_PATH);
        return false;
    }

    /* Bounded wait (up to 25 s) for eboot.bin mapping, deep .text/.bss pages, and cave page
     * to become readable (accommodates cold SELF decryption and vi-patch 120 Hz SIGSTOP stepping). */
    uint64_t base = 0;
    bool pages_ready = false;
    uint8_t cave_cur[sizeof(g_gfx_cave_code)] = {0};
    uint8_t pro = 0xff, bvh8 = 0xff, applied_flag = 0xff;
    for (int attempt = 0; attempt < IMAGE_WAIT_ATTEMPTS && !stopping; ++attempt) {
        if (game_liveness(game) != 1) return false;
        base = find_eboot_base(pid);
        if (base == IMAGE_BASE) {
            uint8_t probe_hook[8], probe_deep[8];
            if (mem_read(pid, (uint64_t)IMAGE_BASE + APPLY_HOOK_RVA, probe_hook, sizeof(probe_hook)) &&
                mem_read(pid, (uint64_t)IMAGE_BASE + 0x0851ca79u, probe_deep, sizeof(probe_deep)) &&
                mem_read(pid, (uint64_t)IMAGE_BASE + PRO_FLAG_RVA, &pro, 1) &&
                mem_read(pid, (uint64_t)IMAGE_BASE + BVH8_FLAG_RVA, &bvh8, 1) &&
                mem_read(pid, (uint64_t)IMAGE_BASE + APPLIED_RVA, &applied_flag, 1) &&
                mem_read(pid, (uint64_t)IMAGE_BASE + CAVE_RVA, cave_cur, sizeof(cave_cur))) {
                pages_ready = true;
                break;
            }
        }
        sleep_ms(IMAGE_WAIT_STEP_MS);
    }
    if (stopping) return false;
    if (base != IMAGE_BASE || !pages_ready) {
        log_line("ERROR eboot pages not ready at 0x%08x (observed=%#" PRIx64 ") for pid=%d after %u ms",
                 IMAGE_BASE, base, (int)pid, (unsigned)(IMAGE_WAIT_ATTEMPTS * IMAGE_WAIT_STEP_MS));
        return false;
    }
    if (!has_title_id(pid) || !overlay_clear()) return false;
    if (!fingerprint_eboot(pid, true)) return false;

    /* Verify cave gap is unoccupied (all 0x00) or already holds our exact cave code,
     * and the read above already read-faulted the .text tail page into g_cr3 without CoW. */
    bool cave_zero = true;
    for (size_t i = 0; i < sizeof(cave_cur); ++i) {
        if (cave_cur[i] != 0) { cave_zero = false; break; }
    }
    if (!cave_zero && memcmp(cave_cur, g_gfx_cave_code, sizeof(cave_cur)) != 0) {
        log_line("ERROR .text cave at 0x%08x (%zu B) is already occupied by unknown code; refusing to overwrite",
                 CAVE_RVA, sizeof(cave_cur));
        return false;
    }

    if (pro || bvh8) {
        log_line("SKIP hardware guard refused install isPs5Pro=%u BVH8=%u", pro, bvh8);
        return false;
    }
    if (applied_flag) {
        log_line("SKIP pid=%d already past boot apply (APPLIED=1); restart GTA VI for boot overrides", (int)pid);
        return false;
    }

    /* 1. Write BSS control/table block FIRST. */
    struct gfx_bss_block bss;
    build_bss_block(&bss, cfg, true);
    if (!mem_write_verified(pid, (uint64_t)IMAGE_BASE + BSS_RVA, &bss, sizeof(bss), "bss_ctrl"))
        return false;

    /* 2. Write .text cave code SECOND. */
    if (!mem_write_verified(pid, (uint64_t)IMAGE_BASE + CAVE_RVA, g_gfx_cave_code, sizeof(g_gfx_cave_code), "cave_apply"))
        return false;

    /* 3. Atomically write 8-byte aligned jump at APPLY_HOOK_RVA (0x03F73560) LAST. */
    uint8_t cur8[8] = {0};
    uint8_t patch8[8];
    make_hook_patch8(patch8);
    if (!mem_read(pid, (uint64_t)IMAGE_BASE + APPLY_HOOK_RVA, cur8, sizeof(cur8))) {
        log_line("ERROR unreadable hook site at RVA 0x%08x", APPLY_HOOK_RVA);
        return false;
    }
    if (memcmp(cur8, g_hook_orig8, 8) != 0 && memcmp(cur8, patch8, 8) != 0) {
        log_line("ERROR unexpected bytes at hook site RVA 0x%08x", APPLY_HOOK_RVA);
        return false;
    }
    if (memcmp(cur8, patch8, 8) != 0) {
        if (!mem_write_verified(pid, (uint64_t)IMAGE_BASE + APPLY_HOOK_RVA, patch8, sizeof(patch8), "hook_03F73560"))
            return false;
    }

    *sess = (struct hook_state){0};
    sess->game = *game;
    sess->hooked = true;
    for (size_t i = 0; i < COUNT; ++i)
        sess->expected[i] = (int)bss.entries[i].desired;

    log_line("ARMED_CAVE pid=%d hook=0x%08x cave=0x%08x (%zu B) bss=0x%08x (%zu B)",
             (int)pid, APPLY_HOOK_RVA, CAVE_RVA, sizeof(g_gfx_cave_code), BSS_RVA, sizeof(bss));
    return true;
}

static void remove_cave_hook(struct hook_state *sess) {
    if (!sess->hooked) return;
    const pid_t pid = sess->game.pid;
    if (game_liveness(&sess->game) == 1) {
        /* 1. Disable BSS flag FIRST so any concurrent caller passes straight through. */
        uint32_t zero = 0;
        (void)mem_write_verified(pid, (uint64_t)IMAGE_BASE + BSS_RVA + offsetof(struct gfx_bss_block, enabled),
                                 &zero, sizeof(zero), "bss_disable");
        /* 2. Restore original 8-byte prologue at APPLY_HOOK_RVA if still hooked. */
        uint8_t cur8[8] = {0};
        uint8_t patch8[8];
        make_hook_patch8(patch8);
        if (mem_read(pid, (uint64_t)IMAGE_BASE + APPLY_HOOK_RVA, cur8, sizeof(cur8))) {
            if (memcmp(cur8, patch8, 8) == 0) {
                if (mem_write_verified(pid, (uint64_t)IMAGE_BASE + APPLY_HOOK_RVA,
                                       g_hook_orig8, sizeof(g_hook_orig8), "unhook_03F73560")) {
                    log_line("UNHOOKED pid=%d restored 0x%08x", (int)pid, APPLY_HOOK_RVA);
                }
            } else if (memcmp(cur8, g_hook_orig8, 8) == 0) {
                log_line("UNHOOKED pid=%d site already original", (int)pid);
            } else {
                log_line("WARNING unhook pid=%d unexpected bytes at 0x%08x", (int)pid, APPLY_HOOK_RVA);
            }
        }
    }
    sess->hooked = false;
    if (!sess->preset_applied)
        *sess = (struct hook_state){0};
}

static void poll_owner_readback(struct hook_state *sess, bool periodic) {
    const pid_t pid = sess->game.pid;
    if (sess->last_owner < 0x10000) return;
    uint8_t phase = 0, pro = 0xff, bvh8 = 0xff;
    if (!mem_read(pid, (uint64_t)IMAGE_BASE + APPLIED_RVA, &phase, 1) || !phase)
        return;
    if (!mem_read(pid, (uint64_t)IMAGE_BASE + PRO_FLAG_RVA, &pro, 1) ||
        !mem_read(pid, (uint64_t)IMAGE_BASE + BVH8_FLAG_RVA, &bvh8, 1))
        return;

    uint32_t observed[COUNT] = {0};
    for (size_t i = 0; i < COUNT; ++i) {
        if (!mem_read(pid, sess->last_owner + PRESET_OWNER_OFF + fields[i].offset,
                      &observed[i], fields[i].width)) {
            if (!periodic)
                log_line("WARNING owner readback failed for %s pid=%d", fields[i].key, (int)pid);
            return;
        }
    }

    if (!sess->owner_logged) {
        for (size_t i = 0; i < COUNT; ++i) {
            log_line("%s %s owner=%#" PRIx64 " expected=%d observed=%u",
                     observed[i] == (uint32_t)sess->expected[i] ? "APPLIED" : "WARNING owner mismatch",
                     fields[i].key, sess->last_owner + PRESET_OWNER_OFF + fields[i].offset,
                     sess->expected[i], observed[i]);
        }
        log_line("%s isPs5Pro=%u BVH8=%u",
                 (pro || bvh8) ? "ERROR hardware guard changed" : "HARDWARE", pro, bvh8);
        sess->owner_logged = true;
    } else {
        for (size_t i = 0; i < COUNT; ++i) {
            if (observed[i] != (uint32_t)sess->expected[i]) {
                log_line("WARNING owner drift %s owner=%#" PRIx64 " expected=%d observed=%u",
                         fields[i].key, sess->last_owner + PRESET_OWNER_OFF + fields[i].offset,
                         sess->expected[i], observed[i]);
            }
        }
        if (pro || bvh8)
            log_line("ERROR hardware guard changed isPs5Pro=%u BVH8=%u", pro, bvh8);
    }
    sess->next_readback_ms = now_ms() + READBACK_INTERVAL_MS;
}

static void poll_telemetry(struct hook_state *sess) {
    if (!sess->hooked && !sess->preset_applied) return;
    const pid_t pid = sess->game.pid;
    struct gfx_bss_block bss = {0};
    if (!mem_read(pid, (uint64_t)IMAGE_BASE + BSS_RVA, &bss, sizeof(bss)))
        return;
    if (bss.magic != GFX_BSS_MAGIC)
        return;

    if (bss.calls_applied > sess->calls_applied) {
        sess->calls_applied = bss.calls_applied;
        sess->preset_applied = true;
        sess->last_owner = bss.last_owner;
        log_line("STAGED pid=%d calls=%" PRIu64 " key=%08x isPs5Pro=0 BVH8=0 BVHQuality=%u",
                 (int)pid, bss.calls_applied, bss.last_key, bss.last_bvh);
        for (size_t i = 0; i < COUNT; ++i) {
            log_line("STAGE %s at %#" PRIx64 " width=%u before=%u after=%u",
                     fields[i].key, bss.last_stage + fields[i].offset, fields[i].width,
                     bss.before[i], bss.after[i]);
        }
        sess->owner_logged = false;
        sess->next_readback_ms = now_ms();
    }
    if (bss.calls_skipped > sess->calls_skipped) {
        sess->calls_skipped = bss.calls_skipped;
        log_line("SKIP_CAVE pid=%d status=%u calls_skipped=%" PRIu64 " key=%08x bvh=%u",
                 (int)pid, bss.last_status, bss.calls_skipped, bss.last_key, bss.last_bvh);
    }
    if (sess->preset_applied && now_ms() >= sess->next_readback_ms) {
        poll_owner_readback(sess, sess->owner_logged);
    }
}

/* -------------------------------------------------------------------------
 * Resident daemon main loop
 * ------------------------------------------------------------------------- */
int main(void) {
    if (mkdir(DIR_PATH, 0755) != 0 && errno != EEXIST) return 1;
    int lock = open(LOCK_PATH, O_CREAT | O_RDWR, 0600);
    if (lock < 0) return 1;
    if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
        close(lock);
        return 1;
    }
    signal(SIGINT, stop_signal);
    signal(SIGTERM, stop_signal);
    signal(SIGPIPE, SIG_IGN);

    if (!raise_debugger_rights()) {
        log_line("ERROR raise_debugger_rights failed; aborting daemon startup");
        close(lock);
        return 1;
    }

    FILE *pid_file = fopen(PID_PATH, "w");
    if (!pid_file) {
        log_line("ERROR unable to open %s errno=%d", PID_PATH, errno);
        close(lock);
        return 1;
    }
    int pid_written = fprintf(pid_file, "%d\n", (int)getpid());
    if (fclose(pid_file) != 0 || pid_written < 0) {
        log_line("ERROR unable to write %s", PID_PATH);
        close(lock);
        return 1;
    }
    log_line("gfx-unlock resident pid=%d target=PPSA38500 v01.002.001 mode=cave-0x%08x",
             (int)getpid(), CAVE_RVA);

    struct game last_game = {0};
    int known_census = find_game(&last_game) >= 0;
    if (last_game.pid > 0)
        log_line("RUNNING pid=%d detected at daemon launch; boot overrides require a game restart", (int)last_game.pid);

    struct hook_state sess = {0};
    struct config cfg = {0}, last_cfg = {0};
    bool announced = false, disabled_ack = false, waiting = false;
    bool bad_census = !known_census;
    int previous_status = -2;
    uint64_t next_config = 0;
    int status = 0;

    for (;;) {
        int tracked_alive = last_game.pid ? game_liveness(&last_game) : 0;
        if (!tracked_alive && g_cr3_pid > 0)
            reset_cr3_cache();

        uint64_t now = now_ms();
        if (now >= next_config) {
            unsigned line;
            status = load_config(&cfg, &line);
            next_config = now + 300;
            if (status == 1 && (!announced || !config_equal(&cfg, &last_cfg) || previous_status != 1)) {
                const char *token = cfg.token[0] ? cfg.token : "-";
                if (!announced) log_line("GFX_UNLOCK READY token=%s", token);
                log_line("CONFIG enabled=%u unhook_and_exit=%u", cfg.enabled, cfg.unhook);
                last_cfg = cfg;
                announced = true;
                disabled_ack = false;
                waiting = false;
            } else if (status != 1 && status != previous_status) {
                log_line(status < 0 ? "ERROR config rejected at line %u; application suspended" :
                         "WAIT config.txt missing; application suspended", line);
            }
            previous_status = status;
        }

        if (sess.game.pid > 0) {
            int alive = same_game(&last_game, &sess.game) ? tracked_alive : game_liveness(&sess.game);
            if (!alive) {
                log_line("PRESET released with game pid=%d (calls_applied=%" PRIu64 ")",
                         (int)sess.game.pid, sess.calls_applied);
                sess = (struct hook_state){0};
                reset_cr3_cache();
            } else if (alive > 0) {
                poll_telemetry(&sess);
            }
        }

        bool requested_exit = stopping || (status == 1 && cfg.unhook);
        bool enabled = status == 1 && cfg.enabled && !requested_exit;
        const char *token = cfg.token[0] ? cfg.token : "-";

        if (!enabled) {
            if (sess.hooked)
                remove_cave_hook(&sess);
            if (sess.preset_applied && sess.game.pid > 0 && !waiting && (requested_exit || status == 1)) {
                log_line("RESTORE pending pid=%d; hook removed, close GTA VI to release applied boot preset",
                         (int)sess.game.pid);
                waiting = true;
            }
            if (!sess.preset_applied && requested_exit) break;
            if (!sess.preset_applied && status == 1 && !disabled_ack) {
                log_line("GFX_UNLOCK DISABLED token=%s", token);
                disabled_ack = true;
            }
        }

        if (!tracked_alive) {
            struct game game;
            int census = find_game(&game);
            if (census < 0) {
                if (!bad_census) log_line("WARNING process census incomplete");
                bad_census = true;
            } else {
                bad_census = false;
                if (game.pid > 0 && !same_game(&game, &last_game)) {
                    reset_cr3_cache();
                    if (known_census && enabled && has_changes(&cfg) && !sess.hooked && !sess.preset_applied) {
                        (void)install_cave_hook(&game, &cfg, &sess);
                    } else {
                        log_line("OBSERVED pid=%d; boot override deferred until the next launch", (int)game.pid);
                    }
                }
                last_game = game;
                known_census = true;
            }
        }
        sleep_ms((enabled && !last_game.pid) ? 20 : 200);
    }

    if (sess.hooked)
        remove_cave_hook(&sess);
    if (unlink(PID_PATH) != 0 && errno != ENOENT)
        log_line("WARNING removing %s failed errno=%d", PID_PATH, errno);
    log_line("GFX_UNLOCK EXIT COMPLETE token=%s", cfg.token[0] ? cfg.token : "-");
    close(lock);
    return 0;
}
