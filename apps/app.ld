OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)
SECTIONS
{
    . = 0x01000000 - 12;
    .header : { *(.header) }
    program_start = .;
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) BYTE(0) }
    program_end = .;
    program_size = program_end - program_start;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
    ASSERT(program_end - program_start <= 65536, "LXE application too large")
}
