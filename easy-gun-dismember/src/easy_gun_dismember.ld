/* Linker script for PPSA38500: Easy Gun Dismemberment & Headshot Explosion */

g_LocalPlayerPed       = 0x0DCDBCB0;
fn_GetAmmoDamageType   = 0x01072FF0;
fn_GetProtectedPedInfo = 0x00011560;

ret_prob_stock         = 0x050F36DA;
ret_prob_pass          = 0x050F36FB;
ret_mask_stock         = 0x050F3AD1;
ret_mask_pass          = 0x050F3BBC;

SECTIONS {
    .text.hook_prob 0x050F36D2 : { *(.text.hook_prob) }
    .text.hook_mask 0x050F3ACA : { *(.text.hook_mask) }

    /*
     * Zero-filled .text tail cave 0x08F6AE70..0x08F6AFE0 (368 B):
     * Zero overlap with mandy-face-only.elf (0x08F6A980), anywhere-outfit.elf (0 eboot bytes),
     * common PPSA38500 cheat packs, and all default-ON VI-Patch features.
     * Shares only the default-OFF VI-Patch "Custom radio" slot (mutually exclusive with Custom radio=1).
     */
    .text.helper     0x08F6AE70 : { *(.text.helper) }
    .text.tramp_prob 0x08F6AF10 : { *(.text.tramp_prob) }
    .text.tramp_mask 0x08F6AF50 : { *(.text.tramp_mask) }

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
