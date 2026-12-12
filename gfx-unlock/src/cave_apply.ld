OUTPUT_ARCH(i386:x86-64)
ENTRY(gfx_cave_entry)

bss_ctrl      = 0x0E7C5910;
is_ps5_pro    = 0x0E0E7650;
bvh8_flag     = 0x0E7C2180;
preset_vtable = 0x0A3B20E8;
hook_reentry  = 0x03F73566;

SECTIONS {
    . = 0x08F6BC70;
    .text : {
        *(.text*)
    }
    /DISCARD/ : {
        *(.note*)
        *(.eh_frame*)
        *(.comment*)
    }
}
