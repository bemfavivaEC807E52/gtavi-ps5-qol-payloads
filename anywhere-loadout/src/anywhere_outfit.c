/* anywhere_outfit.c — Resident Runtime Script Patcher v3.0.0 for GTA VI PS5 (PPSA38500 v01.002.001)
 *
 * Unlocks BOTH Trunk Outfits (Item Wheel Slot #3) AND Trunk Weapons (Weapon Wheel L2/R2 swap)
 * anywhere on foot (and inside vehicles) via five minimal, OpenRage-verified GameModes (0x17CA1D94)
 * VM bytecode patches:
 *
 *   Site A — func_24C117 (on-foot/stolen-car Items wheel factory, code+0x24C245, 14 bytes):
 *     Swaps type_890C5A5D65EFE752 (single outfit) -> type_B2F517FA22DED751 (multi-outfit).
 *
 *   Site B — func_2D668E (slot #3 trunk-mode check, code+0x2D67E5, 3 bytes):
 *     95 71 B5 (load_u8_o8 +0x78 service->f70) -> C6 06 ED (load_u64_o8 +0x50 service->f48 != NULL).
 *
 *   Site C — func_00819C (Trunk/Personal-Vehicle L1 wheel predicate, code+0x0081FD, 2 bytes):
 *     DD 0B (push_0) -> 1A 90 (push_1) on the veh==0 (on-foot) path, so on-foot L1 opens
 *     type_EFB24A6EE537A091 (Full Weapons + Outfits + Gear + QuickSelect wheel, 0.1x slow-mo).
 *
 *   Site D — func_0D9219 (Basic on-foot L1 wheel predicate, code+0x0D927A, 2 bytes):
 *     DD 0B (push_0) -> 1A 90 (push_1) on the veh==0 (on-foot) path so it returns 0 on foot
 *     (100% mutually exclusive with Site C), while non-personal vehicles keep stock drive-by wheel.
 *
 *   Site E — type_F912578EDB9D3FAF::func_19CC38 (trunk weapons container filter, code+0x19CC92, 3 bytes):
 *     20 A6 D0 (brz_short -> 0x19CCC5) -> 20 A6 E0 (brz_short -> 0x19CC95, +0 fallthrough) so
 *     trunk-stored weapons (0xB0D77466) are always included even away from the personal vehicle.
 *     Native rva_06D4F280 explicitly null-checks vehiclePtr at every use when vehicleHandle == 0.
 *
 * Resident Watcher (UDP loopback lock 127.0.0.1:47998):
 *   - Resolves GameModes deterministically in <0.1 ms via scrProgram registry (eboot+0x0AB70CD0).
 *   - Automatically re-applies Sites A-E whenever GameModes reloads (at a new address or in-place).
 *   - Zero eboot.bin .text/.bss caves used (0 B); zero installed game files modified; 100% revertible.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>

#define TITLE_ID            "PPSA38500"
#define PATCH_VERSION       "3.0.0"
#define AUTHID_DEBUGGER     UINT64_C(0x4800000000010003)
#define LOCK_UDP_PORT       47998

#define DATA_DIR            "/data/anywhere-outfit"
#define CONFIG_PATH         "/data/anywhere-outfit/config.txt"
#define LOG_PATH            "/data/anywhere-outfit/payload.log"
#define PREV_LOG_PATH       "/data/anywhere-outfit/payload.prev.log"
#define PID_PATH            "/data/anywhere-outfit/daemon.pid"
#define STOP_PATH           "/data/anywhere-outfit/stop"

/* Verified PPSA38500 v01.002.001 scrProgram registry & GameModes constants */
#define RVA_SCR_PROVIDER_PTR UINT64_C(0x0AB70CD0)
#define GAMEMODES_HASH       UINT32_C(0x17CA1D94)
#define GAMEMODES_CODE_LEN   UINT32_C(0x002EDE2D)

