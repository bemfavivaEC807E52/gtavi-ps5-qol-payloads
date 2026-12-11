/* Base PS5, PPSA38500 01.002.001. */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ptrace.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ps5/mdbg.h>

#include "preset_layout.h"

#define DIR_PATH      "/data/gfx-unlock"
#define CONFIG_PATH   DIR_PATH "/config.txt"
#define LOCK_PATH     DIR_PATH "/daemon.lock"
#define PID_PATH      DIR_PATH "/daemon.pid"
#define LOG_PATH      DIR_PATH "/payload.log"
#define LOG_PREV_PATH DIR_PATH "/payload.prev.log"
#define OVERLAY_PATH  "/data/homebrew/backports/PPSA38500"
#define TRACE_WINDOW_MS 12000
#define LOG_LIMIT (128 * 1024)
#define STOCK (-1)

int sceKernelGetAppInfo(pid_t pid, void *info);

enum field_kind { QUALITY, RT_QUALITY, BOOLEAN };
struct field { const char *key; unsigned offset, width, stock; enum field_kind kind; };
static const struct field fields[] = {
#define FIELD(key, hash, member, offset, width, stock, kind) { #key, offset, width, stock, kind },
#include "preset_fields.def"
#undef FIELD
};
#define COUNT (sizeof(fields) / sizeof(fields[0]))

struct config {
    int values[COUNT];
    unsigned enabled, unhook;
    char token[33];
};

struct game {
    pid_t pid;
    struct timeval start;
};

struct applied {
    struct game game;
    uintptr_t owner;
    int values[COUNT];
    uint64_t readback_deadline;
};

static volatile sig_atomic_t stopping;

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
    const struct timespec delay = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000 };
    (void)nanosleep(&delay, NULL);
}

static uint64_t now_ms(void) {
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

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
            memcpy(cfg.token, value, sizeof(cfg.token));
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

/* 1 = a unique match, 0 = absent, -1 = an inconclusive census. */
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

/* Used when resolving exit acknowledgements, independently of app-info availability. */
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

static bool has_changes(const struct config *cfg) {
    for (size_t i = 0; i < COUNT; ++i)
        if (cfg->values[i] != STOCK && cfg->values[i] != (int)fields[i].stock) return true;
    return false;
}

static bool trace_io(pid_t pid, int op, uintptr_t address, void *buffer, size_t size) {
    struct ptrace_io_desc io = { .piod_op = op, .piod_offs = (void *)address, .piod_addr = buffer, .piod_len = size };
    return ptrace(PT_IO, pid, (caddr_t)&io, 0) == 0 && io.piod_len == size;
}

static bool trace_read(pid_t pid, uintptr_t address, void *out, size_t size) {
    return trace_io(pid, PIOD_READ_D, address, out, size);
}

static bool trace_write(pid_t pid, int op, uintptr_t address, void *value, size_t size) {
    uint8_t observed[4];
    return size <= sizeof(observed) && trace_io(pid, op, address, value, size) &&
        trace_read(pid, address, observed, size) && memcmp(value, observed, size) == 0;
}

static bool fingerprint(pid_t pid) {
    bool match = true;
#define SIGNATURE(rva, ...) do { \
        const uint8_t expected[] = { __VA_ARGS__ }; \
        uint8_t observed[sizeof(expected)]; \
        if (!trace_read(pid, IMAGE_BASE + (rva), observed, sizeof(observed)) || \
            memcmp(observed, expected, sizeof(expected)) != 0) { \
            log_line("ERROR signature mismatch or read failure at RVA 0x%08x", (unsigned)(rva)); \
            match = false; \
        } \
    } while (0);
    BUILD_SIGNATURES(SIGNATURE)
#undef SIGNATURE
    return match;
}

