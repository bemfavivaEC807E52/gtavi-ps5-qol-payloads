/* cave_42deb0.S — Surgical sub_42DEB0 found-item epilogue cave for GTA VI PS5 (PPSA38500 v01.002.001)
 *
 * Hook site:   0x0042DF66 (5B: 48 8D 44 16 10 = lea rax, [rsi+rdx+0x10]) -> E9 15 CA B3 08
 * Cave RVA:    0x08F6A980 (max 576B = 0x240B, zero overlap with VI-Patch, mvexport, and onionhen)
 * BSS RVA:     0x0E7C5600 (struct mandy_bss_block, 416B inside FREE 0x0E7C5518..0x0E7C6000)
 * Re-entry:    0x0042DF77 (pop rbx; retn)
 *
 * Register contract at 0x0042DF66:
 *   rdi = ITEM_Slot *slot (preserved untouched)
 *   rcx = slot->hash_groups
 *   rsi = group_byte_offset
 *   rdx = elem_byte_offset
 *   [rsp] = caller's saved rbx
 */
.intel_syntax noprefix
.text
.globl mandy_cave_entry

mandy_cave_entry:
    /* 1. Execute original 0x0042DF66..0x0042DF76 instructions to compute ITEM *rax */
    lea     rax, [rsi + rdx + 0x10]
    mov     eax, dword ptr [rcx + rax + 0x04]
    imul    rax, rax, 0x58
    add     rax, qword ptr [rdi + 0x10]

    /* 2. Fast 64-bit bitmask prefilter on (item->id & 63) — 76.6% exit with zero memory reads */
    mov     ecx, dword ptr [rax]
    movabs  rdx, 0x892C011805204900
    bt      rdx, rcx
    jnc     .Lfast_exit

    /* 3. Verify .bss control block magic ("FYDM" = 0x4D445946) */
    lea     r8, [rip + bss_ctrl]
    cmp     dword ptr [r8 + 0x00], 0x4D445946
    jne     .Lfast_exit

    /* 4. Scan 17 Lucia face/eye/body-skin ITEM rules at [r8 + 0x60], stride 0x20 */
    lea     r9, [r8 + 0x60]
    mov     edx, 17
.Lrule_loop:
    cmp     dword ptr [r9 + 0x00], ecx
    je      .Lmatched
    add     r9, 0x20
    dec     edx
    jnz     .Lrule_loop

.Lfast_exit:
    jmp     hook_reentry

.Lmatched:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15

    mov     r15, rax                        /* r15 = ITEM *item (saved across cmpxchg) */
    mov     r12d, dword ptr [r8 + 0x04]     /* r12d = ctrl->enabled (1=Mandy, 0=restore Lucia) */
    mov     r13d, dword ptr [r9 + 0x04]     /* r13d = rule->flags */
    xor     r14d, r14d                      /* r14  = mutated field counter */
    lock inc qword ptr [r8 + 0x58]          /* ctrl->lookup_hits++ */

    /* MANDY_RF_HEAD_TAG (0x01): tag 0x1C114E61 */
    test    r13b, 0x01
    jz      .Lcheck_alias
    mov     ecx, 0x1C114E61
    mov     edx, dword ptr [r9 + 0x08]      /* rule->old_head_tag */
    mov     esi, dword ptr [r8 + 0x18]      /* ctrl->new_head_tag (0x66306975) */
    call    .Lpatch_tag

.Lcheck_alias:
    /* MANDY_RF_HEAD_ALIAS (0x02): tag 0x4BFD27DD */
    test    r13b, 0x02
    jz      .Lfind_state
    mov     ecx, 0x4BFD27DD
    mov     edx, dword ptr [r9 + 0x08]
    mov     esi, dword ptr [r8 + 0x18]
    call    .Lpatch_tag

.Lfind_state:
    /* Locate STATE[ctrl->base_state_name] (0x44E21C90 = BASE), stride 0xB8 */
    movsxd  r10, dword ptr [r15 + 0x0C]     /* item->states_count */
    test    r10, r10
    jle     .Lfinish
    mov     r11, qword ptr [r15 + 0x10]     /* item->states_ptr */
    test    r11, r11
    jz      .Lfinish
    mov     ecx, dword ptr [r8 + 0x1C]      /* 0x44E21C90 */
.Lstate_loop:
    cmp     dword ptr [r11 + 0x00], ecx
    je      .Lgot_state
    add     r11, 0xB8
    dec     r10
    jnz     .Lstate_loop
    jmp     .Lfinish

