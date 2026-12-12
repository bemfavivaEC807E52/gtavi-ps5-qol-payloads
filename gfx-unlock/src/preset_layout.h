#ifndef GFX_UNLOCK_PRESET_LAYOUT_H
#define GFX_UNLOCK_PRESET_LAYOUT_H

#include <stdint.h>

#define IMAGE_BASE         0x00400000u
#define IMAGE_LAST_RVA     0x0f60e048u

/* Entry of ApplyGraphicsSettings(owner=rdi, settings=rsi, flag=edx).
 * 16-byte aligned; original 8 bytes: 55 48 89 e5 41 57 41 56
 * (push rbp; mov rbp, rsp; push r15; push r14). */
#define APPLY_HOOK_RVA     0x03f73560u
#define APPLY_REENTRY_RVA  0x03f73566u
#define APPLY_CALL_RVA     0x03f72d37u
#define APPLY_CALLEE_RVA   0x03f73560u

/* Verified .text cave (0x08F6BC70..0x08F6BDD0, 16B aligned 352 B; clear of all 37 zhCN cheats,
 * ps5-mvexport, ps5-mvfg, and active VI-Patch mods; mutually exclusive only with default-OFF
 * VI-Patch:Gyro aim which already overlaps active mod[28]) and FREE BSS (0x0E7C5908..0x0E7C6000,
 * 1784 B -> 16B aligned 352 B block). */
#define CAVE_RVA           0x08f6bc70u
#define CAVE_MAX_SIZE      352u
#define BSS_RVA            0x0e7c5910u
#define BSS_SIZE           0x160u
#define GFX_BSS_MAGIC      0x55584647u /* "GFXU" */
#define GFX_FIELD_COUNT    12u

#define APPLIED_RVA        0x0bed56ecu
#define PRO_FLAG_RVA       0x0e0e7650u
#define BVH8_FLAG_RVA      0x0e7c2180u
#define PRESET_VT_RVA      0x0a3b20e8u
#define PRESET_OWNER_OFF   0x808u
#define PRESET_KEY_OFF     0x698u
#define BVH_QUALITY_OFF    0x4b4u
#define BASE_PRESET_KEY    0xcafed00du
#define BASE_BVH_QUALITY   2u

#define GFX_STATUS_IDLE         0u
#define GFX_STATUS_APPLIED      1u
#define GFX_STATUS_SKIP_HW      2u
#define GFX_STATUS_SKIP_FRAME   3u
#define GFX_STATUS_SKIP_DIVERGE 4u

struct gfx_bss_entry {
    uint32_t offset;
    uint32_t width;
    uint32_t stock;
    uint32_t desired;
};

struct gfx_bss_block {
    uint32_t magic;                            /* +0x00 */
    uint32_t enabled;                          /* +0x04 */
    uint32_t field_count;                      /* +0x08 */
    uint32_t last_status;                      /* +0x0C */
    uint64_t calls_total;                      /* +0x10 */
    uint64_t calls_applied;                    /* +0x18 */
    uint64_t calls_skipped;                    /* +0x20 */
    uint64_t last_owner;                       /* +0x28 */
    uint64_t last_stage;                       /* +0x30 */
    uint32_t last_key;                         /* +0x38 */
    uint32_t last_bvh;                         /* +0x3C */
    uint32_t before[GFX_FIELD_COUNT];          /* +0x40..+0x6F */
    uint32_t after[GFX_FIELD_COUNT];           /* +0x70..+0x9F */
    struct gfx_bss_entry entries[GFX_FIELD_COUNT]; /* +0xA0..+0x15F */
};

/* All signatures are verified read-only before arming; only APPLY_HOOK_RVA is patched. */
#define BUILD_SIGNATURES(SIGNATURE) \
    SIGNATURE(0x03f73560, 0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x81,0xec,0xb8,0x06,0x00,0x00) \
    SIGNATURE(0x03f72d29, 0x48,0x89,0xdf,0x4c,0x89,0xe6,0x41,0x88,0x84,0x24,0x2c,0x04,0x00,0x00,0xe8,0x24,0x08,0x00,0x00) \
    SIGNATURE(0x03f73f11, 0x83,0xbb,0x88,0x0c,0x00,0x00,0x00,0xc6,0x05,0xcd,0x17,0xf6,0x07,0x01) \
    SIGNATURE(0x0851ca79, 0x80,0x3d,0xd0,0xab,0xbc,0x05,0x01,0x75,0x07,0xc6,0x05,0xf7,0x56,0x2a,0x06,0x01) \
    SIGNATURE(0x03e0fb69, 0x80,0x3d,0xe0,0x7a,0x2d,0x0a,0x00) \
    SIGNATURE(0x041c587f, 0x0f,0xb6,0x05,0xca,0x1d,0xf2,0x09) \
    SIGNATURE(0x063ef6ae, 0x80,0x3d,0x9b,0x7f,0xcf,0x07,0x00)

#endif
