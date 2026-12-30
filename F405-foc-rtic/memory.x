/* STM32F405RGT6 memory map for F405-foc-rtic.
 * Last 128 KB Sector 11 (0x080E0000..0x080FFFFF) is strictly reserved
 * for persistent storage_t configuration shared with legacy F405-foc. */
MEMORY
{
  FLASH  : ORIGIN = 0x08000000, LENGTH = 896K
  RAM    : ORIGIN = 0x20000000, LENGTH = 128K
  CCMRAM : ORIGIN = 0x10000000, LENGTH = 64K
}

_stack_start = ORIGIN(RAM) + LENGTH(RAM);
