/* Mandy Face-Only companion for GTA VI PS5 PPSA38500 01.002.001.
 * Original wardrobe hook and independently gated Lucia session adjustments.
 * The sculptor uses no extra game hooks or persistent outfit records. */

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>

#include "mandy_patch_spec.h"
#include "body_morph.h"
#include "body_http.h"
#include "../build/cave_42deb0.h"

#define AUTHID_DEBUGGER UINT64_C(0x4800000000010003)
#define CHUNK_ITEMS     720u
#define MAX_SLOTS_SCAN  64u

typedef struct {
    char pad[45];
    char msg[3075];
} notify_req_t;

int sceKernelSendNotificationRequest(int, notify_req_t *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);

static struct daemon_cfg g_cfg;

static uint64_t g_dmap = 0;
static uint64_t g_cr3  = 0;
static pid_t    g_cr3_pid = -1;
static bool     g_game_paused = false;
static uint64_t g_resume_settle_until = 0;
static time_t   g_last_wall_s = 0;
static uint64_t g_last_mono_ms = 0;

static void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_msg(const char *fmt, ...) {
    char body[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    klog_printf("[mandy-face] %s\n", body);

    const char *lpath = g_cfg.log_path[0] ? g_cfg.log_path : MANDY_DEFAULT_LOG_PATH;
    int fd = open(lpath, O_WRONLY | O_CREAT | O_APPEND, 0777);
    if (fd >= 0) {
        time_t now = time(NULL);
        struct tm tm_local;
        char stamp[40];
        if (localtime_r(&now, &tm_local)) {
            size_t sn = strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S ", &tm_local);
            (void)!write(fd, stamp, sn);
        }
        (void)!write(fd, body, strlen(body));
        (void)!write(fd, "\n", 1);
        close(fd);
    }
}

static void send_notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void send_notify(const char *fmt, ...) {
    char text[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);

    log_msg("NOTIFY: %s", text);
    if (!g_cfg.notify)
        return;

    notify_req_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.msg, sizeof(req.msg), "Mandy Face: %s", text);
    (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static void sleep_ms(int ms) {
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

static bool file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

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

/* -------------------------------------------------------------------------
 * Configuration (/data/mandy-face/config.txt)
 * ------------------------------------------------------------------------- */
/* Remember the last observed bytes separately from unsaved LAN edits.
 * A repeated watcher poll must not revert a drag. Only a new valid disk
 * snapshot or a successful explicit save supersedes the in-memory version. */
static char disk_config[BODY_CONFIG_CAP];
static size_t disk_length;
static bool disk_known, disk_invalid;
static bool config_dirty;

static bool atomic_replace(const char *path, const char *data, size_t length) {
    const char *tmp = MANDY_CONFIG_PATH ".tmp";
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, length, f) == length && fflush(f) == 0;
    if (fclose(f) != 0)
        ok = false;
    if (ok && rename(tmp, path) == 0)
        return true;
    (void)unlink(tmp);
    return false;
}

static bool save_config(void) {
    char text[BODY_CONFIG_CAP];
    size_t len = body_config_format(&g_cfg, text, sizeof(text));
    if (!len || disk_invalid) {
        log_msg("WARNING: save blocked by invalid configuration");
        return false;
    }
    /* Reject a pending external edit (especially a rollback request) rather
     * than clobbering it between two watcher ticks. */
    if (disk_known) {
        char check[BODY_CONFIG_CAP];
        FILE *f = fopen(MANDY_CONFIG_PATH, "rb");
        if (!f)
            return false;
        size_t n = fread(check, 1, sizeof(check), f);
        bool same = !ferror(f) && n == disk_length && !memcmp(check, disk_config, n);
        fclose(f);
        if (!same || !atomic_replace(MANDY_CONFIG_PATH ".prev", check, n)) {
            log_msg("WARNING: config changed externally or previous copy could not be saved");
            return false;
        }
    } else if (file_exists(MANDY_CONFIG_PATH)) {
        return false;
    }
    if (!atomic_replace(MANDY_CONFIG_PATH, text, len)) {
        log_msg("WARNING: atomic save failed (errno=%d)", errno);
        return false;
    }
    memcpy(disk_config, text, len);
    disk_length = len;
    disk_known = true;
    config_dirty = false;
    return true;
}

static void reload_config(bool first_load) {
    FILE *f = fopen(MANDY_CONFIG_PATH, "rb");
    if (!f) {
        if (first_load && errno == ENOENT) {
            if (save_config())
                log_msg("created defaults at %s", MANDY_CONFIG_PATH);
        } else if (!disk_invalid) {
            log_msg("WARNING: config unreadable (errno=%d), keeping active settings", errno);
            disk_invalid = true;
        }
        return;
    }
    char text[BODY_CONFIG_CAP];
    size_t len = fread(text, 1, sizeof(text), f);
    bool failed = ferror(f) != 0;
    fclose(f);
    if (failed || len == sizeof(text)) {
        if (!disk_invalid)
            log_msg("WARNING: config unreadable or too large, keeping active settings");
        disk_invalid = true;
        return;
    }
    if (disk_known && len == disk_length && !memcmp(text, disk_config, len) && !disk_invalid)
        return;
    enum body_config_result result = body_config_parse(&g_cfg, text, len);
    if (result == BODY_CONFIG_INVALID) {
        if (!disk_invalid)
            log_msg("WARNING: invalid config, keeping the last valid snapshot");
        disk_invalid = true;
        return;
    }
    memcpy(disk_config, text, len);
    disk_known = true;
    disk_invalid = false;
    disk_length = len;
    if (result == BODY_CONFIG_IGNORED) {
        log_msg("config contains no recognized settings, keeping active settings");
        return;
    }
    config_dirty = false;
    log_msg("config accepted: face=%d body=%d lan=%d port=%d",
            g_cfg.enabled, g_cfg.body_enabled, g_cfg.body_lan, g_cfg.body_port);
}

/* -------------------------------------------------------------------------
 * Process & Memory Access (mdbg primary + kernel direct-map fallback)
 * ------------------------------------------------------------------------- */
static bool pid_status(pid_t pid, bool *out_suspended, bool require_eboot) {
    if (out_suspended)
        *out_suspended = false;
    if (pid <= 0)
        return false;
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid};
    union {
        struct kinfo_proc kp;
        uint8_t raw[8192];
    } u;
    size_t len = sizeof(u);
    if (sysctl(mib, 4, u.raw, &len, NULL, 0) != 0 || len < sizeof(u.kp))
        return false;
    if (u.kp.ki_pid != pid || u.kp.ki_stat == 5 /* SZOMB */)
        return false;
    if (require_eboot && strstr(u.kp.ki_comm, "eboot") == NULL)
        return false;
    if (out_suspended)
        *out_suspended = (u.kp.ki_stat == 4 /* SSTOP */) || ((u.kp.ki_flag & 0xE0000 /* P_STOPPED */) != 0);
    return true;
}

static bool pid_alive(pid_t pid) {
    return pid_status(pid, NULL, false);
}

static void check_rest_clock_jump(uint64_t now) {
    time_t wall = time(NULL);
    if (g_last_wall_s > 0 && g_last_mono_ms > 0) {
        int64_t wall_d = (int64_t)(wall - g_last_wall_s);
        int64_t mono_d = (int64_t)((now >= g_last_mono_ms ? now - g_last_mono_ms : 0) / 1000u);
        if (wall_d - mono_d > 5 || wall_d > 15) {
            g_cr3_pid = -1;
            if (now + 5000u > g_resume_settle_until)
                g_resume_settle_until = now + 5000u;
            log_msg("Rest Mode clock jump detected (wall+%lld s, mono+%lld s): settling 5 s",
                    (long long)wall_d, (long long)mono_d);
        }
    }
    g_last_wall_s = wall;
    g_last_mono_ms = now;
}

static pid_t find_gta_pid(void) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t len = 0;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) != 0 || len == 0)
        return -1;
    len += len / 4;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf)
        return -1;
    if (sysctl(mib, 4, buf, &len, NULL, 0) != 0) {
        free(buf);
        return -1;
    }

    pid_t found = -1;
    for (size_t off = 0; off + sizeof(struct kinfo_proc) <= len;) {
        const struct kinfo_proc *ki = (const struct kinfo_proc *)(buf + off);
        if (ki->ki_structsize <= 0 || (size_t)ki->ki_structsize > len - off)
            break;
        if (ki->ki_pid > 0 && ki->ki_stat != 5 && strstr(ki->ki_comm, "eboot") != NULL) {
            uint8_t info[0x100];
            memset(info, 0, sizeof(info));
            if (sceKernelGetAppInfo(ki->ki_pid, info) == 0) {
                for (size_t i = 0; i + 9 <= sizeof(info); i++) {
                    if (memcmp(info + i, MANDY_TITLE_ID, 9) == 0) {
                        found = ki->ki_pid;
                        break;
                    }
                }
            }
        }
        off += (size_t)ki->ki_structsize;
    }
    free(buf);
    return found;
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

