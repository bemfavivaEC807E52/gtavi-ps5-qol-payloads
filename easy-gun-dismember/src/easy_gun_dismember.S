.intel_syntax noprefix

/*
 * PPSA38500 (GTA VI v01.002.001): Easy Gun Dismemberment & Headshot Explosion
 *
 * Strictly XOM-safe: zero data reads/writes in .text; all constants are immediates
 * or external .bss/.data globals. 100% SysV x86-64 ABI compliant (16B aligned calls).
 */

.section .text.helper, "ax", @progbits
.globl helper_qualify
helper_qualify:
    sub     rsp, 8                          /* align stack to 16B before calls */
    mov     rax, qword ptr [rip + g_LocalPlayerPed]
    test    rax, rax
    je      .Lfail
    cmp     qword ptr [rbp - 0x1A0], rax    /* attacker == local player */
    jne     .Lfail
    cmp     qword ptr [rbp - 0x108], rax    /* victim != local player */
    je      .Lfail
    mov     rsi, qword ptr [rbp - 0x140]    /* hit context ptr */
    test    rsi, rsi
    je      .Lfail
    mov     ecx, dword ptr [rsi]            /* hit context flags (bit 1 = melee -> type 2) */
    mov     rdx, qword ptr [rbp - 0x150]    /* hit weapon/ammo record */
    test    rdx, rdx
    je      .Lfail
    mov     edi, dword ptr [rdx + 0x78]     /* ammo_hash */
    mov     esi, dword ptr [rdx + 0x7C]     /* weapon_hash */
    xor     edx, edx                        /* default = 0 */
    call    fn_GetAmmoDamageType            /* 0x01072FF0 */
    and     eax, -3                         /* match stock lethal-bullet predicate (types 4 & 6; rejects 2,5,7,14,15,16) */
    cmp     eax, 4
    jne     .Lfail
    mov     rax, qword ptr [rbp - 0x108]    /* victim ped ptr */
    test    rax, rax
    je      .Lfail
    mov     edi, dword ptr [rax + 0x9C]     /* victim ped handle */
    call    fn_GetProtectedPedInfo          /* 0x00011560 */
    test    rax, rax
    je      .Lpass
    test    byte ptr [rax + 0x10], 0x20
    je      .Lpass
    cmp     qword ptr [rax + 0x8A8], 0
    jne     .Lfail
.Lpass:
    mov     eax, 1
    add     rsp, 8
    ret
.Lfail:
    xor     eax, eax
    add     rsp, 8
    ret

.section .text.tramp_prob, "ax", @progbits
.globl tramp_prob
tramp_prob:
    push    rax                             /* save RNG rax (rsp: 0 -> 8 mod 16) */
    sub     rsp, 0x18                       /* rsp: 8 -> 0 mod 16 */
    vmovss  dword ptr [rsp], xmm0           /* preserve stock probability float */
    call    helper_qualify
    test    eax, eax
    jne     .Lprob_pass
    vmovss  xmm0, dword ptr [rsp]           /* restore stock probability float */
    add     rsp, 0x18
    pop     rax                             /* restore RNG rax */
    vxorps  xmm1, xmm1, xmm1                /* displaced 0x050F36D2 */
    vucomiss xmm0, xmm1                     /* displaced 0x050F36D6 */
    jmp     ret_prob_stock                  /* 0x050F36DA */
.Lprob_pass:
    add     rsp, 0x18
    pop     rax
    jmp     ret_prob_pass                   /* 0x050F36FB */

.section .text.tramp_mask, "ax", @progbits
.globl tramp_mask
tramp_mask:
    call    helper_qualify                  /* rsp % 16 == 0 at call */
    test    eax, eax
    jne     .Lmask_pass
    mov     rax, qword ptr [rbp - 0x150]    /* displaced 0x050F3ACA */
    jmp     ret_mask_stock                  /* 0x050F3AD1 */
.Lmask_pass:
    jmp     ret_mask_pass                   /* 0x050F3BBC */

.section .text.hook_prob, "ax", @progbits
.globl hook_prob
hook_prob:
    jmp     tramp_prob
    .byte   0x0F, 0x1F, 0x00                /* 3-byte NOP (total 8 bytes = 0x050F36D2..0x050F36DA) */

.section .text.hook_mask, "ax", @progbits
.globl hook_mask
hook_mask:
    jmp     tramp_mask
    .byte   0x66, 0x90                      /* 2-byte NOP (total 7 bytes = 0x050F3ACA..0x050F3AD1) */