/* Site A: func_24C117 on-foot Items wheel factory (code+0x24C245, 14 bytes, 48B unique sig) */
#define SITE_A_CODE_OFF      UINT64_C(0x0024C245)
#define SITE_A_PRE_LEN       16u
#define SITE_A_TGT_LEN       14u
#define SITE_A_POST_LEN      18u
#define SITE_A_TOTAL         (SITE_A_PRE_LEN + SITE_A_TGT_LEN + SITE_A_POST_LEN) /* 48B */

static const uint8_t SITE_A_PRE[SITE_A_PRE_LEN] __attribute__((used)) = {
    0xDC, 0x32, 0x39, 0x68, 0x40, 0xE0, 0x24, 0x8E,
    0x9E, 0x99, 0xD5, 0xB1, 0xB5, 0xA7, 0xB6, 0xC1
};
static const uint8_t SITE_A_ORIG[SITE_A_TGT_LEN] __attribute__((used)) = {
    0xFB, 0xFF, 0x8B, 0x28, 0xA7, 0xB6, 0xE9,
    0xB1, 0xB3, 0x85, 0xE9, 0xE2, 0x16, 0xC1
};
static const uint8_t SITE_A_PATCH[SITE_A_TGT_LEN] __attribute__((used)) = {
    0xFB, 0xFF, 0xE0, 0x21, 0xA7, 0xB6, 0xE9,
    0xB1, 0xB3, 0x85, 0x7D, 0x9A, 0xB3, 0xC1
};
static const uint8_t SITE_A_POST[SITE_A_POST_LEN] __attribute__((used)) = {
    0x8D, 0xE6, 0x37, 0xAB, 0x2B, 0x03, 0x8B, 0xAD,
    0xC6, 0x06, 0x6D, 0xF6, 0xC2, 0x60, 0x0E, 0x10,
    0xAE, 0xB0
};

/* Site B: func_2D668E slot #3 null-safe service->f48 check (code+0x2D67E5, 3 bytes, 48B unique sig) */
#define SITE_B_CODE_OFF      UINT64_C(0x002D67E5)
#define SITE_B_PRE_LEN       19u
#define SITE_B_TGT_LEN       3u
#define SITE_B_POST_LEN      26u
#define SITE_B_TOTAL         (SITE_B_PRE_LEN + SITE_B_TGT_LEN + SITE_B_POST_LEN) /* 48B */

static const uint8_t SITE_B_PRE[SITE_B_PRE_LEN] __attribute__((used)) = {
    0x2C, 0x95, 0x38, 0xC3, 0xA7, 0xB6, 0x93, 0xBF,
    0x94, 0x98, 0x45, 0x4C, 0x7C, 0x5E, 0xA7, 0xB6,
    0x03, 0x8B, 0x9D
};
static const uint8_t SITE_B_ORIG[SITE_B_TGT_LEN] __attribute__((used)) = {
    0x95, 0x71, 0xB5  /* 0x039 load_u8_o8 +0x78 (service->f70) */
};
static const uint8_t SITE_B_PATCH[SITE_B_TGT_LEN] __attribute__((used)) = {
    0xC6, 0x06, 0xED  /* 0x03E load_u64_o8 +0x50 (service->f48, null-safe) */
};
static const uint8_t SITE_B_POST[SITE_B_POST_LEN] __attribute__((used)) = {
    0xD7, 0x32, 0x07, 0x03, 0x8B, 0x9D, 0x3E, 0x5D,
    0xAA, 0xB1, 0xB3, 0x85, 0xB7, 0x53, 0xDC, 0xC1,
    0x03, 0x8B, 0x3D, 0x7B, 0xE1, 0x58, 0x94, 0x98,
    0xDC, 0x32
};