.Lgot_state:
    /* MANDY_RF_EYE_GEOM_ALB (0x04): state->geometry (+0x08) & state->albedo (+0x10) */
    test    r13b, 0x04
    jz      .Lcheck_face_state
    lea     rbx, [r11 + 0x08]
    mov     rdx, qword ptr [r9 + 0x10]
    mov     rsi, qword ptr [r8 + 0x40]
    call    .Lpatch_u64
    lea     rbx, [r11 + 0x10]
    mov     rdx, qword ptr [r9 + 0x18]
    mov     rsi, qword ptr [r8 + 0x48]
    call    .Lpatch_u64

.Lcheck_face_state:
    /* MANDY_RF_FACE_ALB_NRM (0x08): state->albedo (+0x10) & state->normal (+0x18) */
    test    r13b, 0x08
    jz      .Lcheck_detail
    lea     rbx, [r11 + 0x10]
    mov     rdx, qword ptr [r9 + 0x10]
    mov     rsi, qword ptr [r8 + 0x20]
    call    .Lpatch_u64
    lea     rbx, [r11 + 0x18]
    mov     rdx, qword ptr [r9 + 0x18]
    mov     rsi, qword ptr [r8 + 0x28]
    call    .Lpatch_u64

.Lcheck_detail:
    /* MANDY_RF_BODY_ALBEDO (0x20): state->albedo (+0x10) using rule->old_guid_a <-> rule->old_guid_b */
    test    r13b, 0x20
    jz      .Lcheck_detail_tex
    lea     rbx, [r11 + 0x10]
    mov     rdx, qword ptr [r9 + 0x10]
    mov     rsi, qword ptr [r9 + 0x18]
    call    .Lpatch_u64

.Lcheck_detail_tex:
    /* MANDY_RF_DETAIL_TEX (0x10): state->keyed_textures[0x2633887D]->val_obj + 0x08 */
    test    r13b, 0x10
    jz      .Lfinish
    movzx   r10d, word ptr [r11 + 0x38]
    test    r10d, r10d
    jz      .Lfinish
    mov     rcx, qword ptr [r11 + 0x30]
    test    rcx, rcx
    jz      .Lfinish
.Lktex_loop:
    cmp     dword ptr [rcx + 0x00], 0x2633887D
    je      .Lgot_ktex
    add     rcx, 0x10
    dec     r10d
    jnz     .Lktex_loop
    jmp     .Lfinish

.Lgot_ktex:
    mov     rbx, qword ptr [rcx + 0x08]
    test    rbx, rbx
    jz      .Lfinish
    add     rbx, 0x08
    mov     rdx, qword ptr [r8 + 0x30]
    mov     rsi, qword ptr [r8 + 0x38]
    call    .Lpatch_u64

.Lfinish:
    test    r14, r14
    jz      .Lrestore_regs
    test    r12d, r12d
    jz      .Linc_restore
    lock add qword ptr [r8 + 0x08], r14     /* ctrl->apply_hits += r14 */
    jmp     .Lrestore_regs
.Linc_restore:
    lock add qword ptr [r8 + 0x10], r14     /* ctrl->restore_hits += r14 */

.Lrestore_regs:
    mov     rax, r15
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    jmp     hook_reentry

/* Helper: patch u32 TagEntry::values_ptr[0]
 * In: ecx = tag_key, edx = lucia_u32, esi = mandy_u32, r15 = ITEM*, r12d = enabled */
.Lpatch_tag:
    movzx   r10d, word ptr [r15 + 0x38]
    test    r10d, r10d
    jz      .Lpt_ret
    mov     r11, qword ptr [r15 + 0x30]
    test    r11, r11
    jz      .Lpt_ret
.Lpt_loop:
    cmp     dword ptr [r11 + 0x00], ecx
    je      .Lpt_found
    add     r11, 0x18
    dec     r10d
    jnz     .Lpt_loop
    ret
.Lpt_found:
    cmp     dword ptr [r11 + 0x0C], 0
    je      .Lpt_ret
    mov     rbx, qword ptr [r11 + 0x10]
    test    rbx, rbx
    jz      .Lpt_ret
    mov     eax, edx
    test    r12d, r12d
    jnz     .Lpt_cmp
    mov     eax, esi
    mov     esi, edx
.Lpt_cmp:
    cmp     dword ptr [rbx], eax
    jne     .Lpt_ret
    lock cmpxchg dword ptr [rbx], esi
    jne     .Lpt_ret
    inc     r14
.Lpt_ret:
    ret

/* Helper: patch u64 GUID slot (preserves r11 = STATE*)
 * In: rbx = uint64_t*, rdx = lucia_u64, rsi = mandy_u64, r12d = enabled */
.Lpatch_u64:
    mov     rax, rdx
    test    r12d, r12d
    jnz     .Lpu_cmp
    mov     rax, rsi
    mov     rsi, rdx
.Lpu_cmp:
    cmp     qword ptr [rbx], rax
    jne     .Lpu_ret
    lock cmpxchg qword ptr [rbx], rsi
    jne     .Lpu_ret
    inc     r14
.Lpu_ret:
    ret
