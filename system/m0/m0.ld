ENTRY(start)
MEMORY { SRAM (rwx) : ORIGIN = 0, LENGTH = 4K }
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) } > SRAM
  .data : { *(.data*) } > SRAM
  .bss (NOLOAD) : { *(.bss*) *(COMMON) } > SRAM
  ASSERT(SIZEOF(.data)==0 && SIZEOF(.bss)==0, "No runtime initializers")
  ASSERT(. <= 0x800, "Firmware overlaps mailbox")
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
}