static bool base_before_apply(pid_t pid) {
    uint8_t pro = 0xff, bvh8 = 0xff, applied = 0xff;
    if (!trace_read(pid, IMAGE_BASE + PRO_FLAG_RVA, &pro, 1) ||
        !trace_read(pid, IMAGE_BASE + BVH8_FLAG_RVA, &bvh8, 1) ||
        !trace_read(pid, IMAGE_BASE + APPLIED_RVA, &applied, 1)) {
        log_line("ERROR unable to read hardware and pre-apply guards");
        return false;
    }
    if (pro || bvh8 || applied) {
        log_line("SKIP at boot guard isPs5Pro=%u BVH8=%u graphics_already_applied=%u", pro, bvh8, applied);
        return false;
    }
    return true;
}

/* Called only at the verified call instruction, with every game thread stopped. */
static void stage_preset(const struct game *game, const struct reg *regs, const struct config *cfg,
                         struct applied *result) {
    const pid_t pid = game->pid;
    const uintptr_t stage = (uintptr_t)regs->r_rsi;
    const uintptr_t owner = (uintptr_t)regs->r_rdi;
    uintptr_t vtable = 0;
    uint32_t key = 0, bvh = 0;
    if (stage < IMAGE_BASE + IMAGE_LAST_RVA || owner < 0x10000 || stage >= (UINT64_C(1) << 47) ||
        owner >= (UINT64_C(1) << 47) || owner != (uintptr_t)regs->r_rbx ||
        stage != (uintptr_t)regs->r_r12 || stage != (uintptr_t)regs->r_rbp - STACK_PRESET_OFF ||
        stage < (uintptr_t)regs->r_rsp || stage - (uintptr_t)regs->r_rsp > 0x1000 ||
        !trace_read(pid, stage, &vtable, sizeof(vtable)) || vtable != IMAGE_BASE + PRESET_VT_RVA ||
        !trace_read(pid, stage + PRESET_KEY_OFF, &key, sizeof(key)) || key != BASE_PRESET_KEY ||
        !trace_read(pid, stage + BVH_QUALITY_OFF, &bvh, sizeof(bvh)) || bvh != BASE_BVH_QUALITY) {
        log_line("ERROR unexpected preset staging frame rsi=%#" PRIxPTR " key=%08x bvh=%u", stage, key, bvh);
        return;
    }
    uint32_t before[COUNT] = {0};
    for (size_t i = 0; i < COUNT; ++i) {
        const struct field *f = &fields[i];
        if (!trace_read(pid, stage + f->offset, &before[i], f->width) || before[i] != f->stock) {
            log_line("ERROR %s at %#" PRIxPTR " expected=%u observed=%u or unreadable",
                     f->key, stage + f->offset, f->stock, before[i]);
            return;
        }
    }
    if (stopping) return;

    bool attempted[COUNT] = {false};
    for (size_t i = 0; i < COUNT; ++i) {
        const struct field *f = &fields[i];
        result->values[i] = cfg->values[i] == STOCK ? (int)before[i] : cfg->values[i];
        if (result->values[i] == (int)before[i]) continue;
        uint32_t next = (uint32_t)result->values[i];
        attempted[i] = true;
        if (!trace_write(pid, PIOD_WRITE_D, stage + f->offset, &next, f->width)) {
            log_line("ERROR write verification failed for %s at %#" PRIxPTR, f->key, stage + f->offset);
            for (size_t j = 0; j <= i; ++j) {
                if (!attempted[j]) continue;
                uintptr_t address = stage + fields[j].offset;
                for (;;) {
                    uint32_t current = 0;
                    if (trace_read(pid, address, &current, fields[j].width) &&
                        (current == before[j] ||
                         trace_write(pid, PIOD_WRITE_D, address, &before[j], fields[j].width))) break;
                    if (game_liveness(game) == 0) return;
                    log_line("ERROR restoring %s; keeping trace stopped for retry", fields[j].key);
                    sleep_ms(1000);
                }
            }
            log_line("STAGE restored after write error; continuing stock apply");
            return;
        }
    }
    result->game = *game;
    result->owner = owner + PRESET_OWNER_OFF;
    result->readback_deadline = now_ms() + 3000;
    log_line("STAGED pid=%d key=%08x isPs5Pro=0 BVH8=0 BVHQuality=%u", (int)pid, key, bvh);
    for (size_t i = 0; i < COUNT; ++i)
        log_line("STAGE %s at %#" PRIxPTR " width=%u before=%u after=%d",
                 fields[i].key, stage + fields[i].offset, fields[i].width, before[i], result->values[i]);
}

