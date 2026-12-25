ENTRY(Reset_Handler)
MEMORY {
  IMAGE (rx) : ORIGIN = 0x20000000, LENGTH = 64K
  RAM (rwx)  : ORIGIN = 0x20010000, LENGTH = 64K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
  .isr_vector : { KEEP(*(.isr_vector)) } > IMAGE
  .text : { *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini)) . = ALIGN(4); } > IMAGE
  .ARM.exidx : { *(.ARM.exidx*) } > IMAGE
  .data : {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT> IMAGE
  _sidata = LOADADDR(.data);
  ASSERT(LOADADDR(.data) + SIZEOF(.data) <= 0x20008000, "RAM image overlaps trace")
  .trace 0x20008000 (NOLOAD) : { *(.trace) } > IMAGE
  .bss (NOLOAD) : {
    _sbss = .;
    *(.bss*) *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM
}
