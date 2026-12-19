OUTPUT_FORMAT(elf32-i386)
SECTIONS {
 . = 0x01800000;
 .labapi : { KEEP(*(.labapi)) }
 .text : { *(.text*) }
 .rodata : { *(.rodata*) }
 .data : { *(.data*) }
 .bss (NOLOAD) : { *(.bss*) *(COMMON) }
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
 ASSERT(. <= 0x01880000, "Lab exceeds reserved test area")
}