/* Site C & D: Twin L1 predicates (func_00819C @ code+0x0081FD, func_0D9219 @ code+0x0D927A, 2B each) */
#define SITE_C_CODE_OFF      UINT64_C(0x000081FD)
#define SITE_D_CODE_OFF      UINT64_C(0x000D927A)
#define SITE_CD_PRE_LEN      20u
#define SITE_CD_TGT_LEN      2u
#define SITE_CD_POST_LEN     26u

static const uint8_t SITE_CD_PRE[SITE_CD_PRE_LEN] __attribute__((used)) = {
    0x01, 0xD9, 0x4F, 0x5E, 0x1F, 0xCD, 0x75, 0x4E,
    0xCE, 0xE8, 0x0B, 0xB5, 0x69, 0x19, 0xAA, 0xDD,
    0x0B, 0xD7, 0x32, 0x08
};
static const uint8_t SITE_CD_ORIG[SITE_CD_TGT_LEN] __attribute__((used)) = {
    0xDD, 0x0B  /* 0x021 push_0 */
};
static const uint8_t SITE_CD_PATCH[SITE_CD_TGT_LEN] __attribute__((used)) = {
    0x1A, 0x90  /* 0x022 push_1 */
};
static const uint8_t SITE_CD_POST[SITE_CD_POST_LEN] __attribute__((used)) = {
    0x2C, 0x95, 0x77, 0xF1, 0xA7, 0xB6, 0x7A, 0x08,
    0xF6, 0xC2, 0xD4, 0x05, 0x41, 0x8F, 0xB0, 0x17,
    0xE0, 0x5E, 0x67, 0x67, 0x85, 0x94, 0x98, 0x1F,
    0xCD, 0x55
};

/* Site E: type_F912578EDB9D3FAF::func_19CC38 trunk weapon 0xB0D77466 filter (code+0x19CC92, 3B) */
#define SITE_E_CODE_OFF      UINT64_C(0x0019CC92)
#define SITE_E_PRE_LEN       20u
#define SITE_E_TGT_LEN       3u
#define SITE_E_POST_LEN      25u

static const uint8_t SITE_E_PRE[SITE_E_PRE_LEN] __attribute__((used)) = {
    0xA6, 0x7C, 0xDD, 0x0B, 0x8D, 0xE6, 0x31, 0x95,
    0xD7, 0x32, 0x7C, 0x1A, 0x90, 0x8D, 0xE6, 0x7A,
    0x08, 0x95, 0x71, 0xE8
};
static const uint8_t SITE_E_ORIG[SITE_E_TGT_LEN] __attribute__((used)) = {
    0x20, 0xA6, 0xD0  /* 0x0A0 brz_short -> 0x19CCC5 (skip trunk weapons if !this.f_71) */
};
static const uint8_t SITE_E_PATCH[SITE_E_TGT_LEN] __attribute__((used)) = {
    0x20, 0xA6, 0xE0  /* 0x0A0 brz_short -> 0x19CC95 (+0 fallthrough, stack-clean) */
};
static const uint8_t SITE_E_POST[SITE_E_POST_LEN] __attribute__((used)) = {
    0xF4, 0x10, 0xC6, 0x06, 0x85, 0xF4, 0x10, 0x40,
    0x0F, 0xAD, 0xC4, 0x3E, 0x5D, 0x03, 0xDD, 0x0B,
    0x68, 0x40, 0x7C, 0x94, 0xE5, 0x82, 0x80, 0x1E,
    0xC4
};

/* Legacy v1.2.0 cleanup site: func_26D862 code+0x26DE72 (restored to stock 16 69 if present) */
#define LEGACY_CGE_OFF       UINT64_C(0x0026DE72)
#define LEGACY_CGE_PRE_LEN   16u
#define LEGACY_CGE_TGT_LEN   2u
#define LEGACY_CGE_POST_LEN  30u
#define LEGACY_CGE_TOTAL     48u