static void read_back(struct applied *applied) {
    if (!applied->readback_deadline) return;
    const pid_t pid = applied->game.pid;
    uint8_t phase = 0, pro = 0xff, bvh8 = 0xff;
    uint32_t observed[COUNT] = {0};
    bool readable = mdbg_copyout(pid, IMAGE_BASE + APPLIED_RVA, &phase, 1) == 0 && phase &&
        mdbg_copyout(pid, IMAGE_BASE + PRO_FLAG_RVA, &pro, 1) == 0 &&
        mdbg_copyout(pid, IMAGE_BASE + BVH8_FLAG_RVA, &bvh8, 1) == 0;
    for (size_t i = 0; readable && i < COUNT; ++i)
        readable = mdbg_copyout(pid, (intptr_t)(applied->owner + fields[i].offset),
                               &observed[i], fields[i].width) == 0;
    if (!readable) {
        if (now_ms() < applied->readback_deadline) return;
        log_line("WARNING owner readback unavailable via MDBG for pid=%d", (int)pid);
    } else {
        for (size_t i = 0; i < COUNT; ++i)
            log_line("%s %s owner=%#" PRIxPTR " expected=%d observed=%u",
                     observed[i] == (uint32_t)applied->values[i] ? "APPLIED" : "WARNING owner mismatch",
                     fields[i].key, applied->owner + fields[i].offset, applied->values[i], observed[i]);
        log_line("%s isPs5Pro=%u BVH8=%u", pro || bvh8 ? "ERROR hardware guard changed" : "HARDWARE", pro, bvh8);
    }
    applied->readback_deadline = 0;
}

/* A successful PT_ATTACH owns a stop. Always wait for that stop, or for
 * confirmed process death. Timeouts request a stop so cleanup can run. */
static bool wait_stopped(const struct game *game, bool armed, bool *cancelled,
                         bool *sent_stop, int *signal_number) {
    uint64_t deadline = now_ms() + (armed ? TRACE_WINDOW_MS : 1000);
    uint64_t next_check = now_ms();
    uint64_t next_stop_request = 0;
    for (;;) {
        int status = 0;
        pid_t waited = waitpid(game->pid, &status, WNOHANG);
        if (waited == game->pid) {
            if (WIFEXITED(status) || WIFSIGNALED(status)) return false;
            if (WIFSTOPPED(status)) {
                *signal_number = WSTOPSIG(status);
                return true;
            }
        } else if (waited < 0 && errno != EINTR) {
            if (game_liveness(game) == 0) return false;
            if (!armed && ptrace(PT_DETACH, game->pid, (caddr_t)1, 0) == 0) return false;
        }
        uint64_t now = now_ms();
        if (armed && now >= next_check && !*cancelled) {
            struct config snapshot;
            unsigned line;
            if (stopping || load_config(&snapshot, &line) != 1 || !snapshot.enabled || snapshot.unhook)
                *cancelled = true;
            next_check = now + 200;
        }
        if (now >= deadline && !*cancelled) {
            *cancelled = true;
            log_line("WARNING %s timeout for pid=%d; cancelling trace", armed ? "boot apply" : "attach stop", (int)game->pid);
        }
        if (*cancelled && now >= next_stop_request) {
            int alive = game_liveness(game);
            if (alive == 0) return false;
            if (alive > 0) {
                if (kill(game->pid, SIGSTOP) == 0) *sent_stop = true;
                else if (errno != ESRCH) log_line("ERROR cleanup stop request failed pid=%d errno=%d", (int)game->pid, errno);
            }
            next_stop_request = now + 1000;
        }
        sleep_ms(5);
    }
}

