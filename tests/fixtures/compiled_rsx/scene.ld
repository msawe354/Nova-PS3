ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); io PT_LOAD FLAGS(6); params 0x60000002 FLAGS(4); }
SECTIONS {
  . = 0x10000;
  .text : { *(.text.start) *(.text .text.*) } :text
  .rodata : { *(.rodata .rodata.*) } :text
  . = ALIGN(0x10000);
  .data : { *(.data .data.*) *(.toc .toc.*) *(.got .got.*) } :data
  .params : { KEEP(*(.params)) } :data :params
  .bss (NOLOAD) : { *(.bss .bss.*) . = ALIGN(16); . += 0x10000; stack_top = . - 256; } :data
  . = 0x100000;
  .rsxio (NOLOAD) : { . += 0x100000; } :io
  /DISCARD/ : { *(.comment .note.* .eh_frame*) }
}
