#ifndef MANDY_PATCH_SPEC_H
#define MANDY_PATCH_SPEC_H

#include <stdint.h>

/* Target title & binary layout (Grand Theft Auto VI PS5 PPSA38500 v01.002.001) */
#define MANDY_TITLE_ID             "PPSA38500"
#define MANDY_PATCH_VERSION        "1.1.0"

/* Dedicated console paths & loopback lock port (zero collision with VI-Patch 47991 / mvexport 45941) */
#define MANDY_DATA_DIR             "/data/mandy-face"
#define MANDY_CONFIG_PATH          MANDY_DATA_DIR "/config.txt"
#define MANDY_DEFAULT_LOG_PATH     MANDY_DATA_DIR "/payload.log"
#define MANDY_PREV_LOG_PATH        MANDY_DATA_DIR "/payload.prev.log"
#define MANDY_PID_PATH             MANDY_DATA_DIR "/mandy-face.pid"
#define MANDY_STOP_PATH            MANDY_DATA_DIR "/stop"
#define MANDY_LOCK_PORT            47997

/* Verified eboot.bin RVAs (PPSA38500 v01.002.001, PT_LOAD[0] file_off = RVA + 0x4000) */
#define MANDY_EBOOT_TEXT_FILE_BIAS 0x00004000u
#define MANDY_HOOK_RVA             0x0042DF66u  /* sub_42DEB0: lea rax, [rsi+rdx+10h] (5 bytes) */
#define MANDY_HOOK_LEN             5u
#define MANDY_HOOK_CACHE_LEN       8u           /* 0x0042DF66..0x0042DF6D inside 64B cache line 0x42DF40 */
#define MANDY_HOOK_REENTRY_RVA     0x0042DF77u  /* sub_42DEB0: pop rbx; retn */

/* Verified zero-overlap code cave & .bss reservations */
#define MANDY_CAVE_RVA             0x08F6A980u  /* 0x08F6A980..0x08F6ABC0 (48B above 0x8F6A950, 64B below 0x8F6AC00) */
#define MANDY_CAVE_MAX_SIZE        0x00000240u  /* 576 bytes */
#define MANDY_BSS_RVA              0x0E7C5600u  /* Inside FREE 0x0E7C5518..0x0E7C6000 (2,792 bytes) */
#define MANDY_BSS_SIZE             0x00000300u  /* 768 bytes reserved (640 bytes used; 1,792 B upper margin) */

/* Wardrobe catalog manager globals in eboot.bin */
#define MANDY_SLOTS_CAP_RVA        0x0E55FAF8u  /* uint32_t g_ItemSlotsCap */
#define MANDY_SLOTS_COUNT_RVA      0x0E55FAFCu  /* uint32_t g_ItemSlotsCount */
#define MANDY_SLOTS_PTR_RVA        0x0E55FB00u  /* ITEM_Slot *qword_E55FB00 (48-byte stride) */
#define MANDY_ITEM_SLOT_VTABLE_RVA 0x0A2B38D0u  /* Relocated ITEM_Slot vtable */

/* Coexistence / conflict detection markers in eboot.bin */
#define VIPATCH_40FPS_STEP_RVA     0x0ABBBA60u  /* Optional 40 FPS step constant or hook check */
#define VIPATCH_40FPS_HOOK_RVA     0x02DC0583u  /* VI-Patch 40 FPS site */
#define VIPATCH_FULLSWAP_HOOK_RVA  0x0113C28Cu  /* VI-Patch / onionhen g8 "Mandy replaces Lucia" hook */

/* Exact original bytes at 0x0042DF66..0x0042DF6D:
 *   0042df66: 48 8d 44 16 10   lea rax, [rsi+rdx+10h]
 *   0042df6b: 8b 44 01 04      mov eax, [rcx+rax+4]   (first 3 bytes 8b 44 01 included in 8B atomic write) */
static const uint8_t MANDY_HOOK_ORIG5[5] = {0x48, 0x8D, 0x44, 0x16, 0x10};
static const uint8_t MANDY_HOOK_TRAIL3[3] = {0x8B, 0x44, 0x01};
static const uint8_t VIPATCH_FULLSWAP_ORIG5[5] = {0xE8, 0x0F, 0x21, 0x00, 0x00};

