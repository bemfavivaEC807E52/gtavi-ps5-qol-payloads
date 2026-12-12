/* cave_apply.S — Zero-ptrace prologue trampoline for ApplyGraphicsSettings (0x03F73560)
 * Target: GTA VI PS5 (PPSA38500 v01.002.001, Base PS5)
 *
 * Hook site:   0x03F73560 (6B: 55 48 89 E5 41 57 = push rbp; mov rbp,rsp; push r15)
 *              Replaced atomically (8B aligned) with: E9 <rel32> 90 41 56
 * Cave RVA:    0x08F6BC70 (max 352B inside 0x08F6BC70..0x08F6BDD0; clear of all 37 cheats/mvexport/mvfg, mutually exclusive only with default-OFF VI-Patch:Gyro aim)
 * BSS RVA:     0x0E7C5910 (struct gfx_bss_block, 352B inside FREE BSS 0x0E7C5908..0x0E7C6000)
 * Re-entry:    0x03F73566 (push r14 ...)
 *
 * ABI contract at 0x03F73560 entry:
 *   rdi = owner, rsi = settings root, edx = apply flag.
 *   Preserves all GPRs (including callee-saved rbx) and rflags before executing
 *   the displaced 6-byte prologue and jumping to 0x03F73566.
 */
.intel_syntax noprefix
.text
.globl gfx_cave_entry

gfx_cave_entry:
    push    rax
    push    rbx
    push    rcx
    push    rdx
    push    r8
    push    r9
    pushfq

    lea     r8, [rip + bss_ctrl]
    cmp     dword ptr [r8 + 0x00], 0x55584647    /* magic == "GFXU" */
    jne     .Ldone
    cmp     dword ptr [r8 + 0x04], 1             /* enabled == 1 */
    jne     .Ldone
    cmp     dword ptr [r8 + 0x08], 12            /* field_count == 12 */
    jne     .Ldone

    lock inc qword ptr [r8 + 0x10]               /* calls_total++ */

    /* Hardware guard: refuse unless Base PS5 (isPs5Pro == 0 && BVH8 == 0). */
    mov     al, byte ptr [rip + is_ps5_pro]
    or      al, byte ptr [rip + bvh8_flag]
    jnz     .Lskip_hw

    /* Frame / struct guard: exact canonical user range [0x10000, 1<<47), vtable, key & BVH High. */
    mov     rax, rdi
    or      rax, rsi
    shr     rax, 47
    jnz     .Lskip_frame
    cmp     rdi, 0x10000
    jb      .Lskip_frame
    cmp     rsi, 0x10000
    jb      .Lskip_frame
    lea     rax, [rip + preset_vtable]           /* IMAGE_BASE + 0x0A3B20E8 */
    cmp     qword ptr [rsi], rax
    jne     .Lskip_frame
    mov     eax, dword ptr [rsi + 0x698]         /* preset key */
    mov     dword ptr [r8 + 0x38], eax
    cmp     eax, 0xCAFED00D
    jne     .Lskip_frame
    mov     eax, dword ptr [rsi + 0x4B4]         /* bvhQuality */
    mov     dword ptr [r8 + 0x3C], eax
    cmp     eax, 2
    jne     .Lskip_frame

    /* Pass 1: fail-closed read & validate all 12 fields before mutating any byte. */
    lea     rbx, [r8 + 0xA0]                     /* &entries[0] */
    xor     r9d, r9d
.Lval_loop:
    mov     eax, dword ptr [rbx + 0x00]          /* offset (zero-extended into rax) */
    mov     edx, dword ptr [rbx + 0x04]          /* width (1 or 4) */
    cmp     edx, 1
    je      .Lval_u8
    cmp     edx, 4
    jne     .Lskip_diverge
    mov     ecx, dword ptr [rsi + rax]
    jmp     .Lval_cmp
.Lval_u8:
    movzx   ecx, byte ptr [rsi + rax]
.Lval_cmp:
    cmp     ecx, dword ptr [rbx + 0x08]          /* == stock? */
    je      .Lval_ok
    cmp     ecx, dword ptr [rbx + 0x0C]          /* == desired (re-apply)? */
    jne     .Lskip_diverge
.Lval_ok:
    mov     dword ptr [r8 + r9*4 + 0x40], ecx    /* before[r9] */
    add     rbx, 0x10
    inc     r9d
    cmp     r9d, 12
    jb      .Lval_loop

    /* Pass 2: all 12 fields verified; write desired values with exact widths. */
    sub     rbx, 0xC0                            /* rewind to &entries[0] */
    xor     r9d, r9d
.Lapply_loop:
    mov     eax, dword ptr [rbx + 0x00]          /* offset */
    mov     ecx, dword ptr [rbx + 0x0C]          /* desired */
    cmp     dword ptr [rbx + 0x04], 1            /* width == 1? */
    je      .Lapply_u8
    mov     dword ptr [rsi + rax], ecx
    jmp     .Lapply_rec
.Lapply_u8:
    mov     byte ptr [rsi + rax], cl
.Lapply_rec:
    mov     dword ptr [r8 + r9*4 + 0x70], ecx    /* after[r9] */
    add     rbx, 0x10
    inc     r9d
    cmp     r9d, 12
    jb      .Lapply_loop

    mov     qword ptr [r8 + 0x28], rdi           /* last_owner */
    mov     qword ptr [r8 + 0x30], rsi           /* last_stage */
    mov     dword ptr [r8 + 0x0C], 1             /* GFX_STATUS_APPLIED */
    lock inc qword ptr [r8 + 0x18]               /* calls_applied++ */
    jmp     .Ldone

.Lskip_hw:
    push    2                                    /* GFX_STATUS_SKIP_HW */
    pop     rax
    jmp     .Lskip_set
.Lskip_frame:
    push    3                                    /* GFX_STATUS_SKIP_FRAME */
    pop     rax
    jmp     .Lskip_set
.Lskip_diverge:
    push    4                                    /* GFX_STATUS_SKIP_DIVERGE */
    pop     rax
.Lskip_set:
    mov     dword ptr [r8 + 0x0C], eax
    lock inc qword ptr [r8 + 0x20]               /* calls_skipped++ */

.Ldone:
    popfq
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    pop     rbx
    pop     rax

    /* Displaced 6-byte prologue of 0x03F73560 */
    push    rbp
    mov     rbp, rsp
    push    r15
    jmp     hook_reentry