static const uint8_t LEGACY_CGE_PRE[LEGACY_CGE_PRE_LEN] = {
    0x94, 0xA7, 0xB6, 0x56, 0x3B, 0x7A, 0x08, 0xB2,
    0xC9, 0xD5, 0xF1, 0x04, 0x64, 0x85, 0xDD, 0x0B
};
static const uint8_t LEGACY_CGE_ORIG[LEGACY_CGE_TGT_LEN]  = {0x16, 0x69};
static const uint8_t LEGACY_CGE_PATCH[LEGACY_CGE_TGT_LEN] = {0xE6, 0xAC};
static const uint8_t LEGACY_CGE_POST[LEGACY_CGE_POST_LEN] = {
    0x97, 0x23, 0xB5, 0x03, 0x8B, 0x1D, 0x14, 0xB7,
    0xEE, 0x94, 0xA7, 0xB6, 0x7A, 0x08, 0x03, 0x8B,
    0x45, 0x7B, 0xE1, 0xF8, 0x33, 0x47, 0x80, 0x13,
    0xA7, 0xB6, 0xE2, 0x48, 0xE0, 0x6D
};

typedef struct {
    char pad[45];
    char msg[3075];
} notify_req_t;

int sceKernelSendNotificationRequest(int, notify_req_t *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);

static uint64_t g_dmap    = 0;
static uint64_t g_cr3     = 0;
static pid_t    g_cr3_pid = -1;
static int      g_notify  = 1;
static int      g_revert  = 0;
static time_t   g_cfg_mtime = 0;

static void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_msg(const char *fmt, ...) {
    char body[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    klog_printf("[anywhere-outfit] %s\n", body);

    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0777);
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
    if (!g_notify)
        return;

    notify_req_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.msg, sizeof(req.msg), "Anywhere Outfit: %s", text);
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

static void write_default_config(void) {
    FILE *wf = fopen(CONFIG_PATH, "w");
    if (!wf)
        return;
    fprintf(wf,
            "# Anywhere Outfit Swap v" PATCH_VERSION " (resident scrProgram patcher) for " TITLE_ID "\n"
            "# revert=0 : Keep on-foot & in-car Item Wheel Slot #3 unlocked across reloads\n"
            "# revert=1 : Restore all patched GameModes bytes to stock and stop watcher\n"
            "revert=0\n"
            "notify=1\n");
    fclose(wf);
}

static void reload_config(bool force) {
    struct stat st;
    if (stat(CONFIG_PATH, &st) != 0) {
        if (force)
            write_default_config();
        return;
    }
    if (!force && st.st_mtime == g_cfg_mtime)
        return;
    g_cfg_mtime = st.st_mtime;

    FILE *rf = fopen(CONFIG_PATH, "r");
    if (!rf)
        return;
    char line[256];
    while (fgets(line, sizeof(line), rf)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';' || *p == '\r' || *p == '\n' || *p == '\0')
            continue;
        char *eq = strchr(p, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        if (strncasecmp(p, "revert", 6) == 0)
            g_revert = (atoi(v) != 0) ? 1 : 0;
        else if (strncasecmp(p, "notify", 6) == 0)
            g_notify = (atoi(v) != 0) ? 1 : 0;
    }
    fclose(rf);
}