/* Mandy donor values (verified from cs_mandy.raw & make-patch-manifest.py) */
#define MANDY_HEAD_TAG_VAL         0x66306975u
#define MANDY_BASE_STATE_HASH      0x44E21C90u  /* "BASE" */
#define MANDY_TAG_KEY_HEAD_REF     0x1C114E61u
#define MANDY_TAG_KEY_HEAD_ALIAS   0x4BFD27DDu
#define MANDY_KTEX_KEY_DETAIL      0x2633887Du

#define MANDY_FACE_ALBEDO_GUID     UINT64_C(0xDD22D536FB38B8A8)
#define MANDY_FACE_NORMAL_GUID     UINT64_C(0x1E15A50629E7A7FE)
#define MANDY_FACE_DETAIL_GUID     UINT64_C(0x7CD6EBC45CFB1011)
#define MANDY_EYE_GEOM_GUID        UINT64_C(0x7C7874C4C84D6015)
#define MANDY_EYE_ALBEDO_GUID      UINT64_C(0x307EEDD0F1687FBC)

/* Mandy fair body skin tone albedos (verified in cs_mandy.raw, player_story000_00.raw parents, and packs.rpf) */
#define MANDY_BODY_UPPER_ALBEDO    UINT64_C(0xD7071F8BA24E3738)  /* packs.rpf @ 0x49280 */
#define MANDY_BODY_LOWER_ALBEDO    UINT64_C(0x02C1B0930D8C1F3F)  /* packs.rpf @ 0x2D430 */
#define MANDY_BODY_LIMB_ALBEDO     UINT64_C(0x1832AA0167D806C5)  /* packs.rpf @ 0x48D90 (parent 0xDD500B66) */

/* Lucia stock body skin tone albedos */
#define LUCIA_BODY_UPPER_ALB_1     UINT64_C(0xCB95198F8A74CB70)
#define LUCIA_BODY_UPPER_ALB_2     UINT64_C(0x61210A63220F6879)
#define LUCIA_BODY_LOWER_ALB_1     UINT64_C(0xF108653387CDFDDD)
#define LUCIA_BODY_LOWER_ALB_2     UINT64_C(0x684784BDAAF9DD3C)
#define LUCIA_BODY_LIMB_ALB        UINT64_C(0x9138399AD1C3EE70)

/* Lucia stock values (verified from player_story000_00.raw, packs.rpf, & make-patch-manifest.py) */
#define LUCIA_HEAD_TAG_MAIN        0x1A0130E1u
#define LUCIA_HEAD_TAG_DISGUISE    0x6ECCB8BDu
#define LUCIA_FACE_ALBEDO_MAIN     UINT64_C(0x8EDB5664DA38C47E)
#define LUCIA_FACE_NORMAL_MAIN     UINT64_C(0x953715153D75447C)
#define LUCIA_FACE_DETAIL_MAIN     UINT64_C(0x444C7C993F38AFF7)
#define LUCIA_FACE_ALBEDO_DISG     UINT64_C(0x87D6571CA457D18F)
#define LUCIA_FACE_NORMAL_DISG     UINT64_C(0x0A7065354DAD5056)
#define LUCIA_EYE_GEOM_MAIN        UINT64_C(0x8B77064D77DAEEDC)
#define LUCIA_EYE_ALBEDO_MAIN      UINT64_C(0x429453B7A2EB9980)
#define LUCIA_EYE_GEOM_DISG        UINT64_C(0xAB8E1E6421B6C35A)
#define LUCIA_EYE_ALBEDO_DISG      UINT64_C(0x794F6D1C8C269F94)

/* Control block magic & 64-bit (item_id & 63) prefilter mask */
#define MANDY_MAGIC                0x4D445946u  /* "FYDM" */
#define MANDY_RULE_COUNT           17u
#define MANDY_ID_BITMASK64         UINT64_C(0x892C011805204900)

