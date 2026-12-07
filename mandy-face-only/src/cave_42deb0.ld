OUTPUT_ARCH(i386:x86-64)
ENTRY(mandy_cave_entry)

bss_ctrl     = 0x0E7C5600;
hook_reentry = 0x0042DF77;

SECTIONS {
    . = 0x08F6A980;
    .text : {
        *(.text*)
    }
    /DISCARD/ : {
        *(.note*)
        *(.eh_frame*)
        *(.comment*)
    }
}
