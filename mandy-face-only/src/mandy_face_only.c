/* mandy_face_only.c — Standalone Companion PS5 Daemon ELF for GTA VI (PPSA38500 v01.002.001)
 *
 * Replaces ONLY Lucia's (player_story000_00) face/head and eyes with Mandy's (cs_mandy) across
 * both the global wardrobe PSO (Slot 0) and streamed #kit slots (KitMetaDataStore), while:
 *   - Preserving Lucia's ped archetype, body, full stock wardrobe, and cs_lucia_legacyheadcs;
 *   - Keeping manual/auto saves 100% stock and reversible;
 *   - Coexisting cleanly with VI-Patch (40 FPS, 120 Hz, caves.map), ps5-mvexport, and onionhen;
 *   - Using zero NSFS / RPF file redirections and zero modifications to installed game files.
 */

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

struct daemon_cfg {
    int  enabled;
    int  notify;
    int  unhook_and_exit;
    char log_path[256];
};

static struct daemon_cfg g_cfg = {
    1,
    1,
    0,
    MANDY_DEFAULT_LOG_PATH,
};

static uint64_t g_dmap = 0;
static uint64_t g_cr3  = 0;
static pid_t    g_cr3_pid = -1;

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
static void write_default_config(void) {
    FILE *f = fopen(MANDY_CONFIG_PATH, "w");
    if (!f)
        return;
    fprintf(f,
            "# Mandy Face-Only Companion Daemon (" MANDY_PATCH_VERSION ") for GTA VI (" MANDY_TITLE_ID " v01.002.001)\n"
            "# enabled=1 : Replace Lucia's head & eyes with Mandy's (keeps Lucia's wardrobe & saves)\n"
            "# enabled=0 : Live-restore Lucia's stock head & eyes while staying resident\n"
            "# Create " MANDY_STOP_PATH " or set unhook_and_exit=1 to unhook completely and exit.\n"
            "enabled=1\n"
            "notify=1\n"
            "unhook_and_exit=0\n"
            "log=" MANDY_DEFAULT_LOG_PATH "\n");
    fclose(f);
}

static void reload_config(bool first_load) {
    if (!file_exists(MANDY_CONFIG_PATH)) {
        write_default_config();
        if (first_load)
            log_msg("created default config at %s", MANDY_CONFIG_PATH);
    }

    FILE *f = fopen(MANDY_CONFIG_PATH, "r");
    if (!f)
        return;

    int new_enabled = g_cfg.enabled;
    int new_notify  = g_cfg.notify;
    int new_unhook  = 0;
    char new_log[256];
    snprintf(new_log, sizeof(new_log), "%s", g_cfg.log_path);

    char line[384];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == ';' || *p == '\r' || *p == '\n' || *p == '\0')
            continue;
        char *eq = strchr(p, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *k_end = eq - 1;
        while (k_end >= p && (*k_end == ' ' || *k_end == '\t'))
            *k_end-- = '\0';

        char *v = eq + 1;
        while (*v == ' ' || *v == '\t')
            v++;
        size_t vl = strlen(v);
        while (vl > 0 && (v[vl - 1] == '\r' || v[vl - 1] == '\n' || v[vl - 1] == ' ' || v[vl - 1] == '\t'))
            v[--vl] = '\0';

        if (strcasecmp(p, "enabled") == 0) {
            new_enabled = (atoi(v) != 0) ? 1 : 0;
        } else if (strcasecmp(p, "notify") == 0) {
            new_notify = (atoi(v) != 0) ? 1 : 0;
        } else if (strcasecmp(p, "unhook_and_exit") == 0) {
            new_unhook = (atoi(v) != 0) ? 1 : 0;
        } else if (strcasecmp(p, "log") == 0 && vl > 0 && vl < sizeof(new_log)) {
            snprintf(new_log, sizeof(new_log), "%s", v);
        }
    }
    fclose(f);

    g_cfg.enabled         = new_enabled;
    g_cfg.notify          = new_notify;
    g_cfg.unhook_and_exit = new_unhook;
    snprintf(g_cfg.log_path, sizeof(g_cfg.log_path), "%s", new_log);
}

/* -------------------------------------------------------------------------
 * Process & Memory Access (mdbg primary + kernel direct-map fallback)
 * ------------------------------------------------------------------------- */