static bool init_phys_cr3(pid_t pid) {
    if (g_game_paused)
        return false;
    if (g_cr3_pid == pid && g_cr3 != 0 && g_dmap != 0)
        return true;
    intptr_t proc = kernel_get_proc(pid);
    if (!proc || !KERNEL_OFFSET_VMSPACE_VM_PMAP)
        return false;
    uint64_t vms = (uint64_t)kernel_getlong(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    uint64_t d[2] = {0, 0};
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
    if (g_game_paused)
        return -1;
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

static int mem_read(pid_t pid, uint64_t va, void *dst, size_t len) {
    if (g_game_paused)
        return -1;
    if (mdbg_copyout(pid, (intptr_t)va, dst, len) == 0)
        return 0;
    return phys_rw(pid, va, dst, len, false);
}

/* For .text code writes, prefer direct-map phys_rw FIRST (matching vi-patch.elf) so we never
 * collide with ShadowMount+ MDBG or ps5-mvexport.elf mdbg/CoW state on the shared .text vnode page. */
static int text_write_verified(pid_t pid, uint64_t va, const void *src, size_t len, const char *label) {
    if (g_game_paused)
        return -1;
    uint8_t *verify_buf = (uint8_t *)malloc(len ? len : 1);
    if (!verify_buf)
        return -1;

    int rc = phys_rw(pid, va, (void *)(uintptr_t)src, len, true);
    if (rc != 0 || phys_rw(pid, va, verify_buf, len, false) != 0 || memcmp(verify_buf, src, len) != 0) {
        rc = mdbg_copyin(pid, src, (intptr_t)va, len);
        if (rc != 0 || mem_read(pid, va, verify_buf, len) != 0 || memcmp(verify_buf, src, len) != 0) {
            log_msg("ERROR: verified text write failed for %s at %#llx (%zu bytes)",
                    label ? label : "text", (unsigned long long)va, len);
            free(verify_buf);
            return -1;
        }
    }

    free(verify_buf);
    return 0;
}

static int mem_write_verified(pid_t pid, uint64_t va, const void *src, size_t len, const char *label) {
    if (g_game_paused)
        return -1;
    uint8_t *verify_buf = (uint8_t *)malloc(len ? len : 1);
    if (!verify_buf)
        return -1;

    int rc = phys_rw(pid, va, (void *)(uintptr_t)src, len, true);
    if (rc != 0 || mem_read(pid, va, verify_buf, len) != 0 || memcmp(verify_buf, src, len) != 0) {
        rc = mdbg_copyin(pid, src, (intptr_t)va, len);
        if (rc != 0 || mem_read(pid, va, verify_buf, len) != 0 || memcmp(verify_buf, src, len) != 0) {
            log_msg("ERROR: verified write failed for %s at %#llx (%zu bytes)",
                    label ? label : "mem", (unsigned long long)va, len);
            free(verify_buf);
            return -1;
        }
    }

    free(verify_buf);
    return 0;
}

static bool valid_user_ptr(uint64_t p) {
    return p >= UINT64_C(0x100000) && p < UINT64_C(0x0000800000000000) && (p & 3ULL) == 0;
}

/* -------------------------------------------------------------------------
 * Wardrobe Slot Sweep (applies or restores all 17 parent + flattened child fields)
 * ------------------------------------------------------------------------- */
static void build_bss_image(struct mandy_bss_block *out, int enabled) {
    memset(out, 0, sizeof(*out));
    out->magic           = MANDY_MAGIC;
    out->enabled         = enabled ? 1u : 0u;
    out->new_head_tag    = MANDY_HEAD_TAG_VAL;
    out->base_state_name = MANDY_BASE_STATE_HASH;
    out->new_face_albedo = MANDY_FACE_ALBEDO_GUID;
    out->new_face_normal = MANDY_FACE_NORMAL_GUID;
    out->old_detail_tex  = LUCIA_FACE_DETAIL_MAIN;
    out->new_detail_tex  = MANDY_FACE_DETAIL_GUID;
    out->new_eye_geom    = MANDY_EYE_GEOM_GUID;
    out->new_eye_albedo  = MANDY_EYE_ALBEDO_GUID;
    out->id_bitmask64    = MANDY_ID_BITMASK64;
    memcpy(out->rules, MANDY_DEFAULT_RULES, sizeof(MANDY_DEFAULT_RULES));
}

static int patch_remote_u32(pid_t pid, uint64_t va, uint32_t old_v, uint32_t new_v, bool enable) {
    uint32_t cur = 0;
    if (mem_read(pid, va, &cur, sizeof(cur)) != 0)
        return 0;
    const uint32_t expect = enable ? old_v : new_v;
    const uint32_t target = enable ? new_v : old_v;
    if (cur != expect)
        return 0;
    return (mem_write_verified(pid, va, &target, sizeof(target), "slot_u32") == 0) ? 1 : 0;
}

static int patch_remote_u64(pid_t pid, uint64_t va, uint64_t old_v, uint64_t new_v, bool enable) {
    uint64_t cur = 0;
    if (mem_read(pid, va, &cur, sizeof(cur)) != 0)
        return 0;
    const uint64_t expect = enable ? old_v : new_v;
    const uint64_t target = enable ? new_v : old_v;
    if (cur != expect)
        return 0;
    return (mem_write_verified(pid, va, &target, sizeof(target), "slot_u64") == 0) ? 1 : 0;
}

static int patch_remote_tag(pid_t pid, const struct rage_item *it, uint32_t tag_key,
                            uint32_t old_v, uint32_t new_v, bool enable) {
    if (it->tags_count == 0 || it->tags_count > 256u || !valid_user_ptr(it->tags_ptr))
        return 0;
    struct rage_tag_entry tags[256];
    const size_t bytes = (size_t)it->tags_count * sizeof(struct rage_tag_entry);
    if (mem_read(pid, it->tags_ptr, tags, bytes) != 0)
        return 0;
    for (uint16_t i = 0; i < it->tags_count; i++) {
        if (tags[i].key == tag_key) {
            if (tags[i].values_cnt == 0 || !valid_user_ptr(tags[i].values_ptr))
                return 0;
            return patch_remote_u32(pid, tags[i].values_ptr, old_v, new_v, enable);
        }
    }
    return 0;
}

static int apply_rule_to_item(pid_t pid, const struct rage_item *it,
                              const struct mandy_item_rule *rule, bool enable) {
    int changed = 0;

    if (rule->flags & MANDY_RF_HEAD_TAG) {
        changed += patch_remote_tag(pid, it, MANDY_TAG_KEY_HEAD_REF,
                                    rule->old_head_tag, MANDY_HEAD_TAG_VAL, enable);
    }
    if (rule->flags & MANDY_RF_HEAD_ALIAS) {
        changed += patch_remote_tag(pid, it, MANDY_TAG_KEY_HEAD_ALIAS,
                                    rule->old_head_tag, MANDY_HEAD_TAG_VAL, enable);
    }

    if (it->states_count <= 0 || it->states_count > 32 || !valid_user_ptr(it->states_ptr))
        return changed;

    for (int32_t s = 0; s < it->states_count; s++) {
        const uint64_t state_va = it->states_ptr + (uint64_t)s * sizeof(struct rage_state);
        struct rage_state st;
        if (mem_read(pid, state_va, &st, sizeof(st)) != 0)
            break;
        if (st.name != MANDY_BASE_STATE_HASH)
            continue;

        if (rule->flags & MANDY_RF_EYE_GEOM_ALB) {
            changed += patch_remote_u64(pid, state_va + offsetof(struct rage_state, geometry),
                                        rule->old_guid_a, MANDY_EYE_GEOM_GUID, enable);
            changed += patch_remote_u64(pid, state_va + offsetof(struct rage_state, albedo),
                                        rule->old_guid_b, MANDY_EYE_ALBEDO_GUID, enable);
        }
        if (rule->flags & MANDY_RF_FACE_ALB_NRM) {
            changed += patch_remote_u64(pid, state_va + offsetof(struct rage_state, albedo),
                                        rule->old_guid_a, MANDY_FACE_ALBEDO_GUID, enable);
            changed += patch_remote_u64(pid, state_va + offsetof(struct rage_state, normal),
                                        rule->old_guid_b, MANDY_FACE_NORMAL_GUID, enable);
        }
        if (rule->flags & MANDY_RF_BODY_ALBEDO) {
            changed += patch_remote_u64(pid, state_va + offsetof(struct rage_state, albedo),
                                        rule->old_guid_a, rule->old_guid_b, enable);
        }
        if ((rule->flags & MANDY_RF_DETAIL_TEX) &&
            st.ktex_count > 0 && st.ktex_count <= 256u && valid_user_ptr(st.ktex_ptr)) {
            struct rage_ktex_entry ktex[256];
            if (mem_read(pid, st.ktex_ptr, ktex, (size_t)st.ktex_count * sizeof(ktex[0])) == 0) {
                for (uint16_t k = 0; k < st.ktex_count; k++) {
                    if (ktex[k].key == MANDY_KTEX_KEY_DETAIL && valid_user_ptr(ktex[k].val_obj)) {
                        changed += patch_remote_u64(pid, ktex[k].val_obj + 0x08u,
                                                    LUCIA_FACE_DETAIL_MAIN, MANDY_FACE_DETAIL_GUID, enable);
                        break;
                    }
                }
            }
        }
        break;
    }

    return changed;
}

static int sweep_wardrobe_slots(pid_t pid, uint64_t base, bool enable, uint32_t *out_slots_seen) {
    uint32_t slots_count = 0;
    uint64_t slots_ptr   = 0;
    if (mem_read(pid, base + MANDY_SLOTS_COUNT_RVA, &slots_count, sizeof(slots_count)) != 0 ||
        mem_read(pid, base + MANDY_SLOTS_PTR_RVA, &slots_ptr, sizeof(slots_ptr)) != 0) {
        return -1;
    }
    if (out_slots_seen)
        *out_slots_seen = slots_count;
    if (slots_count == 0 || !valid_user_ptr(slots_ptr))
        return 0;
    if (slots_count > MAX_SLOTS_SCAN)
        slots_count = MAX_SLOTS_SCAN;

    static struct rage_item chunk[CHUNK_ITEMS];
    const uint64_t expected_vt = base + MANDY_ITEM_SLOT_VTABLE_RVA;
    int total_changed = 0;

    for (uint32_t s = 0; s < slots_count; s++) {
        struct rage_item_slot slot;
        const uint64_t slot_va = slots_ptr + (uint64_t)s * sizeof(slot);
        if (mem_read(pid, slot_va, &slot, sizeof(slot)) != 0)
            continue;
        if (!slot.is_loaded || slot.items_count == 0 || slot.items_count > 65536u)
            continue;
        if (slot.vtable != expected_vt || !valid_user_ptr(slot.items_ptr))
            continue;

        int slot_changed = 0;
        for (uint32_t idx = 0; idx < slot.items_count; idx += CHUNK_ITEMS) {
            uint32_t n = slot.items_count - idx;
            if (n > CHUNK_ITEMS)
                n = CHUNK_ITEMS;
            const uint64_t cva = slot.items_ptr + (uint64_t)idx * sizeof(struct rage_item);
            if (mem_read(pid, cva, chunk, (size_t)n * sizeof(struct rage_item)) != 0)
                break;

            for (uint32_t i = 0; i < n; i++) {
                const uint32_t id = chunk[i].id;
                if (((MANDY_ID_BITMASK64 >> (id & 63u)) & 1ULL) == 0ULL)
                    continue;
                for (uint32_t r = 0; r < MANDY_RULE_COUNT; r++) {
                    if (MANDY_DEFAULT_RULES[r].item_id == id) {
                        slot_changed += apply_rule_to_item(pid, &chunk[i], &MANDY_DEFAULT_RULES[r], enable);
                        break;
                    }
                }
            }
        }

        if (slot_changed > 0) {
            log_msg("slot[%u] (%u items): %s %d field(s)",
                    s, slot.items_count, enable ? "applied Mandy to" : "restored Lucia in", slot_changed);
            total_changed += slot_changed;
        }
    }

    return total_changed;
}

/* -------------------------------------------------------------------------
 * Hook Installation & Live Rollback
 * ------------------------------------------------------------------------- */
static void build_hook_jmp8(uint8_t out8[8]) {
    const int32_t rel32 = (int32_t)(MANDY_CAVE_RVA - (MANDY_HOOK_RVA + MANDY_HOOK_LEN));
    out8[0] = 0xE9u;
    memcpy(out8 + 1, &rel32, sizeof(rel32));
    memcpy(out8 + 5, MANDY_HOOK_TRAIL3, 3);
}

static void check_fullswap_conflict(pid_t pid, uint64_t base) {
    uint8_t cur[5] = {0};
    if (mem_read(pid, base + VIPATCH_FULLSWAP_HOOK_RVA, cur, sizeof(cur)) == 0) {
        if (memcmp(cur, VIPATCH_FULLSWAP_ORIG5, sizeof(cur)) != 0) {
            log_msg("WARNING: full-ped swap hook at 0x%x is ACTIVE (%02x %02x %02x %02x %02x)! "
                    "Disable 'Mandy replaces Lucia' in vipatch.txt AND 'Mandy 替换 Lucia' in onionhen "
                    "so Lucia keeps her own body and wardrobe!",
                    VIPATCH_FULLSWAP_HOOK_RVA, cur[0], cur[1], cur[2], cur[3], cur[4]);
            send_notify("WARNING: Disable full Mandy swap in onionhen/vipatch!");
        }
    }
}

static bool install_or_sync_patch(pid_t pid, uint64_t base, int enabled) {
    if (sizeof(g_mandy_cave_code) > MANDY_CAVE_MAX_SIZE) {
        log_msg("ABORT: cave code (%zu B) exceeds max reservation (%u B)",
                sizeof(g_mandy_cave_code), MANDY_CAVE_MAX_SIZE);
        return false;
    }

    uint8_t hook_cur[8]  = {0};
    uint8_t hook_orig[8] = {0};
    uint8_t hook_jmp[8]  = {0};
    memcpy(hook_orig, MANDY_HOOK_ORIG5, 5);
    memcpy(hook_orig + 5, MANDY_HOOK_TRAIL3, 3);
    build_hook_jmp8(hook_jmp);

    if (mem_read(pid, base + MANDY_HOOK_RVA, hook_cur, sizeof(hook_cur)) != 0) {
        log_msg("ABORT: cannot read hook site 0x%x", MANDY_HOOK_RVA);
        return false;
    }

    const bool hook_is_orig = (memcmp(hook_cur, hook_orig, sizeof(hook_cur)) == 0);
    const bool hook_is_ours = (memcmp(hook_cur, hook_jmp, sizeof(hook_cur)) == 0);
    if (!hook_is_orig && !hook_is_ours) {
        log_msg("ABORT: hook site 0x%x unexpected bytes (%02x %02x %02x %02x %02x %02x %02x %02x); "
                "wrong game build or conflicting hook — skipping cleanly",
                MANDY_HOOK_RVA,
                hook_cur[0], hook_cur[1], hook_cur[2], hook_cur[3],
                hook_cur[4], hook_cur[5], hook_cur[6], hook_cur[7]);
        send_notify("Skipped (unexpected eboot bytes at 0x42DF66)");
        return false;
    }

    uint8_t cave_cur[MANDY_CAVE_MAX_SIZE];
    if (mem_read(pid, base + MANDY_CAVE_RVA, cave_cur, sizeof(cave_cur)) != 0) {
        log_msg("ABORT: cannot read cave 0x%x..0x%x",
                MANDY_CAVE_RVA, MANDY_CAVE_RVA + MANDY_CAVE_MAX_SIZE);
        return false;
    }

    bool cave_all_zero = true;
    for (size_t i = 0; i < sizeof(cave_cur); i++) {
        if (cave_cur[i] != 0) {
            cave_all_zero = false;
            break;
        }
    }

    bool cave_is_ours = (memcmp(cave_cur, g_mandy_cave_code, sizeof(g_mandy_cave_code)) == 0);
    if (cave_is_ours) {
        for (size_t i = sizeof(g_mandy_cave_code); i < sizeof(cave_cur); i++) {
            if (cave_cur[i] != 0) {
                cave_is_ours = false;
                break;
            }
        }
    }

    if (!cave_all_zero && !cave_is_ours) {
        log_msg("ABORT: cave 0x%x..0x%x is occupied by foreign bytes (head=%02x%02x%02x%02x); refusing overwrite",
                MANDY_CAVE_RVA, MANDY_CAVE_RVA + MANDY_CAVE_MAX_SIZE,
                cave_cur[0], cave_cur[1], cave_cur[2], cave_cur[3]);
        send_notify("Skipped (cave 0x8F6A980 occupied)");
        return false;
    }

    check_fullswap_conflict(pid, base);

    /* 1. Write .bss control + rule table first (preserving telemetry if already initialized) */
    struct mandy_bss_block bss_img;
    build_bss_image(&bss_img, enabled);

    struct mandy_bss_block prev_bss;
    if (mem_read(pid, base + MANDY_BSS_RVA, &prev_bss, sizeof(prev_bss)) == 0 &&
        prev_bss.magic == MANDY_MAGIC) {
        bss_img.apply_hits   = prev_bss.apply_hits;
        bss_img.restore_hits = prev_bss.restore_hits;
        bss_img.lookup_hits  = prev_bss.lookup_hits;
    }

    if (mem_write_verified(pid, base + MANDY_BSS_RVA, &bss_img, sizeof(bss_img), "bss_ctrl") != 0)
        return false;

    /* 2. Write padded cave code at 0x08F6A980 via direct-map phys_rw */
    if (!cave_is_ours) {
        uint8_t cave_img[MANDY_CAVE_MAX_SIZE];
        memset(cave_img, 0, sizeof(cave_img));
        memcpy(cave_img, g_mandy_cave_code, sizeof(g_mandy_cave_code));
        if (text_write_verified(pid, base + MANDY_CAVE_RVA, cave_img, sizeof(cave_img), "cave_42deb0") != 0)
            return false;
    }

    /* 3. Install 8-byte intra-cacheline jump at 0x0042DF66 last via direct-map phys_rw */
    if (!hook_is_ours) {
        if (text_write_verified(pid, base + MANDY_HOOK_RVA, hook_jmp, sizeof(hook_jmp), "hook_42df66") != 0)
            return false;
    }

    /* 4. Sweep any wardrobe slots already loaded (0 if installed early at boot; daemon sweeps again once Slot 0 loads) */
    uint32_t slots_seen = 0;
    int swept = sweep_wardrobe_slots(pid, base, enabled != 0, &slots_seen);
    log_msg("patch active in pid=%d base=%#llx (enabled=%d, cave=%zu B, slots=%u, swept=%d)",
            (int)pid, (unsigned long long)base, enabled, sizeof(g_mandy_cave_code), slots_seen, swept);
    send_notify("%s (PID %d)", enabled ? "Enabled (Lucia face+skin -> Mandy)" : "Standby (stock Lucia)", (int)pid);
    return true;
}

static void unhook_and_restore_game(pid_t pid, uint64_t base) {
    if (!pid_alive(pid) || !base)
        return;

    log_msg("unhooking and restoring stock Lucia in pid=%d base=%#llx...", (int)pid, (unsigned long long)base);

    /* 1. Disarm cave first */
    uint32_t zero_u32 = 0;
    (void)mem_write_verified(pid, base + MANDY_BSS_RVA + offsetof(struct mandy_bss_block, enabled),
                             &zero_u32, sizeof(zero_u32), "bss_disable");

    /* 2. Restore original 0x0042DF66 instruction if our jump is present */
    uint8_t hook_cur[8]  = {0};
    uint8_t hook_jmp[8]  = {0};
    uint8_t hook_orig[8] = {0};
    build_hook_jmp8(hook_jmp);
    memcpy(hook_orig, MANDY_HOOK_ORIG5, 5);
    memcpy(hook_orig + 5, MANDY_HOOK_TRAIL3, 3);

    if (mem_read(pid, base + MANDY_HOOK_RVA, hook_cur, sizeof(hook_cur)) == 0 &&
        memcmp(hook_cur, hook_jmp, sizeof(hook_cur)) == 0) {
        (void)text_write_verified(pid, base + MANDY_HOOK_RVA, hook_orig, sizeof(hook_orig), "unhook_42df66");
    }

    /* 3. Allow any thread already inside cave_42deb0 (< 1 us path) to exit before zeroing cave */
    sleep_ms(50);

    struct mandy_bss_block final_bss;
    if (mem_read(pid, base + MANDY_BSS_RVA, &final_bss, sizeof(final_bss)) == 0 &&
        final_bss.magic == MANDY_MAGIC) {
        log_msg("telemetry before unhook: lookups=%llu applied=%llu restored=%llu",
                (unsigned long long)final_bss.lookup_hits,
                (unsigned long long)final_bss.apply_hits,
                (unsigned long long)final_bss.restore_hits);
    }

    uint8_t zero_cave[MANDY_CAVE_MAX_SIZE];
    memset(zero_cave, 0, sizeof(zero_cave));
    uint8_t cur_cave[MANDY_CAVE_MAX_SIZE];
    if (mem_read(pid, base + MANDY_CAVE_RVA, cur_cave, sizeof(cur_cave)) == 0 &&
        memcmp(cur_cave, g_mandy_cave_code, sizeof(g_mandy_cave_code)) == 0) {
        (void)text_write_verified(pid, base + MANDY_CAVE_RVA, zero_cave, sizeof(zero_cave), "zero_cave");
    }

    uint8_t zero_bss[sizeof(struct mandy_bss_block)];
    memset(zero_bss, 0, sizeof(zero_bss));
    (void)mem_write_verified(pid, base + MANDY_BSS_RVA, zero_bss, sizeof(zero_bss), "zero_bss");

    /* 4. Restore all loaded wardrobe slots in RAM back to stock Lucia */
    uint32_t slots_seen = 0;
    int restored = sweep_wardrobe_slots(pid, base, false, &slots_seen);
    log_msg("unhook complete: restored %d field(s) across %u wardrobe slot(s)", restored, slots_seen);
    send_notify("Restored stock Lucia & unhooked");
}

/* -------------------------------------------------------------------------
 * Loopback Lock Socket (UDP 127.0.0.1:47997) & PID Lifecycle
 * ------------------------------------------------------------------------- */
static void send_control_datagram(const char *cmd) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
        return;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family      = AF_INET;
    dst.sin_port        = htons(MANDY_LOCK_PORT);
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    (void)sendto(s, cmd, strlen(cmd), 0, (struct sockaddr *)&dst, sizeof(dst));
    close(s);
}

static int acquire_lock_socket(void) {
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(MANDY_LOCK_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    for (int attempt = 0; attempt < 2; attempt++) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0)
            return -1;
        if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0)
            return s;
        close(s);

        if (attempt == 0) {
            log_msg("existing instance holds UDP %d; requesting clean takeover...", MANDY_LOCK_PORT);
            send_control_datagram("TAKEOVER");
            for (int w = 0; w < 40; w++) {
                sleep_ms(50);
                int probe = socket(AF_INET, SOCK_DGRAM, 0);
                if (probe >= 0) {
                    if (bind(probe, (struct sockaddr *)&addr, sizeof(addr)) == 0)
                        return probe;
                    close(probe);
                }
            }
        }
    }
    return -1;
}

