/* Link addresses relative to start_code, the first byte after the bFLT header.
 * The loader skips null pointers, so reserve the first 32 bytes. */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)
SECTIONS
{
  . = 0;
  .text : {
    LONG(0); . = 32;
    *crt1.o(.text) *(.text .text.* .gnu.linkonce.t.*)
    KEEP(*(.init)) KEEP(*(.fini))
    *(.rodata .rodata.* .gnu.linkonce.r.*)
    *(.glue_7 .glue_7t .vfp11_veneer .v4_bx)
    *(.ARM.extab* .gnu.linkonce.armextab.*)
  }
  /DISCARD/ : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) }
  . = ALIGN(32);
  __d = .;
  .data : {
    __got = .; *(.got.plt) *(.got) __egot = .;
    *(.data .data.* .gnu.linkonce.d.*)
    . = ALIGN(4);
    __preinit_array_start = .; KEEP(*(.preinit_array)) __preinit_array_end = .;
    __init_array_start = .; KEEP(*(.init_array .init_array.*)) __init_array_end = .;
    __fini_array_start = .; KEEP(*(.fini_array .fini_array.*)) __fini_array_end = .;
    KEEP(*(.ctors .dtors))
    LONG(0); . = ALIGN(8);
  }
  __ed = .;
  .bss (NOLOAD) : {
    __bss_start = .; *(.bss .bss.* .gnu.linkonce.b.*) *(COMMON)
    . = ALIGN(8);
  }
  __end = .; _end = .; end = .;
  /DISCARD/ : { *(.comment .note.* .eh_frame* .debug* .ARM.attributes) }
}