/* Rule behavior flags */
#define MANDY_RF_HEAD_TAG          0x01u  /* Tag 0x1C114E61 u32: old_head_tag <-> new_head_tag */
#define MANDY_RF_HEAD_ALIAS        0x02u  /* Tag 0x4BFD27DD u32: old_head_tag <-> new_head_tag */
#define MANDY_RF_EYE_GEOM_ALB      0x04u  /* STATE[BASE] +0x08 (geom) & +0x10 (albedo) */
#define MANDY_RF_FACE_ALB_NRM      0x08u  /* STATE[BASE] +0x10 (albedo) & +0x18 (normal) */
#define MANDY_RF_DETAIL_TEX        0x10u  /* STATE[BASE] keyed_tex[0x2633887D]->val+0x08 */
#define MANDY_RF_BODY_ALBEDO       0x20u  /* STATE[BASE] +0x10 (albedo): rule->old_guid_a <-> rule->old_guid_b */

/* 32-byte (0x20) per-item rule descriptor stored in .bss at 0x0E7C5660 */
struct mandy_item_rule {
    uint32_t item_id;       /* +0x00 */
    uint32_t flags;         /* +0x04 */
    uint32_t old_head_tag;  /* +0x08 */
    uint32_t is_child;      /* +0x0C: 0 = parent (17 manifest fields), 1 = sub_2B8F720 child */
    uint64_t old_guid_a;    /* +0x10: face albedo OR eye geometry */
    uint64_t old_guid_b;    /* +0x18: face normal OR eye albedo */
};

/* 416-byte (0x1A0) .bss block at 0x0E7C5600 */
struct mandy_bss_block {
    uint32_t magic;             /* +0x00: MANDY_MAGIC */
    uint32_t enabled;           /* +0x04: 1 = Mandy active, 0 = restore Lucia */
    uint64_t apply_hits;        /* +0x08: fields mutated Lucia -> Mandy by cave */
    uint64_t restore_hits;      /* +0x10: fields restored Mandy -> Lucia by cave */
    uint32_t new_head_tag;      /* +0x18: 0x66306975 */
    uint32_t base_state_name;   /* +0x1C: 0x44E21C90 */
    uint64_t new_face_albedo;   /* +0x20 */
    uint64_t new_face_normal;   /* +0x28 */
    uint64_t old_detail_tex;    /* +0x30 */
    uint64_t new_detail_tex;    /* +0x38 */
    uint64_t new_eye_geom;      /* +0x40 */
    uint64_t new_eye_albedo;    /* +0x48 */
    uint64_t id_bitmask64;      /* +0x50 */
    uint64_t lookup_hits;       /* +0x58: matched Lucia item lookups in sub_42DEB0 */
    struct mandy_item_rule rules[MANDY_RULE_COUNT]; /* +0x60 .. +0x19F */
};

typedef char mandy_item_rule_size_check[(sizeof(struct mandy_item_rule) == 0x20) ? 1 : -1];
typedef char mandy_bss_block_size_check[(sizeof(struct mandy_bss_block) == 0x280) ? 1 : -1];

/* Canonical 17-rule table:
 * - Rules 0..4: the 5 parent ITEMs comprising the exact 17 face/eye manifest fields (5 + 5 + 3 + 2 + 2 = 17).
 * - Rules 5..9: their 5 direct 1-to-1 child ITEMs (only non-zero when flattened by sub_2B8F720 in Slot 0).
 * - Rules 10..16: the 7 Lucia body skin tone ITEMs (upper torso/arms, lower legs/feet, limb variant) unified
 *   to Mandy's fair Caucasian albedo while keeping Lucia's body mesh, normal map, and full wardrobe untouched. */
