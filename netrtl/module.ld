OUTPUT_FORMAT(elf32-i386)
ENTRY(netrtl_entry)
SECTIONS {
  . = 0x01700000;
  .magic : { *(.magic) }
  .entry : { *(.entry) }
  ASSERT(netrtl_entry == 0x01700010, "RTL entry changed")
  .text : { *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) }
  .bss : { *(.bss*) *(COMMON) BYTE(0) }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
  ASSERT(. <= 0x01710000, "RTL module exceeds 64 KiB")
}