static bool pid_alive(pid_t pid) {
    if (pid <= 0)
        return false;
    uint8_t info[0x100];
    memset(info, 0, sizeof(info));
    return sceKernelGetAppInfo(pid, info) == 0;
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
                    if (memcmp(info + i, TITLE_ID, 9) == 0) {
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

static int mem_read_u32(pid_t pid, uint64_t va, uint32_t *out) {
    return mem_read(pid, va, out, sizeof(*out));
}

static int mem_read_u64(pid_t pid, uint64_t va, uint64_t *out) {
    return mem_read(pid, va, out, sizeof(*out));
}

static int mem_write_verified(pid_t pid, uint64_t va, const void *src, size_t len) {
    uint8_t verify[64];
    if (len > sizeof(verify))
        return -1;
    if (phys_rw(pid, va, (void *)(uintptr_t)src, len, true) == 0 &&
        mem_read(pid, va, verify, len) == 0 &&
        memcmp(verify, src, len) == 0) {
        return 0;
    }
    if (mdbg_copyin(pid, src, (intptr_t)va, len) == 0 &&
        mem_read(pid, va, verify, len) == 0 &&
        memcmp(verify, src, len) == 0) {
        return 0;
    }
    return -1;
}

/* Deterministic <0.1 ms lookup of GameModes scrProgram* via eboot_base + 0x0AB70CD0 */
static bool find_gamemodes_program(pid_t pid, uint64_t eboot_base,
                                   uint64_t *out_prog, uint64_t *out_code_base, uint32_t *out_code_len) {
    uint64_t q = 0;
    if (mem_read_u64(pid, eboot_base + RVA_SCR_PROVIDER_PTR, &q) != 0 || q < 0x10000ULL)
        return false;

    uint64_t buckets_ptr = 0, nodes_ptr = 0, slots_ptr = 0;
    uint32_t num_buckets = 0, slot_stride = 0;
    if (mem_read_u64(pid, q - 0x20, &buckets_ptr) != 0 ||
        mem_read_u32(pid, q - 0x18, &num_buckets) != 0 ||
        mem_read_u64(pid, q - 0x30, &nodes_ptr) != 0 ||
        mem_read_u64(pid, q - 0x70, &slots_ptr) != 0 ||
        mem_read_u32(pid, q - 0x68, &slot_stride) != 0) {
        return false;
    }
    if (!buckets_ptr || !num_buckets || !nodes_ptr || !slots_ptr || !slot_stride)
        return false;

    uint32_t bucket = GAMEMODES_HASH % num_buckets;
    uint32_t idx_node = 0xFFFFFFFFu;
    if (mem_read_u32(pid, buckets_ptr + 4ULL * bucket, &idx_node) != 0)
        return false;

    for (int hops = 0; hops < 256 && idx_node != 0xFFFFFFFFu; hops++) {
        uint32_t node[3] = {0, 0, 0};
        if (mem_read(pid, nodes_ptr + 12ULL * idx_node, node, sizeof(node)) != 0)
            return false;
        if (node[0] == GAMEMODES_HASH) {
            uint32_t handle = node[1];
            uint32_t slot_idx = handle & 0x003FFFFFu;
            if (handle == 0xFFFFFFFFu || slot_idx == 0x003FFFFFu)
                return false;
            uint64_t slot_off = (uint64_t)(uint32_t)(slot_idx * slot_stride);
            uint64_t prog = 0;
            if (mem_read_u64(pid, slots_ptr + slot_off, &prog) != 0 || prog < 0x10000ULL)
                return false;

            uint32_t p_hash = 0, p_clen = 0;
            uint64_t p_code = 0;
            if (mem_read_u32(pid, prog + 0x10, &p_hash) != 0 ||
                mem_read_u64(pid, prog + 0xE8, &p_code) != 0 ||
                mem_read_u32(pid, prog + 0xF8, &p_clen) != 0) {
                return false;
            }
            if (p_hash != GAMEMODES_HASH || p_code < 0x10000ULL)
                return false;
            *out_prog      = prog;
            *out_code_base = p_code;
            *out_code_len  = p_clen;
            return true;
        }
        idx_node = node[2];
    }
    return false;
}

/* Patch or revert one signature-verified site. Returns:
 *   1 = wrote and read-back verified
 *   0 = already in desired state
 *  -1 = read or signature error */
static int apply_site(pid_t pid, uint64_t code_base, uint64_t code_off,
                      const uint8_t *pre, size_t pre_len,
                      const uint8_t *orig, const uint8_t *patch, size_t tgt_len,
                      const uint8_t *post, size_t post_len,
                      bool want_patched, const char *label) {
    uint8_t win[64];
    size_t total = pre_len + tgt_len + post_len;
    if (total > sizeof(win))
        return -1;
    uint64_t va = code_base + code_off;
    if (mem_read(pid, va - pre_len, win, total) != 0) {
        log_msg("ERROR [%s]: read failed @ %#llx", label, (unsigned long long)(va - pre_len));
        return -1;
    }
    if (memcmp(win, pre, pre_len) != 0 ||
        memcmp(win + pre_len + tgt_len, post, post_len) != 0) {
        log_msg("ERROR [%s]: 48B signature mismatch @ %#llx", label, (unsigned long long)va);
        return -1;
    }

    const uint8_t *cur = win + pre_len;
    const uint8_t *desired = want_patched ? patch : orig;
    if (memcmp(cur, desired, tgt_len) == 0)
        return 0;
    if (memcmp(cur, want_patched ? orig : patch, tgt_len) != 0) {
        log_msg("ERROR [%s]: unexpected target bytes @ %#llx", label, (unsigned long long)va);
        return -1;
    }

    if (mem_write_verified(pid, va, desired, tgt_len) != 0) {
        log_msg("ERROR [%s]: write failed @ %#llx", label, (unsigned long long)va);
        return -1;
    }

    uint8_t verify[64];
    if (mem_read(pid, va - pre_len, verify, total) != 0 ||
        memcmp(verify, pre, pre_len) != 0 ||
        memcmp(verify + pre_len, desired, tgt_len) != 0 ||
        memcmp(verify + pre_len + tgt_len, post, post_len) != 0) {
        log_msg("ERROR [%s]: 48B read-back mismatch @ %#llx", label, (unsigned long long)va);
        return -1;
    }

    log_msg("OK [%s]: %s %zuB @ %#llx (48B verified)",
            label, want_patched ? "patched" : "reverted", tgt_len, (unsigned long long)va);
    return 1;
}

static int apply_all_sites(pid_t pid, uint64_t code_base, uint32_t code_len, bool want_patched) {
    if (code_len < SITE_B_CODE_OFF + SITE_B_TGT_LEN + SITE_B_POST_LEN)
        return -1;

    /* Always keep legacy v1.2.0 0x26DE72 reverted to stock */
    (void)apply_site(pid, code_base, LEGACY_CGE_OFF,
                     LEGACY_CGE_PRE, LEGACY_CGE_PRE_LEN,
                     LEGACY_CGE_ORIG, LEGACY_CGE_PATCH, LEGACY_CGE_TGT_LEN,
                     LEGACY_CGE_POST, LEGACY_CGE_POST_LEN,
                     false, "legacy_26DE72");

    int ra = apply_site(pid, code_base, SITE_A_CODE_OFF,
                        SITE_A_PRE, SITE_A_PRE_LEN,
                        SITE_A_ORIG, SITE_A_PATCH, SITE_A_TGT_LEN,
                        SITE_A_POST, SITE_A_POST_LEN,
                        want_patched, "SiteA_24C245_factory");
    int rb = apply_site(pid, code_base, SITE_B_CODE_OFF,
                        SITE_B_PRE, SITE_B_PRE_LEN,
                        SITE_B_ORIG, SITE_B_PATCH, SITE_B_TGT_LEN,
                        SITE_B_POST, SITE_B_POST_LEN,
                        want_patched, "SiteB_2D67E5_slot3");
    int rc = apply_site(pid, code_base, SITE_C_CODE_OFF,
                        SITE_CD_PRE, SITE_CD_PRE_LEN,
                        SITE_CD_ORIG, SITE_CD_PATCH, SITE_CD_TGT_LEN,
                        SITE_CD_POST, SITE_CD_POST_LEN,
                        want_patched, "SiteC_0081FD_trunk_wheel");
    int rd = apply_site(pid, code_base, SITE_D_CODE_OFF,
                        SITE_CD_PRE, SITE_CD_PRE_LEN,
                        SITE_CD_ORIG, SITE_CD_PATCH, SITE_CD_TGT_LEN,
                        SITE_CD_POST, SITE_CD_POST_LEN,
                        want_patched, "SiteD_0D927A_basic_wheel");
    int re = apply_site(pid, code_base, SITE_E_CODE_OFF,
                        SITE_E_PRE, SITE_E_PRE_LEN,
                        SITE_E_ORIG, SITE_E_PATCH, SITE_E_TGT_LEN,
                        SITE_E_POST, SITE_E_POST_LEN,
                        want_patched, "SiteE_19CC92_trunk_guns");
    if (ra < 0 || rb < 0 || rc < 0 || rd < 0 || re < 0)
        return -1;
    return (ra > 0 || rb > 0 || rc > 0 || rd > 0 || re > 0) ? 1 : 0;
}

/* Loopback UDP control socket (127.0.0.1:47998) for clean single-instance takeover/stop */
static void send_control_datagram(const char *cmd) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
        return;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family      = AF_INET;
    dst.sin_port        = htons(LOCK_UDP_PORT);
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    (void)sendto(s, cmd, strlen(cmd), 0, (struct sockaddr *)&dst, sizeof(dst));
    close(s);
}

static int acquire_lock_socket(void) {
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(LOCK_UDP_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    for (int attempt = 0; attempt < 2; attempt++) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0)
            return -1;
        if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0)
            return s;
        close(s);

        if (attempt == 0) {
            log_msg("existing instance holds UDP %d; requesting clean takeover...", LOCK_UDP_PORT);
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
    FILE *f = fopen(PID_PATH, "w");
    if (f) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
    }
}