static void write_pid_file(void) {
    FILE *f = fopen(MANDY_PID_PATH, "w");
    if (f) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
    }
}

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static struct {
    pid_t pid;
    uint64_t base, install_at;
    bool installed, slot0_swept;
    int face_enabled;
    uint32_t slots;
} game;

static struct body_session body;
static int write_body_float(int pid, uint64_t address, float value) {
    if (g_game_paused || pid != game.pid || !game.installed || (address & 3u))
        return -1;
    /* Use a single data write. Prefer phys_rw (matching mem_write_verified) because
     * PS5 RAGE direct-memory heap pages (0x10_xxxx_xxxx) reject mdbg_copyin;
     * fall back to mdbg_copyin if CR3/dmap is unavailable. Never retry through a stale address. */
    if (phys_rw(pid, address, &value, sizeof(value), true) == 0)
        return 0;
    return mdbg_copyin(pid, &value, (intptr_t)address, sizeof(value));
}

static const struct body_io body_io = {.read = mem_read, .write_float = write_body_float};

static void sample_body(void) {
    struct body_status before = body.status;
    body_tick(&body, &body_io, game.installed ? game.pid : 0, game.base, &g_cfg);
    struct body_status *st = &body.status;
    if (!game.installed && game.pid > 0) {
        st->game_pid = game.pid;
        st->last_status = game.install_at ? "waiting_install" : "patch_unavailable";
    }
    if (!before.ped_state || before.game_pid != st->game_pid ||
        strcmp(before.ped_state, st->ped_state) || before.component != st->component ||
        before.comp_f0 != st->comp_f0 || before.comp_f1 != st->comp_f1 ||
        before.resolved_channels != st->resolved_channels || before.avail_mask != st->avail_mask ||
        before.descriptor_count != st->descriptor_count || before.model_guid != st->model_guid ||
        before.story_key != st->story_key ||
        (strcmp(before.last_status, st->last_status) &&
         (strstr(st->last_status, "failed") || strstr(st->last_status, "error") ||
          !strcmp(st->last_status, "invalid_scale") ||
          !strcmp(st->last_status, "binding_changed")))) {
        log_msg("body pid=%d state=%s guid=%016llX story=%08X C=%#llx comp_f0=%u comp_f1=%u "
                "N0=%u resolved=%u/36 avail=%09llX writes=%llu status=%s",
                st->game_pid, st->ped_state, (unsigned long long)st->model_guid, st->story_key,
                (unsigned long long)st->component, st->comp_f0, st->comp_f1, st->descriptor_count,
                st->resolved_channels, (unsigned long long)st->avail_mask,
                (unsigned long long)st->apply_count, st->last_status);
    }
}

