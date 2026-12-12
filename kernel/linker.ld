OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)

PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x10000;
    .text : { *(.text*) } :code
    .rodata : { *(.rodata*) } :code
    .data : { *(.data*) } :data
    __kernel_file_end = .;

    .dma_buffer 0x00030000 (NOLOAD) :
    {
        *(.dma_buffer)
    } :data

    .fs_pool 0x00700000 (NOLOAD) :
    {
        *(.fs_pool)
    } :data

    .bss 0x00800000 (NOLOAD) :
    {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        __bss_end = .;
    } :data

    .floppy_buffer 0x00A00000 (NOLOAD) :
    {
        *(.floppy_buffer)
    } :data

    .lxe_program 0x01000000 (NOLOAD) :
    {
        . += 0x10000;
    } :data

    .lxe_overlay 0x01200000 (NOLOAD) :
    {
        . += 0x300000;
    } :data

    .lxe_parent 0x01500000 (NOLOAD) :
    {
        . += 0x10000;
    } :data

    .lxe_parent_overlay 0x01600000 (NOLOAD) :
    {
        . += 0x300000;
    } :data

    .snapshot 0x01A00000 (NOLOAD) :
    {
        *(.snapshot)
    } :data

    ASSERT(SIZEOF(.snapshot) <= 0x110000, "Snapshot buffer too large")
    ASSERT(__kernel_file_end <= 0x1F000, "Kernel file exceeds 120 loaded sectors")
    ASSERT(SIZEOF(.dma_buffer) <= 0x10000, "DMA buffer exceeds reserved region")
    ASSERT(SIZEOF(.floppy_buffer) <= 0x100000, "Floppy buffer exceeds reserved memory")
    ASSERT(SIZEOF(.fs_pool) <= 0x100000, "File pool exceeds reserved memory")
    ASSERT(__bss_end <= 0x00A00000, "Kernel BSS overlaps floppy buffer")
}