int main(int argc, char **argv) {
    (void)syscall(SYS_thr_set_name, -1, "anywhere-outfit");
    signal(SIGPIPE, SIG_IGN);
    (void)mkdir(DATA_DIR, 0777);

    if (argc > 1 && strcmp(argv[1], "--stop") == 0) {
        int fd = open(STOP_PATH, O_WRONLY | O_CREAT, 0777);
        if (fd >= 0) close(fd);
        send_control_datagram("STOP");
        return 0;
    }

    if (!raise_debugger_rights()) {
        log_msg("FATAL: raise_debugger_rights failed");
        send_notify("Failed (debugger rights)");
        return 1;
    }

    struct stat st;
    if (stat(LOG_PATH, &st) == 0 && st.st_size > 65536)
        (void)rename(LOG_PATH, PREV_LOG_PATH);

    if (file_exists(STOP_PATH))
        (void)unlink(STOP_PATH);

    reload_config(true);

    int lock_sock = acquire_lock_socket();
    if (lock_sock < 0) {
        log_msg("ERROR: could not bind UDP %d (errno=%d)", LOCK_UDP_PORT, errno);
        send_notify("Already running (port busy)");
        return 1;
    }

    write_pid_file();
    log_msg("=== anywhere-outfit v%s resident (pid=%d, udp=%d, revert=%d, notify=%d) ===",
            PATCH_VERSION, (int)getpid(), LOCK_UDP_PORT, g_revert, g_notify);

    pid_t    active_pid       = -1;
    uint64_t active_base      = 0;
    uint64_t last_patched_cb  = 0;
    bool     stop_revert      = false;
    bool     quiet_takeover   = false;
    bool     first_tick       = true;

    while (true) {
        if (!first_tick) {
            struct pollfd pfd = {lock_sock, POLLIN, 0};
            if (poll(&pfd, 1, 500) > 0 && (pfd.revents & POLLIN)) {
                char cmd[64] = {0};
                ssize_t n = recv(lock_sock, cmd, sizeof(cmd) - 1, 0);
                if (n > 0) {
                    if (strncmp(cmd, "STOP", 4) == 0) {
                        stop_revert = true;
                        break;
                    }
                    if (strncmp(cmd, "TAKEOVER", 8) == 0) {
                        quiet_takeover = true;
                        break;
                    }
                }
            }
        }
        first_tick = false;

        if (file_exists(STOP_PATH)) {
            stop_revert = true;
            break;
        }

        reload_config(false);
        if (g_revert) {
            stop_revert = true;
            break;
        }

        if (active_pid > 0 && !pid_alive(active_pid)) {
            log_msg("%s pid=%d exited; waiting for next launch...", TITLE_ID, (int)active_pid);
            active_pid      = -1;
            active_base     = 0;
            last_patched_cb = 0;
            g_cr3_pid       = -1;
        }

        if (active_pid <= 0) {
            pid_t p = find_gta_pid();
            if (p <= 0)
                continue;
            uint64_t base = find_eboot_base(p);
            if (!base)
                continue;
            active_pid      = p;
            active_base     = base;
            last_patched_cb = 0;
            g_cr3_pid       = -1;
            log_msg("attached to %s pid=%d eboot_base=%#llx",
                    TITLE_ID, (int)active_pid, (unsigned long long)active_base);
        }

        uint64_t prog = 0, code_base = 0;
        uint32_t code_len = 0;
        if (!find_gamemodes_program(active_pid, active_base, &prog, &code_base, &code_len)) {
            if (last_patched_cb != 0) {
                log_msg("GameModes unloaded (was code_base=%#llx); watching for reload...",
                        (unsigned long long)last_patched_cb);
                last_patched_cb = 0;
            }
            continue;
        }

        if (code_base == last_patched_cb) {
            uint8_t cur_a[SITE_A_TGT_LEN];
            uint8_t cur_e[SITE_E_TGT_LEN];
            bool a_changed = (mem_read(active_pid, code_base + SITE_A_CODE_OFF, cur_a, sizeof(cur_a)) == 0 &&
                              memcmp(cur_a, SITE_A_PATCH, sizeof(cur_a)) != 0);
            bool e_changed = (mem_read(active_pid, code_base + SITE_E_CODE_OFF, cur_e, sizeof(cur_e)) == 0 &&
                              memcmp(cur_e, SITE_E_PATCH, sizeof(cur_e)) != 0);
            if (a_changed || e_changed) {
                log_msg("GameModes reloaded in-place at code_base=%#llx; re-applying...",
                        (unsigned long long)code_base);
                last_patched_cb = 0;
            }
        }

        if (code_base != last_patched_cb) {
            log_msg("resolved GameModes: P=%#llx code_base=%#llx code_len=0x%X (expected 0x%X)",
                    (unsigned long long)prog, (unsigned long long)code_base, code_len, GAMEMODES_CODE_LEN);
            int rc = apply_all_sites(active_pid, code_base, code_len, true);
            if (rc >= 0) {
                last_patched_cb = code_base;
                if (rc > 0)
                    send_notify("Active! (v3.0 Outfits+Guns)");
                else
                    send_notify("Already Active (v3.0)");
            }
        }
    }

    if (stop_revert && !quiet_takeover) {
        log_msg("stop/revert requested; restoring live GameModes bytes...");
        if (active_pid <= 0) {
            active_pid = find_gta_pid();
            if (active_pid > 0)
                active_base = find_eboot_base(active_pid);
        }
        if (active_pid > 0 && active_base != 0) {
            uint64_t prog = 0, code_base = 0;
            uint32_t code_len = 0;
            if (find_gamemodes_program(active_pid, active_base, &prog, &code_base, &code_len)) {
                (void)apply_all_sites(active_pid, code_base, code_len, false);
            }
        }
        send_notify("Reverted to stock");
        (void)unlink(STOP_PATH);
    } else if (quiet_takeover) {
        log_msg("yielding cleanly to newer instance (TAKEOVER)");
    }

    close(lock_sock);
    return 0;
}