static bool catalog_loaded(void) {
    uint64_t ptr = 0;
    struct rage_item_slot slot;
    return mem_read(game.pid, game.base + MANDY_SLOTS_PTR_RVA, &ptr, sizeof(ptr)) == 0 &&
           valid_user_ptr(ptr) && mem_read(game.pid, ptr, &slot, sizeof(slot)) == 0 &&
           slot.is_loaded == 1 && slot.items_count >= 1000;
}

static void sync_face(bool poll_slots) {
    bool changed = game.face_enabled != g_cfg.enabled;
    if (!changed && !poll_slots)
        return;
    if (changed) {
        uint32_t enable = g_cfg.enabled ? 1u : 0u;
        if (mem_write_verified(game.pid, game.base + MANDY_BSS_RVA +
                               offsetof(struct mandy_bss_block, enabled), &enable,
                               sizeof(enable), "bss_toggle") != 0)
            return;
        game.face_enabled = g_cfg.enabled;
    }

    uint32_t count = 0;
    (void)mem_read(game.pid, game.base + MANDY_SLOTS_COUNT_RVA, &count, sizeof(count));
    bool newly_ready = !game.slot0_swept && count && catalog_loaded();
    if (newly_ready)
        game.slot0_swept = true;
    if (changed || newly_ready || (game.slot0_swept && count && count != game.slots)) {
        uint32_t seen = 0;
        int swept = sweep_wardrobe_slots(game.pid, game.base, g_cfg.enabled != 0, &seen);
        game.slots = count;
        log_msg("face %s enabled=%d swept=%d slots=%u",
                changed ? "toggle" : "catalog update", g_cfg.enabled, swept, seen);
        if (changed)
            send_notify("%s", g_cfg.enabled ? "Enabled live" : "Disabled live (stock Lucia restored)");
    }
}