static bool pid_alive(pid_t pid) {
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
    return u.kp.ki_pid == pid && u.kp.ki_stat != 5 /* SZOMB */;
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
    if (mdbg_copyout(pid, (intptr_t)va, dst, len) == 0)
        return 0;
    return phys_rw(pid, va, dst, len, false);
}

/* For .text code writes, prefer direct-map phys_rw FIRST (matching vi-patch.elf) so we never
 * collide with ShadowMount+ MDBG or ps5-mvexport.elf mdbg/CoW state on the shared .text vnode page. */
static int text_write_verified(pid_t pid, uint64_t va, const void *src, size_t len, const char *label) {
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

/* Stagger past vi-patch.elf (~+180 ms), ps5upload cheats (~+360 ms), and ps5-mvexport-auto's
 * early gpumem+1116p writes (~+580 ms), then install our .text cave BEFORE ps5-mvexport.elf
 * runs m3b3c (+15..25 s) and BEFORE gameplay ticks mod[0] on the shared 0x8F68000..0x8F6BFFF page. */
static void stagger_early_boot(pid_t pid, uint64_t base) {
    (void)base;
    for (int i = 0; i < 18; i++) {
        if (!pid_alive(pid))
            return;
        sleep_ms(100);
    }
    log_msg("early boot stagger complete (+1800 ms); installing .text cave before ps5-mvexport/gameplay");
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

    /* Rotate previous log cleanly */
    struct stat st;
    if (stat(MANDY_DEFAULT_LOG_PATH, &st) == 0 && st.st_size > 0)
        (void)rename(MANDY_DEFAULT_LOG_PATH, MANDY_PREV_LOG_PATH);

    reload_config(true);

    /* Clear stale stop marker / unhook_and_exit flag before starting fresh */
    if (file_exists(MANDY_STOP_PATH))
        (void)unlink(MANDY_STOP_PATH);
    if (g_cfg.unhook_and_exit) {
        g_cfg.unhook_and_exit = 0;
        write_default_config();
    }

    int lock_sock = acquire_lock_socket();
    if (lock_sock < 0) {
        log_msg("ABORT: could not bind loopback lock port UDP %d (errno=%d)", MANDY_LOCK_PORT, errno);
        send_notify("Already running (port %d busy)", MANDY_LOCK_PORT);
        return 1;
    }

    write_pid_file();
    log_msg("mandy-face-only v%s resident (pid=%d, udp_lock=%d, enabled=%d)",
            MANDY_PATCH_VERSION, (int)getpid(), MANDY_LOCK_PORT, g_cfg.enabled);

    pid_t    active_pid        = -1;
    uint64_t active_base       = 0;
    bool     patch_installed   = false;
    bool     slot0_swept       = false;
    int      applied_enabled   = -1;
    uint32_t last_slots_count  = 0;
    bool     stop_unhook       = false;
    bool     quiet_takeover    = false;

    while (true) {
        struct pollfd pfd = {lock_sock, POLLIN, 0};
        if (poll(&pfd, 1, 500) > 0 && (pfd.revents & POLLIN)) {
            char cmd[64] = {0};
            ssize_t n = recv(lock_sock, cmd, sizeof(cmd) - 1, 0);
            if (n > 0) {
                if (strncmp(cmd, "STOP", 4) == 0) {
                    stop_unhook = true;
                    break;
                }
                if (strncmp(cmd, "TAKEOVER", 8) == 0) {
                    quiet_takeover = true;
                    break;
                }
            }
        }

        if (file_exists(MANDY_STOP_PATH)) {
            stop_unhook = true;
            break;
        }

        reload_config(false);
        if (g_cfg.unhook_and_exit) {
            stop_unhook = true;
            break;
        }

        pid_t gta_pid = find_gta_pid();
        if (gta_pid <= 0) {
            if (active_pid > 0) {
                log_msg("GTA VI (pid=%d) exited; returning to idle watch", (int)active_pid);
                active_pid       = -1;
                active_base      = 0;
                patch_installed  = false;
                slot0_swept      = false;
                applied_enabled  = -1;
                last_slots_count = 0;
                g_cr3_pid        = -1;
            }
            continue;
        }

        if (gta_pid != active_pid) {
            active_pid       = gta_pid;
            active_base      = find_eboot_base(gta_pid);
            patch_installed  = false;
            slot0_swept      = false;
            applied_enabled  = -1;
            last_slots_count = 0;
            g_cr3_pid        = -1;

            if (!active_base) {
                active_pid = -1;
                continue;
            }

            log_msg("detected GTA VI (%s) pid=%d eboot_base=%#llx",
                    MANDY_TITLE_ID, (int)active_pid, (unsigned long long)active_base);
            stagger_early_boot(active_pid, active_base);
            if (!pid_alive(active_pid))
                continue;

            patch_installed = install_or_sync_patch(active_pid, active_base, g_cfg.enabled);
            applied_enabled = g_cfg.enabled;
            (void)mem_read(active_pid, active_base + MANDY_SLOTS_COUNT_RVA,
                           &last_slots_count, sizeof(last_slots_count));
            if (last_slots_count > 0) {
                /* Check if Slot 0 was already loaded during hot-attach */
                uint64_t sptr = 0;
                struct rage_item_slot s0;
                if (mem_read(active_pid, active_base + MANDY_SLOTS_PTR_RVA, &sptr, sizeof(sptr)) == 0 &&
                    valid_user_ptr(sptr) && mem_read(active_pid, sptr, &s0, sizeof(s0)) == 0 &&
                    s0.is_loaded == 1u && s0.items_count >= 1000u) {
                    slot0_swept = true;
                }
            }
            continue;
        }

        if (!patch_installed)
            continue;

        /* Live config toggle (enabled=1 <-> enabled=0), initial Slot 0 ready sweep, or newly streamed #kit slot sweep */
        uint32_t cur_slots_count = 0;
        (void)mem_read(active_pid, active_base + MANDY_SLOTS_COUNT_RVA,
                       &cur_slots_count, sizeof(cur_slots_count));

        if (!slot0_swept && cur_slots_count >= 1u) {
            uint64_t sptr = 0;
            struct rage_item_slot s0;
            if (mem_read(active_pid, active_base + MANDY_SLOTS_PTR_RVA, &sptr, sizeof(sptr)) == 0 &&
                valid_user_ptr(sptr) && mem_read(active_pid, sptr, &s0, sizeof(s0)) == 0 &&
                s0.is_loaded == 1u && s0.items_count >= 1000u) {
                uint32_t seen = 0;
                int swept = sweep_wardrobe_slots(active_pid, active_base, g_cfg.enabled != 0, &seen);
                slot0_swept      = true;
                last_slots_count = cur_slots_count;
                log_msg("catalog Slot 0 ready (%u items) -> swept %d field(s) across %u slot(s)",
                        s0.items_count, swept, seen);
            }
        }

        if (g_cfg.enabled != applied_enabled) {
            uint32_t en_u32 = g_cfg.enabled ? 1u : 0u;
            if (mem_write_verified(active_pid,
                                   active_base + MANDY_BSS_RVA + offsetof(struct mandy_bss_block, enabled),
                                   &en_u32, sizeof(en_u32), "bss_toggle") == 0) {
                uint32_t seen = 0;
                int swept = sweep_wardrobe_slots(active_pid, active_base, g_cfg.enabled != 0, &seen);
                applied_enabled  = g_cfg.enabled;
                last_slots_count = cur_slots_count;
                log_msg("live config toggle -> enabled=%d (swept %d field(s) across %u slots)",
                        applied_enabled, swept, seen);
                send_notify("%s", applied_enabled ? "Enabled live" : "Disabled live (stock Lucia restored)");
            }
        } else if (slot0_swept && cur_slots_count != last_slots_count && cur_slots_count > 0) {
            uint32_t seen = 0;
            int swept = sweep_wardrobe_slots(active_pid, active_base, g_cfg.enabled != 0, &seen);
            last_slots_count = cur_slots_count;
            if (swept > 0) {
                log_msg("slot-count change (%u slots) -> swept %d field(s)", seen, swept);
            }
        }
    }

    if (stop_unhook && patch_installed && active_pid > 0 && active_base != 0) {
        unhook_and_restore_game(active_pid, active_base);
    } else if (quiet_takeover) {
        log_msg("yielding UDP lock %d to newer mandy-face-only instance", MANDY_LOCK_PORT);
    }

    close(lock_sock);
    if (stop_unhook) {
        (void)unlink(MANDY_PID_PATH);
        (void)unlink(MANDY_STOP_PATH);
        log_msg("CLEAN UNHOOK & EXIT COMPLETE");
    }
    return 0;
}