static const struct mandy_item_rule MANDY_DEFAULT_RULES[MANDY_RULE_COUNT] = {
    /* 0: Primary Lucia head (5 fields) */
    {0x202CC73Fu, MANDY_RF_HEAD_TAG | MANDY_RF_HEAD_ALIAS | MANDY_RF_FACE_ALB_NRM | MANDY_RF_DETAIL_TEX,
     LUCIA_HEAD_TAG_MAIN, 0u, LUCIA_FACE_ALBEDO_MAIN, LUCIA_FACE_NORMAL_MAIN},
    /* 1: Alternate Lucia head (5 fields) */
    {0xB6693D58u, MANDY_RF_HEAD_TAG | MANDY_RF_HEAD_ALIAS | MANDY_RF_FACE_ALB_NRM | MANDY_RF_DETAIL_TEX,
     LUCIA_HEAD_TAG_MAIN, 0u, LUCIA_FACE_ALBEDO_MAIN, LUCIA_FACE_NORMAL_MAIN},
    /* 2: Disguise Lucia head (3 fields) */
    {0x1C2A333Bu, MANDY_RF_HEAD_TAG | MANDY_RF_FACE_ALB_NRM,
     LUCIA_HEAD_TAG_DISGUISE, 0u, LUCIA_FACE_ALBEDO_DISG, LUCIA_FACE_NORMAL_DISG},
    /* 3: Primary Lucia eyes (2 fields) */
    {0xDDE93772u, MANDY_RF_EYE_GEOM_ALB,
     0u, 0u, LUCIA_EYE_GEOM_MAIN, LUCIA_EYE_ALBEDO_MAIN},
    /* 4: Disguise Lucia eyes (2 fields) */
    {0xF4BB0664u, MANDY_RF_EYE_GEOM_ALB,
     0u, 0u, LUCIA_EYE_GEOM_DISG, LUCIA_EYE_ALBEDO_DISG},
    /* 5: Child of 0x202CC73F (Slot 0 sub_2B8F720 flattened albedo/normal) */
    {0x144E6EE3u, MANDY_RF_FACE_ALB_NRM,
     0u, 1u, LUCIA_FACE_ALBEDO_MAIN, LUCIA_FACE_NORMAL_MAIN},
    /* 6: Child of 0xB6693D58 (Slot 0 sub_2B8F720 flattened albedo/normal) */
    {0xA4EE28A8u, MANDY_RF_FACE_ALB_NRM,
     0u, 1u, LUCIA_FACE_ALBEDO_MAIN, LUCIA_FACE_NORMAL_MAIN},
    /* 7: Child of 0x1C2A333B (Slot 0 sub_2B8F720 flattened albedo/normal) */
    {0xABC637DAu, MANDY_RF_FACE_ALB_NRM,
     0u, 1u, LUCIA_FACE_ALBEDO_DISG, LUCIA_FACE_NORMAL_DISG},
    /* 8: Child of 0xDDE93772 (Slot 0 sub_2B8F720 flattened geom/albedo) */
    {0x9B098D4Eu, MANDY_RF_EYE_GEOM_ALB,
     0u, 1u, LUCIA_EYE_GEOM_MAIN, LUCIA_EYE_ALBEDO_MAIN},
    /* 9: Child of 0xF4BB0664 (Slot 0 sub_2B8F720 flattened geom/albedo) */
    {0xCD0B9B15u, MANDY_RF_EYE_GEOM_ALB,
     0u, 1u, LUCIA_EYE_GEOM_DISG, LUCIA_EYE_ALBEDO_DISG},
    /* 10: Lucia upper body / torso+arms main skin albedo -> Mandy upper skin albedo */
    {0x6675A3A8u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_UPPER_ALB_1, MANDY_BODY_UPPER_ALBEDO},
    /* 11: Lucia upper body alt skin albedo -> Mandy upper skin albedo */
    {0x492EEE75u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_UPPER_ALB_2, MANDY_BODY_UPPER_ALBEDO},
    /* 12: Lucia upper body variant (cat 0x560BFB65) -> Mandy upper skin albedo */
    {0xC4A50FF5u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_UPPER_ALB_1, MANDY_BODY_UPPER_ALBEDO},
    /* 13: Lucia lower body / legs main skin albedo -> Mandy lower skin albedo */
    {0x06BED6F8u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_LOWER_ALB_1, MANDY_BODY_LOWER_ALBEDO},
    /* 14: Lucia lower body alt skin albedo -> Mandy lower skin albedo */
    {0x07D27AF3u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_LOWER_ALB_2, MANDY_BODY_LOWER_ALBEDO},
    /* 15: Lucia lower body bare/heel variant (cat 0xC8BC4E01) -> Mandy lower skin albedo */
    {0x5BA5864Bu, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_LOWER_ALB_2, MANDY_BODY_LOWER_ALBEDO},
    /* 16: Lucia limb/hands variant (cat 0x9D283797) -> fair parent 0xDD500B66 skin albedo */
    {0x343C3D48u, MANDY_RF_BODY_ALBEDO,
     0u, 0u, LUCIA_BODY_LIMB_ALB, MANDY_BODY_LIMB_ALBEDO},
};