static void apply_live(void) {
    if (g_game_paused || now_ms() < g_resume_settle_until)
        return;
    if (game.installed) {
        if (!pid_alive(game.pid)) {
            game.installed = false;
            game.pid = 0;
        } else {
            sync_face(false);
        }
    }
    sample_body();
}

static const struct body_http_api api = {
    .cfg = &g_cfg, .status = &body.status, .dirty = &config_dirty,
    .save = save_config, .apply = apply_live
};

/* Preserve the original 1800 ms startup stagger without sleeping through
 * HTTP, STOP or TAKEOVER. The 500 ms watcher cadence is independent of I/O. */
static void watch_game(uint64_t now) {
    check_rest_clock_jump(now);
    if (game.pid > 0) {
        bool suspended = false;
        if (pid_status(game.pid, &suspended, true)) {
            if (suspended) {
                if (!g_game_paused) {
                    g_game_paused = true;
                    g_cr3_pid = -1;
                    log_msg("GTA VI (pid=%d) suspended (SSTOP): pausing all kernel/game access",
                            (int)game.pid);
                }
                return;
            }
            if (g_game_paused) {
                g_game_paused = false;
                g_cr3_pid = -1;
                if (now + 5000u > g_resume_settle_until)
                    g_resume_settle_until = now + 5000u;
                log_msg("GTA VI (pid=%d) resumed: settling 5 s before kernel/game access",
                        (int)game.pid);
                return;
            }
            if (now < g_resume_settle_until)
                return;
        } else {
            g_game_paused = false;
            log_msg("GTA VI (pid=%d) no longer active", (int)game.pid);
            memset(&game, 0, sizeof(game));
            g_cr3_pid = -1;
        }
    }
    if (now < g_resume_settle_until)
        return;
    if (game.pid == 0) {
        pid_t pid = find_gta_pid();
        if (pid > 0) {
            bool suspended = false;
            if (pid_status(pid, &suspended, true) && suspended)
                return;
            if ((game.base = find_eboot_base(pid)) != 0) {
                game.pid = pid;
                game.install_at = now + 1800;
                log_msg("detected GTA VI (%s) pid=%d eboot_base=%#llx",
                        MANDY_TITLE_ID, (int)pid, (unsigned long long)game.base);
            }
        }
    }
    if (game.install_at && now >= game.install_at) {
        game.install_at = 0;
        if (pid_alive(game.pid)) {
            game.installed = install_or_sync_patch(game.pid, game.base, g_cfg.enabled);
            game.face_enabled = g_cfg.enabled;
            if (game.installed) {
                (void)mem_read(game.pid, game.base + MANDY_SLOTS_COUNT_RVA,
                               &game.slots, sizeof(game.slots));
                game.slot0_swept = game.slots && catalog_loaded();
            }
        }
    } else if (game.installed) {
        sync_face(true);
    }
    sample_body();
}

