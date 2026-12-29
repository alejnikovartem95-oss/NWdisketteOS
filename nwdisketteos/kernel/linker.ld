ENTRY(_start)
SECTIONS {
    . = 0x100000;
    __kernel_start = .;
    .text : { build/kernel_entry.o(.text) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    __bss_start = .;
    .bss : { *(COMMON) *(.bss*) }
    __bss_end = .;
    __kernel_end = .;
    /DISCARD/ : { *(.eh_frame*) *(.comment*) *(.note*) *(.gnu*) }
}
