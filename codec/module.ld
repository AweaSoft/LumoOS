OUTPUT_FORMAT(elf32-i386)
ENTRY(image_decode)
SECTIONS {
  . = 0x03000000;
  .magic : { *(.magic) }
  .entry : { *(.entry) }
  ASSERT(image_decode == 0x03000010, "Image decoder entry changed")
  .text : { *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  .bss : { *(.bss*) *(COMMON) BYTE(0) }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
  ASSERT(. <= 0x03100000, "Image decoder module exceeds 1 MiB")
}
