ENTRY(start)
PHDRS {
    code PT_LOAD FLAGS(5);
    literals PT_LOAD FLAGS(4);
}
SECTIONS {
    . = 0xffff800000003000;
    .text : { KEEP(*(.entry)) *(.text .text.*) } :code
    . = 0xffff800000014000;
    .rodata : { *(.rodata .rodata.*) } :literals
    .writable : { *(.data .data.* .bss .bss.* COMMON) }
    ASSERT(SIZEOF(.writable)==0, "use the private RAM argument for process state")
    /DISCARD/ : { *(.comment .note* .eh_frame*) }
}
