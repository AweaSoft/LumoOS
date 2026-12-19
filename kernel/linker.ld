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

    .dma_buffer 0x00600000 (NOLOAD) :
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

    .lxe_parent 0x01500000 (NOLOAD) :
    {
        . += 0x10000;
    } :data

    .network_rtl 0x01700000 (NOLOAD) : { . += 0x10000; } :data

    .xhci_lab 0x01800000 (NOLOAD) : { . += 0x80000; } :data

    .snapshot 0x01A00000 (NOLOAD) :
    {
        *(.snapshot)
    } :data

    .browser_workspace 0x01E00000 (NOLOAD) : { . += 0x10000; } :data

    .image_input 0x01F00000 (NOLOAD) : { . += 0x100000; } :data

    .screen_frame 0x02000000 (NOLOAD) : { . += 0x400000; } :data
    .screen_wallpaper 0x02400000 (NOLOAD) : { . += 0x400000; } :data
    .lxe_overlay 0x02800000 (NOLOAD) : { . += 0x400000; } :data
    .lxe_parent_overlay 0x02C00000 (NOLOAD) : { . += 0x400000; } :data

    .image_codec 0x03000000 (NOLOAD) : { . += 0x1000000; } :data

    ASSERT(SIZEOF(.snapshot) <= 0x110000, "Snapshot buffer too large")
    ASSERT(__kernel_file_end <= 0x38000, "Kernel file exceeds 320 loaded sectors")
    ASSERT(SIZEOF(.dma_buffer) <= 0x10000, "DMA buffer exceeds reserved region")
    ASSERT(SIZEOF(.floppy_buffer) <= 0x100000, "Floppy buffer exceeds reserved memory")
    ASSERT(SIZEOF(.fs_pool) <= 0x100000, "File pool exceeds reserved memory")
    ASSERT(__bss_end <= 0x00A00000, "Kernel BSS overlaps floppy buffer")
}