static bool restore_opcode(const struct game *game) {
    const uintptr_t address = IMAGE_BASE + APPLY_CALL_RVA;
    for (;;) {
        uint8_t observed, original = ORIGINAL_OPCODE;
        if (trace_read(game->pid, address, &observed, 1) &&
            (observed == original || (observed == BREAKPOINT_BYTE &&
             trace_write(game->pid, PIOD_WRITE_I, address, &original, 1)))) return true;
        if (game_liveness(game) == 0) return false;
        log_line("ERROR cannot restore verified call opcode at %#" PRIxPTR "; keeping trace stopped", address);
        sleep_ms(1000);
    }
}

static void detach_game(const struct game *game, int signal_number) {
    while (ptrace(PT_DETACH, game->pid, (caddr_t)1, signal_number) != 0) {
        if (game_liveness(game) == 0) return;
        log_line("ERROR PT_DETACH pid=%d errno=%d; retrying cleanup", (int)game->pid, errno);
        sleep_ms(1000);
    }
    log_line("DETACHED pid=%d", (int)game->pid);
}

static void apply_boot_preset(const struct game *game, struct applied *result) {
    const pid_t pid = game->pid;
    const uintptr_t address = IMAGE_BASE + APPLY_CALL_RVA;
    if (!overlay_clear()) {
        log_line("SKIP overlay exists or cannot be checked at %s", OVERLAY_PATH);
        return;
    }
    if (game_liveness(game) != 1 || !has_title_id(pid)) return;
    if (ptrace(PT_ATTACH, pid, NULL, 0) != 0) {
        log_line("ERROR PT_ATTACH pid=%d errno=%d; a debugger-authorized loader is required", (int)pid, errno);
        return;
    }
    bool cancelled = false;
    bool sent_stop = false;
    int caught = 0;
    if (!wait_stopped(game, false, &cancelled, &sent_stop, &caught)) return;
    if (caught != SIGSTOP || cancelled || stopping || !fingerprint(pid) || !base_before_apply(pid)) {
        detach_game(game, caught == SIGSTOP ? 0 : caught);
        return;
    }
    uint8_t breakpoint = BREAKPOINT_BYTE;
    if (!trace_write(pid, PIOD_WRITE_I, address, &breakpoint, 1) ||
        ptrace(PT_CONTINUE, pid, (caddr_t)1, 0) != 0) {
        log_line("ERROR could not arm/continue debugger breakpoint at %#" PRIxPTR, address);
        if (restore_opcode(game)) detach_game(game, 0);
        return;
    }
    log_line("ARMED pid=%d address=%#" PRIxPTR, (int)pid, address);
    if (!wait_stopped(game, true, &cancelled, &sent_stop, &caught) || !restore_opcode(game)) return;
    if (sent_stop && caught == SIGSTOP) caught = 0;
    else if (sent_stop && kill(pid, SIGCONT) != 0 && errno != ESRCH)
        log_line("ERROR clearing pending cleanup stop pid=%d errno=%d", (int)pid, errno);

    if (caught == SIGTRAP) {
        struct ptrace_lwpinfo lwp;
        struct reg regs;
        while (ptrace(PT_LWPINFO, pid, (caddr_t)&lwp, (int)sizeof(lwp)) != 0 ||
               ptrace(PT_GETREGS, lwp.pl_lwpid, (caddr_t)&regs, 0) != 0) {
            if (game_liveness(game) == 0) return;
            log_line("ERROR reading stopped thread state for pid=%d; retrying cleanup", (int)pid);
            sleep_ms(1000);
        }
        if ((uintptr_t)regs.r_rip == address + 1) {
            regs.r_rip = (int64_t)address;
            while (ptrace(PT_SETREGS, lwp.pl_lwpid, (caddr_t)&regs, 0) != 0) {
                if (game_liveness(game) == 0) return;
                log_line("ERROR restoring stopped RIP for pid=%d; retrying cleanup", (int)pid);
                sleep_ms(1000);
            }
            caught = 0;
            struct config cfg;
            unsigned line;
            if (!cancelled && !stopping && load_config(&cfg, &line) == 1 && cfg.enabled && !cfg.unhook &&
                has_changes(&cfg) && overlay_clear() && fingerprint(pid) && base_before_apply(pid)) {
                stage_preset(game, &regs, &cfg, result);
            } else {
                log_line("SKIP preset at breakpoint; original call restored");
            }
        } else {
            log_line("WARNING preserving unrelated SIGTRAP at RIP=%#" PRIx64, (uint64_t)regs.r_rip);
        }
    } else if (caught) {
        log_line("WARNING preserving unrelated stop signal=%d; boot apply skipped", caught);
    }
    detach_game(game, caught);
}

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
    FILE *pid_file = fopen(PID_PATH, "w");
    if (!pid_file) { close(lock); return 1; }
    int pid_written = fprintf(pid_file, "%d\n", (int)getpid());
    if (fclose(pid_file) != 0 || pid_written < 0) { close(lock); return 1; }
    log_line("gfx-unlock resident pid=%d target=PPSA38500 v01.002.001", (int)getpid());

    struct game last_game = {0};
    int known_census = find_game(&last_game) >= 0;
    if (last_game.pid > 0)
        log_line("RUNNING pid=%d detected at daemon launch; boot overrides require a game restart", (int)last_game.pid);
    struct applied applied = {0};
    struct config cfg = {0}, last_cfg = {0};
    bool announced = false, disabled_ack = false, waiting = false;
    bool bad_census = !known_census;
    int previous_status = -2;
    uint64_t next_config = 0;
    int status = 0;
    for (;;) {
        int tracked_alive = last_game.pid ? game_liveness(&last_game) : 0;
        uint64_t now = now_ms();
        if (now >= next_config) {
            unsigned line;
            status = load_config(&cfg, &line);
            next_config = now + 300;
            if (status == 1 && (!announced || memcmp(&cfg, &last_cfg, sizeof(cfg)) != 0 || previous_status != 1)) {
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

        if (applied.game.pid > 0) {
            int alive = same_game(&last_game, &applied.game) ? tracked_alive : game_liveness(&applied.game);
            if (!alive) {
                log_line("PRESET released with game pid=%d", (int)applied.game.pid);
                applied = (struct applied){0};
            } else if (alive > 0) {
                read_back(&applied);
            }
        }
        bool requested_exit = stopping || (status == 1 && cfg.unhook);
        bool enabled = status == 1 && cfg.enabled && !requested_exit;
        const char *token = cfg.token[0] ? cfg.token : "-";
        if (!enabled) {
            if (applied.game.pid > 0 && !waiting && (requested_exit || status == 1)) {
                log_line("RESTORE pending pid=%d; close GTA VI to discard the applied boot preset", (int)applied.game.pid);
                waiting = true;
            }
            if (!applied.game.pid && requested_exit) break;
            if (!applied.game.pid && status == 1 && !disabled_ack) {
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
                    if (known_census && enabled && has_changes(&cfg) && !applied.game.pid)
                        apply_boot_preset(&game, &applied);
                    else
                        log_line("OBSERVED pid=%d; boot override deferred until the next launch", (int)game.pid);
                }
                last_game = game;
                known_census = true;
            }
        }
        sleep_ms(enabled && !last_game.pid ? 60 : 200);
    }
    if (unlink(PID_PATH) != 0 && errno != ENOENT) {
        log_line("ERROR removing daemon.pid errno=%d", errno);
        close(lock);
        return 1;
    }
    log_line("GFX_UNLOCK EXIT COMPLETE token=%s", cfg.token[0] ? cfg.token : "-");
    close(lock);
    return 0;
}
