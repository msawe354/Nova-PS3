ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x10000;
  .text : { *(.text.start) *(.text .text.*) } :text
  .rodata : { *(.rodata .rodata.*) } :text
  . = ALIGN(0x10000);
  .data : { *(.data .data.*) *(.toc .toc.*) *(.got .got.*) } :data
  .bss (NOLOAD) : { *(.bss .bss.*) . = ALIGN(16); . += 0x10000; stack_top = . - 256; } :data
  /DISCARD/ : { *(.comment .note.* .eh_frame*) }
}