/* Verified RAGE Wardrobe Runtime Struct Layouts (eboot.bin v01.002.001) */
struct rage_item_slot {
    uint64_t vtable;            /* +0x00 */
    uint32_t items_cap;         /* +0x08 */
    uint32_t items_count;       /* +0x0C */
    uint64_t items_ptr;         /* +0x10 -> struct rage_item[] */
    uint32_t hash_group_count;  /* +0x18 */
    uint32_t hash_elem_count;   /* +0x1C */
    uint64_t hash_groups;       /* +0x20 */
    uint8_t  is_loaded;         /* +0x28 */
    uint8_t  pad_29[7];         /* +0x29 */
};

struct rage_tag_entry {
    uint32_t key;               /* +0x00 */
    uint32_t pad_04;            /* +0x04 */
    uint32_t values_cap;        /* +0x08 */
    uint32_t values_cnt;        /* +0x0C */
    uint64_t values_ptr;        /* +0x10 -> uint32_t[] */
};

struct rage_item {
    uint32_t id;                /* +0x00 */
    uint32_t parent;            /* +0x04 */
    uint32_t states_cap;        /* +0x08 */
    int32_t  states_count;      /* +0x0C */
    uint64_t states_ptr;        /* +0x10 -> struct rage_state[] */
    uint32_t category;          /* +0x18 */
    uint8_t  rsvd_1c[0x0C];     /* +0x1C */
    uint8_t  tags_is_sorted;    /* +0x28 */
    uint8_t  pad_29[7];         /* +0x29 */
    uint64_t tags_ptr;          /* +0x30 -> struct rage_tag_entry[] */
    uint16_t tags_count;        /* +0x38 */
    uint16_t tags_cap;          /* +0x3A */
    uint32_t pad_3c;            /* +0x3C */
    uint8_t  rsvd_40[0x18];     /* +0x40..+0x57 */
};

struct rage_ktex_entry {
    uint32_t key;               /* +0x00 */
    uint32_t pad_04;            /* +0x04 */
    uint64_t val_obj;           /* +0x08 -> tex_guid at val_obj + 0x08 */
};

struct rage_state {
    uint32_t name;              /* +0x00 */
    uint32_t pad_04;            /* +0x04 */
    uint64_t geometry;          /* +0x08 */
    uint64_t albedo;            /* +0x10 */
    uint64_t normal;            /* +0x18 */
    uint64_t fourth_slot;       /* +0x20 */
    uint8_t  ktex_is_sorted;    /* +0x28 */
    uint8_t  pad_29[7];         /* +0x29 */
    uint64_t ktex_ptr;          /* +0x30 -> struct rage_ktex_entry[] */
    uint16_t ktex_count;        /* +0x38 */
    uint16_t ktex_cap;          /* +0x3A */
    uint32_t pad_3c;            /* +0x3C */
    uint8_t  tail_40[0x78];     /* +0x40..+0xB7 */
};

typedef char rage_item_slot_size_check[(sizeof(struct rage_item_slot) == 0x30) ? 1 : -1];
typedef char rage_tag_entry_size_check[(sizeof(struct rage_tag_entry) == 0x18) ? 1 : -1];
typedef char rage_item_size_check[(sizeof(struct rage_item) == 0x58) ? 1 : -1];
typedef char rage_ktex_entry_size_check[(sizeof(struct rage_ktex_entry) == 0x10) ? 1 : -1];
typedef char rage_state_size_check[(sizeof(struct rage_state) == 0xB8) ? 1 : -1];

#endif /* MANDY_PATCH_SPEC_H */
