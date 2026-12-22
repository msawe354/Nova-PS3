ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); ram PT_LOAD FLAGS(6); params 0x60000002 FLAGS(4); }
SECTIONS {
  . = 0x10000;
  .text : { *(.text.start) *(.text .text.*) } :code
  .rodata : { *(.rodata .rodata.*) } :code
  . = ALIGN(0x10000);
  .data : { *(.data .data.*) *(.toc .toc.*) *(.got .got.*) } :ram
  .params : { KEEP(*(.params)) } :ram :params
  .bss (NOLOAD) : { *(.bss .bss.*) . = ALIGN(16); . += 0x10000; stack_top = . - 256; } :ram
  /DISCARD/ : { *(.comment .note.* .eh_frame*) }
}