static void update_listener(void) {
    static int previous = -1;
    int port = g_cfg.body_lan ? g_cfg.body_port : 0;
    if (body_http_listen(port) < 0) {
        if (previous != -2)
            log_msg("WARNING: cannot listen on TCP %d (errno=%d), watcher continues", port, errno);
        previous = -2;
    } else if (port != previous) {
        log_msg("body HTTP %s (TCP %d)", port ? "listening" : "disabled", port);
        previous = port;
    }
}

int main(int argc, char **argv) {
    (void)syscall(SYS_thr_set_name, -1, "mandy-face.elf");
    signal(SIGPIPE, SIG_IGN);

    (void)mkdir(MANDY_DATA_DIR, 0777);

    if (argc > 1 && strcmp(argv[1], "--stop") == 0) {
        int fd = open(MANDY_STOP_PATH, O_WRONLY | O_CREAT, 0777);
        if (fd >= 0)
            close(fd);
        send_control_datagram("STOP");
        return 0;
    }

    if (!raise_debugger_rights()) {
        klog_printf("[mandy-face] FATAL: failed to acquire debugger authid/caps\n");
        return 1;
    }

    body_config_defaults(&g_cfg);
    int lock_sock = acquire_lock_socket();
    if (lock_sock < 0) {
        log_msg("ABORT: could not bind loopback lock port UDP %d (errno=%d)", MANDY_LOCK_PORT, errno);
        send_notify("Already running (port %d busy)", MANDY_LOCK_PORT);
        return 1;
    }

    /* The previous daemon has relinquished both its body state and lock. */
    struct stat st;
    if (stat(MANDY_DEFAULT_LOG_PATH, &st) == 0 && st.st_size > 0)
        (void)rename(MANDY_DEFAULT_LOG_PATH, MANDY_PREV_LOG_PATH);
    reload_config(true);
    if (file_exists(MANDY_STOP_PATH))
        (void)unlink(MANDY_STOP_PATH);
    if (g_cfg.unhook_and_exit) {
        g_cfg.unhook_and_exit = 0;
        if (!save_config()) {
            log_msg("ABORT: could not clear stale stop flag without losing configuration");
            close(lock_sock);
            return 1;
        }
    }

    write_pid_file();
    log_msg("mandy-face-only v%s resident (pid=%d, udp_lock=%d, enabled=%d)",
            MANDY_PATCH_VERSION, (int)getpid(), MANDY_LOCK_PORT, g_cfg.enabled);
    bool takeover = false;
    uint64_t next_watch = 0;
    for (;;) {
        uint64_t now = now_ms();
        if (now >= next_watch) {
            if (file_exists(MANDY_STOP_PATH))
                break;
            reload_config(false);
            if (g_cfg.unhook_and_exit)
                break;
            update_listener();
            watch_game(now);
            next_watch = now_ms() + 500;
            if (game.install_at && game.install_at < next_watch)
                next_watch = game.install_at;
        }
        struct pollfd fds[1 + BODY_HTTP_FDS] = {{lock_sock, POLLIN, 0}};
        now = now_ms();
        int timeout = next_watch > now ? (int)(next_watch - now) : 0;
        body_http_prepare(fds + 1, now, &timeout);
        if (poll(fds, 1 + BODY_HTTP_FDS, timeout) < 0) {
            if (errno != EINTR) {
                log_msg("WARNING: watcher poll failed (errno=%d)", errno);
                sleep_ms(50);
            }
            continue;
        }
        if (fds[0].revents & POLLIN) {
            char cmd[64] = {0};
            if (recv(lock_sock, cmd, sizeof(cmd) - 1, 0) > 0) {
                if (strcmp(cmd, "STOP") == 0)
                    break;
                if (strcmp(cmd, "TAKEOVER") == 0) {
                    takeover = true;
                    break;
                }
            }
        }
        body_http_dispatch(fds + 1, now_ms(), &api);
    }

    (void)body_http_listen(0);
    if (game.installed && game.pid > 0 && pid_alive(game.pid)) {
        g_cfg.body_enabled = 0;
        sample_body();
        unsigned pending = body.scale[0].active + body.scale[1].active;
        for (unsigned i = 0; i < BODY_COUNT; ++i)
            pending += body.fine[i][0].active + body.fine[i][1].active;
        if (pending)
            log_msg("WARNING: skipped %u unresolved body values on stop (%s/%s)",
                    pending, body.status.ped_state, body.status.last_status);
        if (!takeover)
            unhook_and_restore_game(game.pid, game.base);
    }
    if (takeover) {
        log_msg("yielding UDP lock %d to newer mandy-face-only instance", MANDY_LOCK_PORT);
    } else {
        (void)unlink(MANDY_PID_PATH);
        (void)unlink(MANDY_STOP_PATH);
        log_msg("CLEAN UNHOOK & EXIT COMPLETE");
    }
    close(lock_sock);
    return 0;
}
